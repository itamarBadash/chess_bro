# Match results

One row per match, newest last, added by `tools/match.sh`. LOW_LEVEL_DESIGN.md section 11 explains the matches.
`broken` means that an engine lost a game on time, by an illegal move or by a crash, so the score says nothing.
`stopped` means that the match was ended by hand before its test gave a verdict. That row is written by hand.

| Date | New | Old | Test | Games | Elo | Result | Bench | Note |
|---|---|---|---|---|---|---|---|---|
| 2026-12-28 | 6f8369b | 898c55b | 0..5 | 408 | -640.0 ± 119.8 | fail | 3019718 | Damaged on purpose: queen worth 100 |
| 2026-12-28 | 898c55b | 898c55b | fixed | 2000 | +0.7 ± 8.3 | fixed | 1715701 | Same version, to test the script: 770 wins, 766 losses, 464 draws. The charger was unplugged for 36 seconds at 22:33, with 53 games running; without those games +1.6 Elo. Kept by the user |
| 2026-12-28 | 98f9cf4 | d1e1b06 | 0..5 | 15834 | +2.1 ± 4.0 | stopped | 1715701 | Clock spread over 40 moves instead of 25. Undecided, not merged. Stopped by hand after 5 h 21 min, because the user needed the PC: 18 games at once made it unusable. 6128 wins, 6031 losses, 3675 draws, no broken games. The test stood at -0.31, between -2.94 (fail) and +2.94 (pass). Median clock left after 20 and 40 moves: new 44.0% and 20.6%, old 26.5% and 7.4% |
| 2026-12-29 | 5754c81 | sf-1320 | fixed | 400 | +582.7 ± 110.7 | fixed | 1715701 | Against Stockfish 17.1 at level 1320: 386 wins, 13 losses, 1 draw |
| 2026-12-29 | 5754c81 | sf-1920 | fixed | 400 | +108.5 ± 36.0 | fixed | 1715701 | Against Stockfish 17.1 at level 1920: 255 wins, 134 losses, 11 draws |
| 2026-12-29 | e05973d | 1212ab4 | 0..5 | 552 | +105.7 ± 25.1 | pass | 876846 | Row 1: Table in search. Mistakes: new 229, old 265 of 300 |
| 2026-12-29 | 5a73380 | 8674a1f | 0..5 | 534 | +112.4 ± 25.6 | pass | 562515 | Row 2: Zero-window search. Mistakes: new 207, old 229 of 300 |
| 2026-12-29 | 0e18070 | 97fe53a | 0..5 | 968 | +55.8 ± 18.2 | pass | 7635248 | Row 3: Killers. Mistakes: new 199, old 207 of 300 |
| 2026-12-29 | ddf1648 | 7a9ab2a | 0..5 | 2416 | +19.9 ± 10.6 | pass | 7157137 | Row 4: History. Mistakes: new 192, old 199 of 300. Paused after 1,028 games, from 19:28 to 20:23, while the laptop was unplugged; about 40 seconds were played on battery |
| 2026-12-29 | 2f38a3f | 7ff8cc9 | 0..5 | 4618 | +12.9 ± 8.3 | pass | 6127296 | Row 5: Exchange evaluation. Mistakes: new 194, old 192 of 300. Paused after 694 games, from 21:55 to 22:34, while the laptop was unplugged |
| 2026-12-30 | 60e5ade | 0b909c4 | 0..5 | 1658 | +29.8 ± 13.2 | pass | 8629627 | Row 6: Check extension. Mistakes: new 177, old 194 of 300. The laptop ran at about half its usual speed at the start |
| 2026-12-30 | d1fa8b8 | 6f2a8ea | 0..5 | 4216 | +10.7 ± 7.3 | pass | 8610742 | Row 7: Aspiration window. Mistakes: new 176, old 177 of 300. The laptop ran at about half its usual speed at the start |
| 2026-12-30 | 64165f1 | d8ca489 | 0..5 | 446 | +153.4 ± 28.1 | pass | 1890772 | Row 8: Reverse futility. Mistakes: new 159, old 176 of 300 |
| 2026-12-30 | 5917d20 | 4c2c194 | 0..5 | 582 | +111.1 ± 24.7 | pass | 931674 | Row 9: Null move. Mistakes: new 144, old 159 of 300 |
| 2026-12-30 | 2cb5cc6 | 3cb27d6 | 0..5 | 508 | +129.5 ± 26.1 | pass | 431804 | Row 10: Late move reduction. Mistakes: new 141, old 144 of 300 |
| 2026-12-30 | 7eb0c20 | aa0c0ef | 0..5 | 746 | +65.0 ± 19.3 | pass | 3678481 | Row 11: Late move pruning. Mistakes: new 123, old 141 of 300. Bench depth is 10 from here on |
| 2026-12-30 | ea884f5 | ba308c9 | 0..5 | 1922 | +24.1 ± 11.8 | pass | 4316383 | Row 12: Futility. Mistakes: new 118, old 123 of 300 |
| 2026-12-30 | 983b519 | 1fecb15 | 0..5 | 2138 | +21.5 ± 11.1 | pass | 3558782 | Row 13: Exchange pruning. Mistakes: new 116, old 118 of 300 |
| 2026-12-30 | d5b60a6 | 7ebc85b | 0..5 | 3648 | +12.6 ± 8.1 | pass | 4361492 | Row 14: Internal reduction. Mistakes: new 116, old 116 of 300. Paused once at 2,282 games |
| 2026-12-30 | 74817d8 | e431146 | 0..5 | 3142 | +14.9 ± 9.0 | pass | 3738096 | Row 15: Improving. Mistakes: new 110, old 116 of 300 |
| 2026-12-30 | 7d3ffa4 | 459948f | 0..5 | 3170 | +14.1 ± 8.7 | pass | 3497824 | Row 16: Continuation history. Mistakes: new 105, old 110 of 300 |
| 2026-12-30 | 3c2ec30 | dca6886 | 0..5 | 7806 | +7.2 ± 5.5 | pass | 3854043 | Row 17: Singular extension. Mistakes: new 114, old 105 of 300 |
| 2026-12-31 | c12e0d2 | cd1991a | 0..5 | 5876 | -3.5 ± 6.2 | fail | 3854043 | Row 18: Time by stability. Mistakes: new 114, old 114 of 300 |
| 2026-12-31 | 2c6d15c | 257727d | 0..5 | 20000 | +2.2 ± 3.2 | unclear | 600170 | Row 18 again: Time by stability, 8/5 and 9/10. Mistakes: new 114, old 114 of 300. The laptop slept from 22:40 to 13:32 the next day, after about 19,570 games. The 10 games in progress went on and ended normally |
| 2027-01-01 | badea0c | sf-2500 | fixed | 400 | +106.6 ± 34.7 | fixed | 600170 | Against Stockfish 17.1 at level 2500: 243 wins, 124 losses, 33 draws. The laptop ran at about half its usual speed at the start |
| 2027-01-01 | badea0c | sf-2700 | fixed | 400 | -139.0 ± 34.4 | fixed | 600170 | Against Stockfish 17.1 at level 2700: 108 wins, 260 losses, 32 draws |
| 2027-01-02 | 08af908 | 72d7e63 | 0..5 | 418 | +402.5 ± 55.6 | pass | 548426 | First net: round 1, 30 million positions. Mistakes: new 61, old 114 of 300 |
