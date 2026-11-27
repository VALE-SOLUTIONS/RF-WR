/* Simulation model: frequencies and widths are illustrative, not emitter identification. */
class RwrModel {
  constructor() {
    this.tracks = new Map();
    this.own = new Set(['analog:r4']);
    this.selected = null;
    this.center = 5769;
    this.width = 20;
    this.lastFeed = null;
    this.startedAt = null;
    this.events = [];
    this.alertKey = '';
    this.ackKey = '';
    this.serial = 0;
  }
  event(message, now, caution = false) {
    this.events.unshift({ message, now, caution, serial: ++this.serial });
    this.events.length = Math.min(this.events.length, 24);
  }
  ingest(samples, now) {
    this.lastFeed = now;
    for (const sample of samples) {
      let track = this.tracks.get(sample.id);
      // Require two observations within one scan cycle before announcing a contact.
      if (!track || now - track.last > 3000) {
        track = { ...sample, first: now, last: now, hits: 1, confirmed: false, lost: false };
        this.tracks.set(sample.id, track);
      } else {
        Object.assign(track, sample, { last: now, hits: track.hits + 1, lost: false });
        if (!track.confirmed && track.hits >= 2) {
          track.confirmed = true;
          this.event('NEW ' + track.label + ' · ' + track.mhz + ' MHz', now);
        }
      }
    }
  }
  stale(now) { return this.lastFeed === null ? this.startedAt !== null && now - this.startedAt > 2500 : now - this.lastFeed > 2500; }
  contacts(now) {
    return [...this.tracks.values()].filter(t => t.confirmed && now - t.last <= 12000)
      .sort((a, b) => Number(this.overlap(b, now)) - Number(this.overlap(a, now)) || b.dbm - a.dbm || a.id.localeCompare(b.id));
  }
  overlap(t, now) {
    return !this.stale(now) && now - t.last <= 3000 && !this.own.has(t.id)
      && Math.abs(t.mhz - this.center) < (t.width + this.width) / 2;
  }
  tick(now) {
    if (this.startedAt === null) this.startedAt = now;
    for (const [id, t] of this.tracks) {
      if (now - t.last > 12000) { this.tracks.delete(id); continue; }
      if (t.confirmed && !t.lost && now - t.last > 3000) {
        t.lost = true;
        this.event('AGED ' + t.label + ' · ' + t.mhz + ' MHz', now);
      }
    }
    const hazards = this.contacts(now).filter(t => this.overlap(t, now));
    const key = this.stale(now) ? 'stale' : hazards.map(t => t.id).sort().join('|');
    if (key !== this.alertKey) {
      this.ackKey = '';
      this.alertKey = key;
      if (key) this.event(key === 'stale' ? 'SCANNER DATA STALE' : 'POSSIBLE CHANNEL OVERLAP', now, true);
    }
    if (this.selected && !this.tracks.has(this.selected)) this.selected = null;
    return { stale: this.stale(now), hazards, caution: Boolean(key), acknowledged: Boolean(key) && this.ackKey === key };
  }
  acknowledge() { this.ackKey = this.alertKey; }
}
if (typeof module !== 'undefined') module.exports = RwrModel;
