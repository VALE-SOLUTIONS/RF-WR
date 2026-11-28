  const rwr = new RwrModel();
  const rf = { paused:false, focus:false, audio:false, digitalMHz:5843, unknown:false,
    dbm:{ analog:-52, digital:-58, control:-56, rid:-61, unknown:-67 }, phase:0, next:0, started:performance.now(), lastPaint:0, lastList:'', lastJournal:'', audioContext:null };
  const kinds = [...phases, 'unknown'];
  const symbols = { analog:'△', digital:'□', control:'◇', rid:'○', unknown:'?' };
  const field = (label, content) => `<label class="field">${label}${content}</label>`;
  $('rwr-controls').innerHTML = `<div class="bench-section"><h3>Scenario presets</h3><div class="scenario-buttons">
    <button data-scene="own">Own link only</button><button data-scene="busy">Busy spectrum</button>
    <button data-scene="overlap">Channel overlap</button><button data-scene="quiet">Quiet band</button>
    </div><p class="hint" style="margin-top:7px">Presets reset tracks and the journal. Quiet band lets existing contacts age out.</p></div>
    <div class="bench-section"><h3>Receiver context</h3>
    ${field('Our video center', `<select id="rwr-own">${presets.map(p=>`<option value="${p.mhz}" ${p.channel==='R4'?'selected':''}>${p.channel} · ${p.mhz} MHz</option>`).join('')}</select>`)}
    ${field('Other digital activity center', '<input id="rwr-digital-mhz" type="range" min="5362" max="5945" value="5843"><output id="rwr-digital-value">5843 MHz · assumed 40 MHz wide</output>')}
    <button id="rwr-feed" style="width:100%" aria-pressed="false">Pause scanner feed</button>
    <p class="status-line" id="rwr-timing">SIMULATED SEQUENTIAL SCAN</p>
    <p class="hint">Own tags are manual. They suppress overlap cautions for that observation; they do not authenticate an emitter.</p></div>`;
  $('rwr-scenarios').append($('rwr-controls').firstElementChild);
  for (const kind of phases) {
    const box = document.querySelector(`[data-signal="${kind}"]`).closest('.source');
    box.insertAdjacentHTML('beforeend', field('Simulated RF strength', `<input data-rf-level="${kind}" type="range" min="-95" max="-30" value="${rf.dbm[kind]}"><output id="rwr-level-${kind}">${rf.dbm[kind]} dBm</output>`));
  }
  $('sources').insertAdjacentHTML('beforeend', `<div class="source"><label><input id="rwr-unknown" type="checkbox"><strong>Unknown activity</strong></label><small>2462 MHz · no classification</small>${field('Simulated RF strength','<input data-rf-level="unknown" type="range" min="-95" max="-30" value="-67"><output id="rwr-level-unknown">-67 dBm</output>')}</div>`);
  function rwrSamples(kind) {
    if (kind === 'unknown') return rf.unknown ? [{id:'unknown:2462',kind,mhz:2462,width:10,dbm:rf.dbm.unknown,code:'U1',label:'Unknown activity',confidence:'Unclassified'}] : [];
    const id = activeId(kind);
    if (!id) return [];
    const sample = examples[id];
    const info = {
      analog:['Analog video', 'Sync confirmed', 20, 'A' + String(presets.findIndex(p=>p.channel===sample.channel)+1).padStart(2,'0')],
      digital:['Digital candidate', 'Experimental waveform match', 40, 'D1'],
      control:['Control candidate', 'Likely ELRS · experimental', 2, 'C1'],
      rid:['Remote ID beacon', 'Decoded demo ID', 2, 'R1']
    }[kind];
    return [{id:kind+':'+id,kind,mhz:kind==='digital'?rf.digitalMHz:sample.mhz||2478,width:info[2],dbm:rf.dbm[kind],code:info[3],label:info[0],confidence:info[1]}];
  }
  function elapsed(now) {
    const seconds=Math.max(0,Math.floor((now-rf.started)/1000));
    return String(Math.floor(seconds/60)).padStart(2,'0')+':'+String(seconds%60).padStart(2,'0');
  }
  function chirp(caution) {
    if (!rf.audio || !rf.audioContext || document.hidden) return;
    const ctx=rf.audioContext, osc=ctx.createOscillator(), gain=ctx.createGain(), t=ctx.currentTime;
    osc.type='sine'; osc.frequency.setValueAtTime(caution?520:900,t); osc.frequency.linearRampToValueAtTime(caution?360:1100,t+.12);
    gain.gain.setValueAtTime(0,t); gain.gain.linearRampToValueAtTime(.06,t+.015); gain.gain.exponentialRampToValueAtTime(.001,t+.17);
    osc.connect(gain); gain.connect(ctx.destination); osc.start(t); osc.stop(t+.18);
  }
  function scopeAngle(mhz) {
    if (mhz<3000) return -60+(mhz-2400)/90*120;
    return mhz<=5800 ? 60+Math.max(0,mhz-5362)/438*120 : 180+(mhz-5800)/145*120; // live Wi-Fi below 5362 sits on the sector edge
  }
  const polar=(a,r)=>[120+Math.sin(a*Math.PI/180)*r,120-Math.cos(a*Math.PI/180)*r];
  function scopeMarkup(contacts,now,status) {
    let svg='<g fill="none" stroke="#a7fa70" stroke-opacity=".28">';
    for(const radius of [30,60,90,112]) svg+=`<circle cx="120" cy="120" r="${radius}"/>`;
    for(const angle of [-60,60,180]) { const [x,y]=polar(angle,112); svg+=`<path d="M120 120L${x} ${y}"/>`; }
    svg+='</g><g fill="#b5d3a1" font-family="monospace" font-size="8" text-anchor="middle"><text x="120" y="15">2.4 GHz</text><text x="187" y="198">5.36–5.80</text><text x="53" y="198">5.80–5.95</text><text x="120" y="124" font-size="7">RF</text></g>';
    for(const t of contacts) {
      const aged=now-t.last>3000||status.stale, own=rwr.own.has(t.id), selected=rwr.selected===t.id;
      const radius=32+Math.max(0,Math.min(1,(-30-t.dbm)/65))*58;
      const [x,y]=polar(scopeAngle(t.mhz),radius);
      const color=rwr.overlap(t,now)?'#ffbf69':own?'#91b99e':'#a7fa70';
      const shape={analog:'<path d="M0 -7L7 6H-7Z"/>',digital:'<rect x="-6" y="-6" width="12" height="12"/>',control:'<path d="M0 -8L7 0L0 8L-7 0Z"/>',rid:'<circle r="6"/>',unknown:'<text y="4" fill="currentColor" stroke="none" text-anchor="middle" font-size="15">?</text>'}[t.kind];
      svg+=`<g data-contact="${t.id}" tabindex="0" role="button" aria-label="Select ${t.label}, ${t.mhz} MHz" transform="translate(${x.toFixed(2)} ${y.toFixed(2)})" opacity="${aged?.3:1}" style="color:${color}" fill="none" stroke="currentColor" stroke-width="1.5"><circle r="15" fill="transparent" stroke="none" pointer-events="all"/><circle class="contact-ring" r="13" stroke="${selected?color:'transparent'}"/><circle r="10" stroke-dasharray="2 3" ${own?'':'visibility="hidden"'}/>${shape}<text y="-14" fill="currentColor" stroke="none" font-size="9" text-anchor="middle">${t.code}</text></g>`;
    }
    return svg;
  }
  function rwrRender(now=performance.now()) {
    const status=rwr.tick(now), contacts=rwr.contacts(now);
    const master=$('rwr-master');
    master.hidden=!status.caution;
    master.classList.toggle('acked',status.acknowledged);
    master.textContent=(status.stale?'SCANNER DATA STALE':'CAUTION / POSSIBLE RF OVERLAP')+(status.acknowledged?' · ACK':'');
    $('rwr-ack').disabled=!status.caution||status.acknowledged;
    $('hud-state').textContent=status.stale?'SCANNER DATA STALE':status.hazards.length?'CHECK VIDEO CHANNEL':'PASSIVE RF MONITOR';
    $('hud-feed').textContent=status.stale?'STALE':rf.paused?'PAUSED':'LIVE';
    $('hud-feed').style.color=status.stale?'#ffbf69':'';
    $('hud-own').textContent=rwr.center+' MHz';
    $('hud-tracks').textContent=String(contacts.length).padStart(2,'0');
    $('rwr-count').textContent=contacts.length+' TRACK'+(contacts.length===1?'':'S');
    $('rwr-timing').textContent=`${rf.live?'XIAO C5 / LIVE WI-FI SWEEP':rf.paused?'FEED PAUSED':'5 TOOLS / SIMULATED SEQUENTIAL SCAN'} · ${rwr.lastFeed===null?'ACQUIRING':((now-rwr.lastFeed)/1000).toFixed(1)+'s SINCE UPDATE'}`;
    const scope=$('rwr-scope');
    const focusedScope=document.activeElement?.closest('[data-contact]')?.dataset.contact;
    const scopeContent=scopeMarkup(contacts,now,status);
    if(scopeContent!==rf.lastScope) {
      scope.innerHTML=scopeContent; rf.lastScope=scopeContent;
      if (focusedScope) scope.querySelector(`[data-contact="${focusedScope}"]`)?.focus({preventScroll:true});
    }
    const rows=contacts.map(t=>{
      const age=(now-t.last)/1000, own=rwr.own.has(t.id), overlap=rwr.overlap(t,now);
      return `<div class="contact-row" data-selected="${rwr.selected===t.id}" data-aged="${age>3||status.stale}"><button data-select="${t.id}" aria-pressed="${rwr.selected===t.id}"><strong class="${overlap?'caution-text':''}">${symbols[t.kind]} ${t.code} · ${t.label}</strong><span>${t.dbm} dBm</span><small>${t.mhz} MHz · ${t.confidence}</small><small>${age>3?'AGED · ':''}${age.toFixed(1)}s</small></button><label><input data-own="${t.id}" type="checkbox" ${own?'checked':''}>Own</label></div>`;
    }).join('')||'<p class="empty">Listening… contacts need two observations.</p>';
    // Do not replace focused controls on the timer; age text catches up after interaction.
    if(rows!==rf.lastList&&!$('rwr-contacts').contains(document.activeElement)) { $('rwr-contacts').innerHTML=rows; rf.lastList=rows; }
    for (const row of $('rwr-contacts').querySelectorAll('.contact-row')) {
      const track=rwr.tracks.get(row.querySelector('[data-select]').dataset.select);
      row.dataset.selected=String(track?.id===rwr.selected);
      row.dataset.aged=String(!track||now-track.last>3000||status.stale);
    }
    const t=rwr.tracks.get(rwr.selected);
    $('rwr-detail').textContent=t?`${t.code} / ${t.mhz} MHz / ${t.width} MHz assumed width / ${t.dbm} dBm\n${t.confidence}. ${t.kind==='rid'?'ID: '+(t.uid||(rf.live?'not decoded':'SIM-DEMO-01'))+'. ':''}${rwr.own.has(t.id)?'Manually tagged own. ':''}${(now-t.last>3000||status.stale)?'STALE observation. ':''}First seen ${elapsed(t.first)} · age ${((now-t.last)/1000).toFixed(1)}s. Bearing / range unavailable.`:'Select a contact on the scope or in the list.';
    const journal=rwr.events.map(e=>`<li data-caution="${e.caution}"><time>${elapsed(e.now)}</time><span>${e.message}</span></li>`).join('')||'<li><time>00:00</time><span>MONITOR STARTED · DEMO INPUT</span></li>';
    if(journal!==rf.lastJournal) { $('rwr-events').innerHTML=journal; rf.lastJournal=journal; }
    if(rwr.serial>rf.lastTone) chirp(rwr.events[0]?.caution);
    rf.lastTone=rwr.serial;
  }
  function resetRwr() {
    rwr.tracks.clear(); rwr.events=[]; rwr.selected=null; rwr.lastFeed=null; rwr.startedAt=null; rwr.alertKey=''; rwr.ackKey='';
    rf.started=performance.now(); rf.phase=0; rf.next=0; rf.lastTone=rwr.serial; rf.paused=false;
    $('rwr-feed').textContent='Pause scanner feed'; $('rwr-feed').setAttribute('aria-pressed','false');
  }
  function scenario(name) {
    if(name!=='quiet') {
      resetRwr();
      state.analogId='r4'; $('analog-band').value='R'; setChannelOptions('R','4'); $('source-analog').textContent=caption('r4');
      rwr.own=new Set(['analog:r4']); rwr.center=5769; $('rwr-own').value='5769';
    }
    const busy=name==='busy'||name==='overlap';
    Object.assign(state.on,{analog:name!=='quiet',digital:busy,control:busy,rid:busy}); rf.unknown=busy;
    rf.digitalMHz=name==='overlap'?5775:5843;
    $('rwr-digital-mhz').value=rf.digitalMHz;
    $('rwr-digital-value').textContent=rf.digitalMHz+' MHz · assumed 40 MHz wide';
    for(const kind of phases) document.querySelector(`[data-signal="${kind}"]`).checked=state.on[kind];
    $('rwr-unknown').checked=rf.unknown;
    render(); rwrRender();
  }
  $('rwr-controls').addEventListener('click',event=>{
    const scene=event.target.closest('[data-scene]')?.dataset.scene;
    if(scene) scenario(scene);
  });
  $('rwr-scenarios').addEventListener('click',event=>{
    const scene=event.target.closest('[data-scene]')?.dataset.scene;
    if(scene) scenario(scene);
  });
  $('rwr-own').addEventListener('change',event=>{rwr.center=Number(event.target.value); rwrRender();});
  $('rwr-digital-mhz').addEventListener('input',event=>{
    rf.digitalMHz=Number(event.target.value); $('rwr-digital-value').textContent=rf.digitalMHz+' MHz · assumed 40 MHz wide';
  });
  $('sources').addEventListener('input',event=>{
    const kind=event.target.dataset.rfLevel;
    if(kind) {rf.dbm[kind]=Number(event.target.value); $('rwr-level-'+kind).textContent=rf.dbm[kind]+' dBm';}
  });
  $('rwr-unknown').addEventListener('change',event=>{rf.unknown=event.target.checked;});
  $('rwr-feed').addEventListener('click',()=>{
    rf.paused=!rf.paused; $('rwr-feed').textContent=rf.paused?'Resume scanner feed':'Pause scanner feed';
    $('rwr-feed').setAttribute('aria-pressed',String(rf.paused)); rwrRender();
  });
  $('rwr-focus').addEventListener('click',()=>{
    rf.focus=!rf.focus; $('hud-view').classList.toggle('focus',rf.focus); $('rwr-focus').textContent=rf.focus?'Focus on':'Focus off';
    $('rwr-focus').setAttribute('aria-pressed',String(rf.focus)); $('focus-label').textContent=rf.focus?'FOCUS':'NAV';
  });
  $('rwr-audio').addEventListener('click',async()=>{
    try {
      if(!rf.audioContext) rf.audioContext=new (window.AudioContext||window.webkitAudioContext)();
      await rf.audioContext.resume(); rf.audio=!rf.audio; $('rwr-audio').textContent=rf.audio?'Audio on':'Audio off';
      $('rwr-audio').setAttribute('aria-pressed',String(rf.audio)); chirp(false);
    } catch { $('rwr-audio').textContent='Audio unavailable'; }
  });
  $('rwr-ack').addEventListener('click',()=>{rwr.acknowledge(); rwrRender();});
  // Live feed: the XIAO C5 firmware prints one "RWR [samples]" JSON line per channel dwell.
  $('rwr-serial').addEventListener('click',async()=>{
    const button=$('rwr-serial');
    if(!('serial' in navigator)) { button.textContent='Web Serial unavailable'; return; }
    if(rf.live) { rf.live.cancel(); return; }
    let port;
    try { port=await navigator.serial.requestPort(); await port.open({baudRate:115200}); } catch { return; }
    resetRwr(); rwr.own=new Set(); button.textContent='C5 live · disconnect'; button.setAttribute('aria-pressed','true');
    const reader=port.readable.pipeThrough(new TextDecoderStream()).getReader();
    rf.live=reader; let buffer='';
    try {
      for(;;) {
        const {value,done}=await reader.read();
        if(done) break;
        buffer+=value;
        const lines=buffer.split('\n'); buffer=lines.pop();
        for(const line of lines) {
          if(!line.startsWith('RWR [')) continue;
          try { rwr.ingest(JSON.parse(line.slice(4)),performance.now()); } catch {} // a torn line is dropped; the next dwell refreshes it
        }
      }
    } catch {} finally {
      reader.releaseLock(); await port.close().catch(()=>{});
      rf.live=null; resetRwr(); button.textContent='Connect C5'; button.setAttribute('aria-pressed','false');
    }
  });
  function selectContact(id) {rwr.selected=id; rf.lastList=''; rwrRender();}
  $('rwr-contacts').addEventListener('click',event=>{const id=event.target.closest('[data-select]')?.dataset.select; if(id) selectContact(id);});
  $('rwr-contacts').addEventListener('change',event=>{
    const id=event.target.dataset.own;
    if(id) {if(event.target.checked) rwr.own.add(id); else rwr.own.delete(id); rwrRender();}
  });
  $('rwr-scope').addEventListener('click',event=>{const id=event.target.closest('[data-contact]')?.dataset.contact; if(id) selectContact(id);});
  $('rwr-scope').addEventListener('keydown',event=>{
    if(event.key==='Enter'||event.key===' ') {event.preventDefault(); const id=event.target.closest('[data-contact]')?.dataset.contact; if(id) selectContact(id);}
  });
  document.querySelectorAll('[data-lab-view]').forEach(b=>b.addEventListener('click',()=>{
    const rwrVisible=b.dataset.labView==='rwr'; $('rwr-lab').hidden=!rwrVisible; $('original-device').hidden=rwrVisible; $('rwr-controls').hidden=!rwrVisible; $('rwr-scenarios').hidden=!rwrVisible;
    document.querySelectorAll('[data-lab-view]').forEach(tab=>tab.setAttribute('aria-pressed',String(tab===b)));
    render();
  }));
  function paintTerrain(now) {
    const canvas=$('rwr-terrain'), c=canvas.getContext('2d'), w=canvas.width,h=canvas.height;
    const sky=c.createLinearGradient(0,0,0,h*.65); sky.addColorStop(0,'#1d3947'); sky.addColorStop(1,'#8caca3'); c.fillStyle=sky; c.fillRect(0,0,w,h);
    const mountain=(points,color)=>{c.beginPath();c.moveTo(0,h);for(const [x,y] of points)c.lineTo(x*w,y*h);c.lineTo(w,h);c.closePath();c.fillStyle=color;c.fill();};
    mountain([[0,.39],[.09,.26],[.19,.4],[.27,.3],[.39,.45],[.49,.37],[.59,.46],[.7,.21],[.78,.32],[.87,.15],[1,.34]],'#627b78');
    mountain([[0,.41],[.09,.37],[.18,.51],[.29,.45],[.4,.56],[.5,.52],[.65,.48],[.77,.34],[.88,.4],[1,.29]],'#3b5b53');
    mountain([[0,.44],[.17,.61],[.36,.65],[.5,.58],[.62,.65],[.82,.54],[1,.39]],'#26483a');
    const ground=c.createLinearGradient(0,h*.55,0,h);ground.addColorStop(0,'#46634b');ground.addColorStop(1,'#243e2e');
    c.fillStyle=ground;c.beginPath();c.moveTo(w*.49,h*.56);c.lineTo(w*.66,h);c.lineTo(0,h);c.closePath();c.fill();
    c.fillStyle='#b2ba8f25';c.beginPath();c.moveTo(w*.5,h*.57);c.bezierCurveTo(w*.4,h*.7,w*.7,h*.85,w*.54,h);c.lineTo(w*.45,h);c.bezierCurveTo(w*.6,h*.85,w*.32,h*.7,w*.49,h*.57);c.fill();
    const t=reducedMotion.matches?0:(now-rf.started)/12000;
    for(let i=0;i<65;i++){
      const depth=((i/65+t*.05)%1), y=h*(.59+.46*depth*depth), side=i%2?1:-1;
      const x=w*(.5+side*(.09+((i*37)%29)/60)*depth), size=3+depth*depth*38;
      c.fillStyle=i%3?'#163a2b':'#20432f';c.beginPath();c.moveTo(x,y-size);c.lineTo(x+size*.4,y);c.lineTo(x-size*.4,y);c.closePath();c.fill();
    }
    const shade=c.createLinearGradient(0,0,0,h);shade.addColorStop(0,'#030b0922');shade.addColorStop(.5,'#030b0900');shade.addColorStop(1,'#030b0980');c.fillStyle=shade;c.fillRect(0,0,w,h);
  }
  setInterval(()=>{
    const now=performance.now();
    if(!rf.live&&!rf.paused&&now>=rf.next) {rwr.ingest(rwrSamples(kinds[rf.phase]),now);rf.phase=(rf.phase+1)%kinds.length;rf.next=now+250;}
    if(!$('rwr-lab').hidden) {rwrRender(now);paintTerrain(now);}
  },125);
  scenario('busy');
  paintTerrain(performance.now());
  // Local inspection hooks for deterministic browser checks; no hardware or network access.
  window.rfwr={model:rwr,simulation:rf,scenario,render:rwrRender,samples:rwrSamples};
