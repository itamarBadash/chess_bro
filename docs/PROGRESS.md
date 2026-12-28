# chess_bro: progress

One short section per stage, newest last. The lead writes it when a stage closes, and QA checks every claim.

## Stage 1: the rules of chess (28 December 2026)

**What was built.** The board, reading and writing positions as text (FEN), attack tables, playing a move, listing every legal move, and `perft`, which counts every position reachable in a number of half-moves. Also the build setup for Linux and Windows, and the mutation script. The engine could not play yet.

**What was checked, and how**

- **The rules:** all six published perft counts match exactly. The largest is 119,060,324 positions, six half-moves from the start.
- **Independent check:** QA wrote separate, simple chess programs and compared them with ours over 13.5 million moves, with no differences. *
- **Bad input:** about 12 million texts, many broken on purpose, never crashed the position reader. *
- **Memory and undefined behaviour:** the tests are clean under AddressSanitizer and UBSan.
- **The tests themselves:** the mutation tool made 288 small breaks in attacks, position and movegen, and the tests caught 285. The other three change nothing, and each has a comment saying why.
- **Windows:** the Windows program runs and gives the right count. *

**Numbers**

| What | Result |
|---|---|
| Speed of `perft 6`, one core, median of three runs | 54.2 million positions a second (target: 10 million) * |
| Test cases | 64 |

\* From the stage 1 session's final report or its hand-over note, not measured again. QA measured the other results again on 28 December 2026, when the headers moved to `include/`.

**Design changes the user approved**

- **Mutation runs use `--no-cache` and `--include-not-covered`.** Without them, Mull reused old results after the tests changed, and silently skipped code that no test runs.
- **The mutation build has no coverage data.** With it, Mull sometimes skipped code that tests do run. Every mutant now runs, so `--include-not-covered` was no longer needed and was removed again. `--no-cache` stays.

**Left open**

- Two small test gaps, in the "too little material" rule and in reading en passant squares. The code was right. Closed at the start of stage 2.
- WSL restarted by itself a few times. The cause must be known before the long matches of stage 3.
