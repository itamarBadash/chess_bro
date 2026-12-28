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

## Stage 2: an engine that plays (28 December 2026)

**What was built.** The engine can now play whole games. The new parts are a simple evaluation (what the pieces are worth and how well they stand), the search with its draw rules, move ordering, the time budget, and UCI, the language chess apps speak. There is also `bench`, which searches 14 fixed positions and prints how many positions it visited. A change meant only to make the engine faster must not alter that number.

**What was checked, and how**

- **Full games:** 100 games of the engine against itself at 8 seconds plus 0.08 per move, 18 at once. All ended by the rules: 75 by checkmate, 25 drawn. No illegal move, crash or loss on time. QA replayed all 12,638 half-moves with its own rules and agreed with every one. This says nothing about strength, which is first measured in stage 3.
- **A game against a person:** a friend of the user, rated about 2300, played one full game against chess_bro, and chess_bro won, though it was low on time by the end. One game says nothing reliable about strength.
- **UCI:** the compliance check of `fastchess`, the outside program that runs our matches, passes.
- **The search:** QA wrote its own simple searches and compared more than 100,000 scores with ours, with no differences. *
- **Move ordering:** the scores are the same with and without it, in more than 3,000 comparisons. *
- **The time budget:** 12.7 billion combinations against separate arithmetic, with no differences. *
- **Thinking and listening at once:** about 34,000 `go` commands (the one that starts a search) in random order with `stop` and others. Each got exactly one answer, and ThreadSanitizer is clean. *
- **Bad input:** broken commands and 15 MB of random bytes never crashed it. *
- **Overflow:** QA went through every number a caller can influence, in all code from stages 1 and 2. No bug was found in finished code. It led to the time cap below, and to one known limit under "Left open". *
- **The tests themselves:** after the last tests, the mutation tool's small breaks were caught in 89% of cases in search, 90% in move ordering, 74% in UCI and all of them in the time budget. Every other one was read. They change nothing, are caught by test suites the tool does not run, are wrongly reported by the tool, differ only in one exact millisecond, or cannot be reached before stage 4.
- **Windows:** the Windows program gives the same `bench` total as Linux. Like the Linux one, it needs a processor with AVX2 and BMI2, which most PCs since about 2015 have.

**Numbers**

| What | Result |
|---|---|
| `bench` total | 1,715,701 positions |
| `bench` speed, one core, median | Linux 7.33 million positions a second (5 runs), Windows 5.18 million (3 runs) |
| Work saved by move ordering, start position at depth 5 | from 156,387 positions to 94,281 * |
| Longest overrun of a time limit | 0.89 ms, or 11.9 ms on a very busy computer. The margin is 30 ms * |
| Test cases | 157 |

\* From QA's checks of the single tasks, not repeated at the end of the stage.

**Design changes the user approved**

- **Headers live in `include/`**, not in `src/`.
- **Times above 1,000,000,000 ms (about 11 days) count as that value**, so that no sum can overflow.
- **Each stage ends with a report like this one, and QA checks every engine task for overflow.**
- **The engine may lose on time in very long games with no extra time per move.** Below about 31 ms on the clock, a move costs slightly more than its budget. QA saw it three times, in games with one second or less per side. An adjustable margin, `Move Overhead`, is planned before the Lichess bot (6.5).
- **QA has limits.** The depth of a check follows the risk of the change, with a fixed budget of time and tool calls. A "must fix" needs proof. Documents get no check, except the stage report.
- **A supervisor** can remove work, or stop and ask the user, but never add any.
- **Stage 3 gets a clock experiment** (3.4), because the engine spends its clock too fast.

Where the low-level design left small things open, the lead settled them and wrote them there, such as the range of `perft N` and what counts as a bad number after `go`.

**Left open**

- The engine spends about 6% of its remaining clock on each move. In 10 games against itself with increment, a median of 11% was left after 40 moves, and 10 games without increment were almost the same. None of the 20 was lost on time. Task 3.4 tries two changes.
- `chess_bro go` or `go infinite` typed on the command line never ends by itself, because no `stop` can arrive. Chess apps are not affected.
- After 65,535 half-moves without a capture or pawn move in one `position` command, the 50-move count starts again from 0. No real game gets there.
- Two safety stops for extremely long lines cannot be tested before stage 4. The plan says where each gets its test.
- WSL also restarted by itself once during this stage, between 13:15 and 13:30, with nothing running in it. With a small program keeping it busy, it has not happened again (the restart at 15:49 was the user's own reboot). That points to WSL shutting itself down when idle, but it is not proven. The cause must be known before the long matches of stage 3.
