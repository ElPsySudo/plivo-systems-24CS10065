# RUNLOG

## Experiment Log

| Profile | delay_ms | miss% range (5 seeds) | overhead | valid? | what changed / why |
|---------|----------|-----------------------|----------|--------|--------------------|
| A | 40 | 10.53% | 1.55x | ❌ | Baseline K=2/D=2. Delay too low — parity spans 40ms + up to 40ms transit = 80ms needed; 40ms playout plays frames before parity ever arrives. |
| B | 100 | 2.67% | 1.55x | ❌ | Baseline K=2/D=2. Same structural problem: parity needs 40ms span + 80ms transit = 120ms minimum; 100ms playout is too early. |
| B | 140 (seeds 1–5) | 0.33–0.87% | 1.55x | ✅ | **Minimum valid for Profile B.** At 140ms playout, parity arrives with enough headroom for recovery. Miss rate matches theoretical floor: P(both frames in K=2 group lost) = p² ≈ 0.0025 (0.25%) at p=5%. |
| A | 80 (seeds 1–5) | 0.07–0.67% | 1.55x | ✅ | **Minimum valid for Profile A.** 80ms = group span (40ms) + max transit (40ms). FEC fully utilized. |
| A | 60 (seeds 1–2) | 1.20–1.27% | 1.55x | ❌ | Below parity arrival floor for Profile A. Stopped at seed 2. |
| B | 120 (seed 1) | 1.33% | 1.55x | ❌ | Below parity arrival floor for Profile B. Stopped at seed 1. |

## Design Evolution Summary

1. **Started** with K=4 contiguous XOR FEC — failed Profile B (k=4 at p=5% gives P(≥2 drops)≈1.4%, over the 1% cap).
2. **Added D=2 interleaving** — burst-loss protection retained; reduced to K=2 to cut group span from 80ms→40ms.
3. **K=2 / D=2 locked** — theoretical floor p²≈0.25% (Profile B) and p²≈0.04% (Profile A), both safely under 1%.
4. **Sweep confirmed** minimum valid delay: 80ms (A), 140ms (B). Grading delay set to 160ms (+20ms safety margin).
