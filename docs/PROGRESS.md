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

## Stage 4: getting stronger (1 January 2027)

**What was built.** The engine now remembers positions it has already calculated, in a table of 16 MB (the `Hash` option changes the size). It tries the best moves first more often, looks further along lines that matter, and skips or shortens lines that almost certainly don't. That is 17 improvements, and each one went in alone and had to win a match against the version before it. There is also a collection of 300 positions where the engine of stage 3 went clearly wrong.

**The matches**

Each row is the new version against the one right before it, at 8 seconds plus 0.08 per move. "Mistakes" is how many of the 300 positions the new version still gets wrong. The version before the first row got 265 wrong.

| Improvement | Games | Elo | Mistakes |
|---|---|---|---|
| Table of positions already calculated | 552 | +105.7 ± 25.1 | 229 |
| Zero-window search | 534 | +112.4 ± 25.6 | 207 |
| Killer moves | 968 | +55.8 ± 18.2 | 199 |
| History of good quiet moves | 2,416 | +19.9 ± 10.6 | 192 |
| Exchange evaluation | 4,618 | +12.9 ± 8.3 | 194 |
| Check extension | 1,658 | +29.8 ± 13.2 | 177 |
| Aspiration window | 4,216 | +10.7 ± 7.3 | 176 |
| Reverse futility | 446 | +153.4 ± 28.1 | 159 |
| Null move | 582 | +111.1 ± 24.7 | 144 |
| Late move reduction | 508 | +129.5 ± 26.1 | 141 |
| Late move pruning | 746 | +65.0 ± 19.3 | 123 |
| Futility | 1,922 | +24.1 ± 11.8 | 118 |
| Exchange pruning | 2,138 | +21.5 ± 11.1 | 116 |
| Internal reduction | 3,648 | +12.6 ± 8.1 | 116 |
| Improving | 3,142 | +14.9 ± 9.0 | 110 |
| Continuation history | 3,170 | +14.1 ± 8.7 | 105 |
| Singular extension | 7,806 | +7.2 ± 5.5 | 114 |
| Time by stability: **not in the engine** | 5,876 | -3.5 ± 6.2, `fail` | 114 |
| Time by stability, second try: **not in the engine** | 20,000 | +2.2 ± 3.2, `unclear` | 114 |

The Elo numbers must not be added up. Gains against an almost equal copy of itself are larger than gains against other engines, and a match that stops as soon as the answer is clear tends to show too much. The match against Stockfish is the honest total.

**How strong is it now?** About **2580, give or take 25**, on Stockfish's own scale. Stage 3 was about 2030 on the same scale, with the same time per move, so this stage gained about 550.

| Match | Games | Result | Points to |
|---|---|---|---|
| Stockfish 17.1 at level 2500 | 400 | 243 wins, 124 losses, 33 draws (64.9%), +106.6 ± 34.7 Elo | 2607 |
| Stockfish 17.1 at level 2700 | 400 | 108 wins, 260 losses, 32 draws (31.0%), -139.0 ± 34.4 Elo | 2561 |

The number is the average of the two. The margins cover only luck in the games. As in stage 3, Stockfish's level numbers are only a rough match for human ratings, and these were fast games.

**What was checked, and how**

- **No broken games:** none of the 64,946 games in the table above, and none of the 800 against Stockfish, was lost on time, by an illegal move or by a crash.
- **The search underneath is still correct:** with the table and all shortcuts switched off, it gives exactly the same score as a plain search.
- **The tests themselves:** the mutation tool made 218 small breaks in the search and the move ordering, and the tests caught 212. The other six change nothing that matters, and each has a comment saying why: two differ only in one exact millisecond, and four not at all. The table was done in the same way right after it was written. *
- **Independent checks:** QA checked every improvement before its match, with its own breaks and an overflow check. *
- **Everything together:** `tools/check.sh --slow --windows` passes all 9 checks: 296 unit tests with and without the memory and undefined behaviour checks, the thread tests, all perft counts, and the Windows build. The Windows program gives the same `bench` total as Linux. The compliance check of `fastchess` passes.
- **GitHub:** the check there, still untested in stage 3, works. It passed before each of the three backups made during the stage.

**Numbers**

| What | Stage 3 | Now |
|---|---|---|
| Test cases | 157 | 296 |
| `bench` total | 1,715,701, depth 5 | 600,170, depth 10 and two new positions, so the two totals can't be compared |
| Half-moves it looks ahead, median in the matches against Stockfish | 6 | 13 to 14 |
| Clock left after 20 moves, median in the same matches (stage 3: only at level 1920) | 26% | 53% |
| Positions a second, one core, both measured on 1 January 2027 | 6.1 million | 3.1 million. Each position now takes about twice the work, but far fewer are needed |

**What was not done**

- **The two clock matches (4.19b) were skipped by the user.** They were meant to stop the engine from spending its clock too fast, and it no longer does.
- **Time by stability** failed once, got the one retry the plan allows with better numbers, and came out unclear after the full 20,000 games. Unclear counts as a fail. If it helps at all, then by very little.

**Did the limits on QA help?**

Yes. QA used 288 tool calls for the whole stage, before the closing check, against 339 in the much smaller stage 2. For the 17 matches where both were counted, QA used 219 calls and the devs 322, so 0.7 for each dev call, against 2.2 in stage 2. *

QA failed two checks, and both were about the tests and not about the engine: a break in the code that the tests no longer noticed, and two old `bench` positions left in a test. One short check used 11 calls instead of 8. The supervisor was called once before the end of the stage, for the second failure, and limited the fix to the two positions.

**Changes the user approved**

- **A match ends after 20,000 games**, not 40,000. That is at most about 13 hours.
- **All improvement matches after the first got one yes together**, on fixed terms: at most 10 cores, only after QA, only on mains power. The first match, the second try of time by stability, the pushes and the Stockfish match each needed their own yes.
- **The mistake collection stays.** It is only for information, and the matches decide. It agreed with them most of the time, but not always: exchange evaluation and singular extension won their matches with a slightly worse count.

**Left open**

- **Running at half speed:** the laptop sometimes runs all programs at about half their usual speed, also during part of this stage's matches and at the start of the matches against Stockfish. The cause is not known. Both sides of a match are slowed equally, so no result is unfair, but games are then played with less thinking. The Stockfish number may be slightly off because of it.
- **Sleep during a match:** the laptop slept for 15 hours near the end of the last match, because the app's keep-awake ends after 12 hours. The 10 games in progress went on and ended normally. The script that watches the charger now also keeps the laptop awake, but that has not yet been through a whole long match.
- **The clock:** the engine now has about half its time left after 20 moves, so it may be too careful. The first match of "time by stability" also suggests that thinking less costs strength. The time settings are tuned in 6.4.
- **`bench` takes only 0.2 seconds**, so its speed number is rough. The next planned moment to make it deeper is after 5.8.
- **Found mates:** close to a forced mate that it has already found, the search visits far more positions than usual. No game was lost on time by it.
- **Very large `Hash` values:** Linux may promise slightly more memory than the PC has, and stop the program later. That only concerns a `Hash` close to the size of the whole memory. It is not tested.

\* From the checks of the single tasks, not repeated at the end of the stage.
