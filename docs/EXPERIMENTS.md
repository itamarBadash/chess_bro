# Match results

One row per match, newest last, added by `tools/match.sh`. LOW_LEVEL_DESIGN.md section 11 explains the matches.
`broken` means that an engine lost a game on time, by an illegal move or by a crash, so the score says nothing.

| Date | New | Old | Test | Games | Elo | Result | Bench | Note |
|---|---|---|---|---|---|---|---|---|
| 2026-12-28 | 6f8369b | 898c55b | 0..5 | 408 | -640.0 ± 119.8 | fail | 3019718 | Damaged on purpose: queen worth 100 |
| 2026-12-28 | 898c55b | 898c55b | fixed | 2000 | +0.7 ± 8.3 | fixed | 1715701 | Same version, to test the script: 770 wins, 766 losses, 464 draws. The charger was unplugged for 36 seconds at 22:33, with 53 games running; without those games +1.6 Elo. Kept by the user |
