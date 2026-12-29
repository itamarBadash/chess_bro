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

## Stage 3: matches (29 December 2026)

**What was built.** One command, `tools/match.sh`, builds two versions of the engine, plays them against each other from 34,700 different openings, and writes the result into a table. By default it uses a statistical test (SPRT) that stops as soon as the answer is clear. It can also play Stockfish, set to a chosen strength. A second command, `tools/check.sh`, builds the engine and runs all the standard tests, and GitHub is set up to run it on every push. The engine itself did not change in this stage.

**What was checked, and how**

- **It shows no difference where there is none:** a version against itself scored +0.7 ± 8.3 Elo over 2,000 games.
- **It catches a bad version:** an engine that thinks a queen is worth one pawn lost 395 of 408 games, and the test stopped by itself with `fail`.
- **When something goes wrong:** a wrong name, a version that does not build and an engine that crashes each give a clear error. *
- **The check script:** QA found a real bug in it. It could test an out-of-date build and still say PASS. This is fixed, and a second QA check confirmed it. A failing test, a build error, a memory error and a data race each make it fail. *
- **No broken games:** no game was lost on time, by an illegal move or by a crash in any match in the table, 19,042 games in all.

**Results**

| Match | Games | Result |
|---|---|---|
| Damaged version | 408 | -640.0 ± 119.8 Elo, `fail`, as it should |
| Same version | 2,000 | +0.7 ± 8.3 Elo |
| Clock spread over 40 moves instead of 25 | 15,834 | +2.1 ± 4.0 Elo, stopped by hand, undecided, not merged |
| Stockfish 17.1 at level 1320 | 400 | 386 wins, 13 losses, 1 draw (96.6%) |
| Stockfish 17.1 at level 1920 | 400 | 255 wins, 134 losses, 11 draws (65.1%), +108.5 ± 36.0 Elo |

**How strong is it?** About **2030, give or take 36**, on Stockfish's own scale, from the match at 1920. The match at 1320 points about 125 lower, to about 1900 ± 110, but a score that one-sided is a poor measure. The margins cover only luck in the games. Stockfish's level numbers are only a rough match for human ratings, and these were fast games, 8 seconds plus 0.08 per move. The number is best used to compare our own versions at the end of each stage.

**Numbers**

| What | Result |
|---|---|
| Games an hour against itself, 18 at once | 2,800 |
| 400 games against Stockfish, 10 at once | 11 to 14 minutes |
| Drawn games against itself | 23%, so the opening book stays |
| Test cases, `bench` total | 157 and 1,715,701, both as in stage 2 |

**Did the limits on QA help?**

| | Stage 2 | Stage 3, before the closing check |
|---|---|---|
| QA tool calls | 339 | 37, in five checks |
| Dev tool calls | 155 | about 44 |
| QA calls for each dev call | 2.2 | 0.9 |

QA stayed within its number of calls every time, but three of the four short checks took 7 to 8 minutes instead of 5. One of the five checks failed, and it was right to. The closing check took 10 more calls and passed. Before the end of the stage, the supervisor was called once. It confirmed the failure and limited the fix to one line. The comparison flatters stage 3: it was mostly scripts, with a one-line change to the engine. Stage 4 is the real test of the limits.

**Changes the user approved**

- **At most 10 of the 20 cores, for everything together.** The clock match ran overnight with 18 games at once, and made the PC unusable. Long runs now need the user's yes, with the cores and the time stated first. Matches take almost twice as long.
- **The clock experiment (3.4) is postponed.** It comes back in stage 4 as 4.19b. In the games so far, the engine looks only 5 to 7 half-moves ahead, and that looks like the bigger weakness.
- **A check script and a GitHub check** (3.3b), so that QA does not repeat what a script can do.
- **A mistake collection** (4.0), planned for stage 4: positions where the engine went clearly wrong, to count how many each change fixes. Matches still decide.

**Left open**

- The GitHub check is **untested** until the first push. Only its file format was checked.
- The clock is still spent too fast: a median of 26% is left after 20 moves and 7% after 40. That waits for 4.19b.
- The speed of a match against itself with 10 games at once is an estimate, about 1,550 games an hour.
- The charger was out for 36 seconds during the match of the same version. The user chose to keep the result, with a note.
- The restarts of WSL, open since stage 1, are explained: it shuts itself down shortly after the last program in it ends. A running match keeps it awake, so nothing had to change.

\* From QA's checks of the single tasks, not repeated at the end of the stage.
