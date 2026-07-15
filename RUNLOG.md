# RUNLOG

## Experiment 1: Baseline Tuning for Profile A
- **Profile:** A (mild network conditions, 2% loss, 10-40ms delay)
- **Settings:** `k=4`, `delay_ms=100`
- **Result:** VALID
- **Miss %:** 0.07% - 0.53% across 5 seeded runs
- **Overhead:** 1.29x
- **Changes/Why:** This was the initial tuning for Profile A. Using `k=4`, a 100ms delay provides ample time for the parity packet (sent 60ms after the first packet of a group) plus network transit time to arrive before the playout deadline. 

## Experiment 2: Stress Testing Profile B (Initial Delay)
- **Profile:** B (moderate conditions, 5% loss, 20-80ms delay)
- **Settings:** `k=4`, `delay_ms=120`
- **Result:** INVALID
- **Miss %:** 1.20% - 2.67% across 5 seeded runs
- **Overhead:** 1.29x
- **Changes/Why:** Profile B introduces higher jitter and a 5% drop rate. Misses exceeded the 1.00% cap. This happens because the theoretical probability of burst loss (losing 2+ packets in a single group of 4) exceeds the 1% boundary.

## Experiment 3: Stress Testing Profile B (Extended Delay)
- **Profile:** B
- **Settings:** `k=4`, `delay_ms=160`
- **Result:** BORDERLINE (3 VALID, 2 INVALID)
- **Miss %:** 0.60% - 1.20% across 5 seeded runs
- **Overhead:** 1.29x
- **Changes/Why:** Increased the jitter buffer size to 160ms. While this resolved misses caused purely by network delay, the system still periodically fails due to unrecoverable burst losses (2 packets dropped in the same group of 4). To definitively pass Profile B with `< 1%` misses, `k` must be lowered to 2, increasing overhead to a safe `1.55x` while drastically reducing the probability of multiple losses per group.
