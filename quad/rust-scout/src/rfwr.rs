// SPDX-License-Identifier: GPL-3.0-only
// RF-WR additions to the scanner core. Not part of FPV Scout.

/// Remote ID listening is 4.1 s of an ~8 s all-signal pass and is not time-critical,
/// so the quad listens on every `every`-th pass only. Pass 0 always listens.
#[no_mangle]
pub extern "C" fn rust_rfwr_rid_due(pass: u32, every: u32) -> bool {
    every <= 1 || pass % every == 0
}

#[cfg(test)]
mod tests {
    use super::rust_rfwr_rid_due as due;

    #[test]
    fn first_pass_listens_then_every_nth() {
        let hits: Vec<u32> = (0..9).filter(|&p| due(p, 4)).collect();
        assert_eq!(hits, [0, 4, 8]);
    }

    #[test]
    fn every_one_or_zero_means_always() {
        assert!((0..5).all(|p| due(p, 1) && due(p, 0)));
    }
}
