# chess_bro: implementation plan

This is the order of work for building the engine, from an empty `src/` to stage 6. [DESIGN.md](DESIGN.md) says what we build and why. [LOW_LEVEL_DESIGN.md](LOW_LEVEL_DESIGN.md), called **LLD** here, says exactly how. This file says **what to do next**, and does not repeat them.

**Contents**

1. How to use this plan
2. Recipes used by many tasks
3. What the user does
4. What keeps the laptop busy
5. The team: two devs, QA and a supervisor
6. Stage 1: the rules of chess
7. Stage 2: an engine that plays
8. Stage 3: matches
9. Stage 4: getting stronger
10. Stage 5: the net
11. Stage 6: more threads, tuning, Lichess

## 1. How to use this plan

**Picking up a task**

1. Read section 2 of DESIGN.md. Its rules apply to every session and every agent.
2. The work is done by two dev agents and checked by a QA agent, within limits. Section 5 says how. The session that starts them is called the **lead**.
3. The lead gives each dev the first unticked task marked for them whose "Needs" are all ticked.
4. The dev reads the LLD sections the task names, in full, before writing anything, and follows the recipes below.
5. After QA passes the work, the lead merges it and ticks the box here.

**"Needs"** means merged into `main`, not just written. A task marked `[postponed]` was put off by the user: it is not done, and it blocks nothing. `[skipped]` is the same, but it is not planned to come back. `[failed]` means built, but it did not pass its match, so it is not in the engine.

**Reading a task.** "LLD 5, tests 1-3" means tests 1 to 3 in the test list of LLD section 5. Unless a folder is given, `.h` files are in `include/` and `.cpp` files in `src/`. A part's tests always go in `tests/test_<part>.cpp`.

**When something does not fit.** Do not quietly work around the design. If a decision proves wrong, raise it with the user, and update the design in the same commit as the change.

**Small names the LLD leaves open.** Use these, so that every session picks the same ones:

| Name | Where | Used by |
|---|---|---|
| `std::string toText(Move)`: `e2e4`, `e7e8q`, `0000` | `types.h` | perft, UCI, bench |
| `struct SplitMix64`, usable at compile time | `types.h` | Fingerprint keys, Datagen, tests |
| Random-game helper, with a fixed seed | `tests/random_games.h` | Every "over random games" test |
| `std::uint64_t bench(Table&, int depth, Output&)`, returning the total (no `Table` until stage 4) | `bench.h` | UCI, tests |

Other private helpers are up to the session that writes them.

## 2. Recipes used by many tasks

All commands run in WSL, from your own folder (section 5), and start with that section's lock command, which is left out below. `<preset>` is one from LLD section 2.

### Build and test

```
cmake --preset <preset>
cmake --build build/<preset>
ctest --test-dir build/<preset> -R unit --output-on-failure
```

One suite: `build/asan/tests --test-suite=position`.

### Test first

1. Write **one** test from the list and watch it fail for the reason you expect. Code that does not compile yet counts as failing.
2. Write the least code that passes.
3. Tidy up, run the suite again, and move to the next test on the list.

Work in the `asan` preset. It has asserts on, and catches memory mistakes as they happen.

### Task check: before every code commit

- From task 3.3b on: `tools/check.sh` passes. It covers the first two lines below and prints the bench total. It takes the lock by itself.
- `unit` passes in `asan` **and** `release`.
- If the task touches threads: `build/tsan/tests --test-suite=threads` is clean.
- From task 2.10 on: run `bench` in `release`. If search or evaluation changed, end the commit message with `Bench: N`. If not, the total must be **the same as before**.

### Mutation run

`tools/mutate.sh PART`, when the last task for that part is finished. LLD section 18 says which parts need every survivor investigated and which need only a review. For each survivor, add a test or a short comment saying why no test can tell the difference. Then run it again.

`types` and `bench` are not on the LLD's list, and get no run.

### Commits

- One task is normally one commit. Where a task is split between the devs, it is one commit each.
- The author is the user, from the repo's Git config, for every agent. No AI attribution of any kind.
- Devs commit only on their own branches. Only the lead changes `main`, and only after QA passes (section 5).
- **Push only when the user says so.** The lead asks at the end of each stage, and at the backup points in stage 4. Only `main` is pushed, by the steps below.

### Pushing

GitHub refuses to delete `main` or to rewrite its history, and takes a commit there only after its own check, `build-and-test`, has passed on that commit. So a push goes through a temporary branch. The user says yes first, and one yes covers all these steps.

1. `git push origin main:refs/heads/check-main`
2. Wait until `build-and-test` has passed on that commit.
3. `git push origin <hash>:refs/heads/main`, with the same commit. It must be a fast-forward.
4. `git push origin --delete check-main`, then confirm that `main` has the same hash here and on GitHub.

If the check fails, `main` on GitHub stays as it was: fix the problem, and tell the user. If GitHub refuses step 3, stop and tell the user. Do not work around the rule.

### Match recipe: from task 3.4

1. **Dev:** branch from `main` as `try/<name>`. Write the feature's tests first, run the task check, and commit with the `Bench: N` line.
2. **QA:** check the commit **before** the match, so hours are not spent on broken code.
3. **Lead:** tell the user a match is ready, how many cores it takes and roughly how long (section 4), and **wait for a yes**. They plug in the laptop and leave it alone. In stage 4, first run `tools/mistakes.py count` (4.0) on `main` and on the branch, and put both counts in the match's `--note`.
4. **Lead:** `flock -x /tmp/chess_bro.lock tools/match.sh try/<name>`, from `~/chess_bro`.
5. **Lead:** compare the new row in `docs/EXPERIMENTS.md` with the end of `fastchess.log`. The script wrote the row, so it gets no QA check. A row written by hand gets a short one.
6. **Lead:**
   - **Pass:** `git merge --ff-only try/<name>` on `main`. The commit keeps its hash, so the log stays correct.
   - **Fail or unclear:** leave the branch unmerged.
   - **Broken** (time loss, illegal move or crash): this is a bug, not a result. It goes back to the dev as a failed check.
7. **Lead:** commit the new row, pass or fail, and tick the task here: `Log match: <name> passed`.

Nothing else is merged into `main` between the start of a match and its result.

### Raising the bench depth

If `bench` takes under 2 seconds in `release`, raise its depth in a commit that changes nothing else. Check this after tasks 4.2, 4.3, 4.11 and 5.8.

## 3. What the user does

Everything else is done by the building session.

| When | What |
|---|---|
| Start of 1.9 | Hear the perft speed. Decide what to do **only if** it is below the target |
| 2.12 | Install a Windows chess app that accepts UCI engines, such as Cute Chess or BanksiaGUI, and play one full game |
| Before 3.2 | `sudo apt install stockfish` in WSL (version 17, already in Ubuntu's list) |
| Every match and every long run | Hear how many cores it takes and for how long, and say yes. Then plug in, turn off Windows sleep, leave the laptop alone. Closing WSL or sleeping ends the run |
| 5.1 | Install Rust and CUDA (exact commands in the task) |
| 5.3 | Look over 100 lines of training data with the session |
| 5.6 | Go through the training program line by line with the session |
| 6.5 | Create the Lichess bot account and token, and type the token in |
| End of every stage | Review, and approve the push |
| After 4.2, 4.6b, 4.11 and 4.16 | Approve a backup push, because stage 4 is days of work on one laptop |
| Any time | Choose a licence. The GitHub repo is already public, and without one nobody may legally reuse the code |

## 4. What keeps the laptop busy

Measured in task 3.3: 2,000 games of the engine against itself took 43 minutes, or **2,800 games an hour** with 18 at once. 23% of them were drawn, so the opening book stays. Since then the limit is 10 cores in total (DESIGN.md section 2), so matches play 10 games at once. The match of 4.2 measured **1,590 games an hour** that way. The match times below were worked out for 1,550, which is close enough. The number of games a match needs, and the other rows, are still estimates.

| Run | Rough time |
|---|---|
| Match, change is worth about +100 Elo | 21 minutes, measured in 4.2 |
| Match, about +20 Elo | 2 hours |
| Match, about +10 Elo | 4 hours |
| Match, about +5 or 0 Elo | 11 hours |
| Match, about +2.5 Elo (the hardest to tell apart) | Often the full 13 hours, and then "unclear" |
| Match that reaches the 20,000 game limit | 13 hours |
| `--fixed 2000` | 80 minutes |
| `--anchor` with 400 games | 11 to 14 minutes, measured in 3.5 |
| **All of stage 4** (18 rows with a match each) | 4 to 9 days of running, best spread over nights. This was estimated for the old limit of 40,000 games, so it should be less |
| Data: round 1, 2, 3 and later | 1.7, 3.4 and 5.7 hours, from 17.7 million positions an hour measured in 5.3 with the old evaluation |
| One training run | About 3 minutes: one superbatch took 3.4 seconds in 5.5, times 40, plus starting up |
| Two-thread and four-thread matches | Same number of games, 2 and 5 times slower per game |
| One tuning group | 13 hours |
| Collecting mistakes (4.0), once, on 2 cores | About 1.5 hours, measured |
| Counting mistakes (4.0), per build, on 2 cores | About 1 minute, measured |

Mutation run times are also unknown until task 1.3. Write the measured time here if a part takes more than 10 minutes.

**What can overlap.** The rule is one heavy job at a time, kept by the lock in section 5.

- **During a match or a speed measurement, nothing else may run.** A busy CPU changes the result. Agents may read and write code, but not build or test it.
- **During data generation or training, building and testing are fine.** Datagen searches a fixed number of positions, so a busy CPU makes it slower but cannot change its data. The 10-minute trial in 5.3 is the exception, because it measures speed.

## 5. The team: two devs, QA and a supervisor

### Who does what

| Role | Does | Never does |
|---|---|---|
| **Lead**, the session the user talks to | Hands out tasks, runs matches and other long jobs, merges, ticks boxes, asks the user | Write engine code, or merge without a QA pass |
| **Dev A** and **Dev B** | Build their tasks, tests first. Fix what QA finds | Touch a file the other dev is working on, or change `main` |
| **QA** | Checks each task on its own, from the design and the commit, within the limits below | Fix problems, commit anything, add requirements, or repeat a check that already passed on the same code |
| **Supervisor** | Decides whether work is needed at all. Can only remove work, or stop and ask the user | Add tasks, write code, merge, or turn a proven failure into a pass |

### Folders and branches

| Folder | Used by | Has checked out |
|---|---|---|
| `~/chess_bro` | Lead | Always `main` |
| `~/chess_bro-a` | Dev A | `a/<task>`, or `try/<name>` for a match |
| `~/chess_bro-b` | Dev B | `b/<task>`, or `try/<name>` for a match |
| `~/chess_bro-qa` | QA | The exact commit being checked, without a branch |

The last three are Git worktrees, made once by the lead before 1.1: `git worktree add --detach ../chess_bro-a main`, and the same for the others. Each has its own `build/`. They share one Git config, so every commit has the user's name without any setup.

### Starting and resuming agents

- **Devs** are started once and keep their context from task to task. If one has to be replaced, the new one starts from the task, the LLD and what is in the worktree.
- **QA is a new agent for every check**, including the second check of the same task. It gets the task, the commit hash and the LLD sections, plus the match log when a match is being checked. It never gets the dev's reasoning.
- **The supervisor is a new, read-only agent for every call.** "Supervisor" below says when.
- **A new lead session** finds its place from the ticked boxes here, `git branch`, `git worktree list`, and `docs/EXPERIMENTS.md`. It runs `git status` in every worktree, and reads any uncommitted work before doing anything that could change or remove it. Work that has not been merged counts as unchecked and goes to QA, unless a QA pass is recorded for that exact commit.

### Working side by side

- **Two devs never edit the same file at once.** A file belongs to a dev from the start of their task until it is merged. The lead checks the "Files" lines before handing out a task. CMake finds source files by itself (1.1), so adding a file does not touch `CMakeLists.txt`.
- **Agree the header first.** When a task uses something the other dev is still building, its interface is the one in the LLD, word for word. If it needs changing, both devs stop and tell the lead.
- **A bug in the other dev's file** is reported to them, with a failing test if possible. Do not fix it yourself.
- **Often only one dev is useful.** The tasks say so. Leaving a dev idle is better than inventing work or starting the next stage early.
- Only the lead edits this file, `docs/EXPERIMENTS.md` and `docs/PROGRESS.md`.

### One heavy job at a time

A lock file makes this automatic. Everyone uses it for anything heavier than reading or editing:

| Job | Command starts with |
|---|---|
| Builds, tests, sanitizers, data generation, training. `tools/check.sh` and `tools/mutate.sh` do this themselves | `flock -n -s /tmp/chess_bro.lock taskset -c 0-9` |
| Matches, games against itself, speed measurements | `flock -x /tmp/chess_bro.lock` |

The first kind can share the machine. The second waits until it is alone, and then keeps everyone else out. If a shared command is refused, a match is running: carry on reading and writing, and try later. Only the lead runs the second kind, one job at a time.

**At most 10 cores in total.** `taskset -c 0-9` keeps a job, and all it starts, on the same 10 cores. So two devs and QA together still use no more than 10, and the scripts in `tools/` do it by themselves. `tools/match.sh` plays 10 games at once. Before any long run, the lead tells the user how many cores it takes and for how long, and waits for a yes.

### From task to `main`

1. The dev rebases on `main`, runs the task check, and tells the lead the commit hash.
2. For code, the lead runs `tools/check.sh` on that exact commit in a clean tree, with `--slow` if the rules of chess changed. If it fails, the work goes back to the dev without a QA check.
3. The lead starts a new QA agent on that commit, and gives it the script's output, which names the commit. QA judges the work and not the story, so it is not told the dev's explanation.
4. **Pass:** the lead merges with `git merge --ff-only`. If `main` has moved, the dev rebases first. The lead then looks at what moved, with `git diff --name-only <old base> main`, where the old base is `git merge-base main <the commit QA passed>`:
   - **Only files under `docs/`**, such as ticked boxes: merge, with no second check.
   - **Anything else:** the lead runs `tools/check.sh` again on the new commit. QA repeats the reading only if there was a conflict, as a short check.
5. **Fail:** the lead first calls the supervisor (below). If the failure stands, QA's report goes back to the same dev. They fix it and keep the task as one commit. A new QA agent then checks the fix and whatever it could affect, not the parts that already passed and did not change.

**A QA report** lists each problem with: what is wrong, the file and line, how to see it, and the LLD section or task line it breaks. Each is either **must fix** or **suggestion**. Only a "must fix" fails the check, and it needs proof: a failing test, a run that others can repeat, or the exact design line that is broken. QA may write a throwaway test to prove a problem and hand it over, but the dev commits it.

### How much QA checks

In stage 2, QA made 339 tool calls against the devs' 155. Over stages 1 and 2, 24 of 26 finished checks passed, and the two failures were about missing tests in test-only commits, not bugs in the engine. QA also found the time loss in games without increment. So QA is limited, not removed.

| Check | For | Budget |
|---|---|---|
| **Full** | Engine code: rules, search, evaluation, threads, time budget, UCI, table, net. Data. Closing a stage, with its report | 20 minutes and 25 tool calls |
| **Short** | Scripts, changes to tests only, a log row written by hand, conflicts after a rebase | 8 tool calls. No time limit: in stage 3 these took 7 to 8 minutes without going over their calls |
| **None** | Documents, except the stage report | |

- **Waiting does not count:** time spent on a required long run, such as `slow`, a mutation run or a match, is outside the budget.
- **Required checks come first.** They are the ones in "What QA checks" below. Put several commands in one call.
- **When the budget ends, QA stops and lists what it did not check.** It never passes that part silently. The lead does not merge while a required check is missing: a new QA agent runs only what is left.
- **What may not fit:** the largest check of stage 2 (2.8) took 31 calls, with many tests of QA's own. A script with many failure cases (3.2), and a task that needs threads, mutation and overflow together (6.1), are the likeliest to need that second agent.
- **At most three suggestions per check.** They do not become tasks by themselves. The lead collects them and decides once, at the end of the stage.

### Supervisor

The lead calls it in three cases:

1. **QA fails something.** Is the failure proven, and does it matter? An unproven one becomes a suggestion.
2. **An agent goes over its budget, or the same task comes back a second time.** Continue, cut it down, or ask the user?
3. **A stage ends.** One page: did we keep to the plan, what was wasted, and what to drop from the next stage.

It reads the task, the report and the commit. It does not replace the rule that a task failing QA twice goes to the user.

### What QA checks

**Always:**

- The author is the user and there is no AI attribution. Only files the task names have changed, or the dev has said why not.
- Every line of "Done when" is true, checked by QA and not taken from the dev's word.
- The code matches the LLD section, read side by side.

**What `tools/check.sh` already covered is not done again.** QA confirms that the output names the commit it is checking, that the tree was clean and that the last line is PASS. It then spends its budget on what a script cannot do: reading the code against the LLD, missing cases, breaking the code by hand, and overflow. It may still rerun something for a specific reason, such as a doubt about the output, and says which.

**The exception is a change to `tools/check.sh`, the workflow or the build files** (`CMakeLists.txt`, `CMakePresets.json`). A broken script that always passes would hide everything, so QA checks these without relying on the script's own output, and includes one deliberate failure of each kind: a failing test, a build error and a sanitizer error.

**Then, by kind of task:**

| Kind | QA also |
|---|---|
| **Engine code** | Reads the output of `tools/check.sh` (`unit` in `asan` and `release`, `threads` in `tsan`). Checks that **every** listed test exists and really tests what the list says. Looks for missing cases: edges, both colours, empty and full. Breaks the code by hand in two or three places to see tests fail |
| **Rules of chess** (1.4 to 1.9, and any later change to those files) | All perft counts, including `slow`, from `tools/check.sh --slow` |
| **Parts on the mutation list** | Reruns `tools/mutate.sh` when the part is finished, and judges every "harmless" comment |
| **Speed-only or unused code** | The bench total is exactly the same as on `main` |
| **Search change with a match** | Before: the `Bench: N` line is right, the minimax test still passes with `Features` off, and only one row has changed |
| **Scripts** | Runs every failure case by hand, and reads the script for anything that could overwrite or delete work |
| **Data and nets** | Reads 100 random lines, reruns `validate`, checks file sizes, and reruns the "matches the trainer" test |
| **Closing a stage** | Goes through DESIGN.md's "Done when" for the stage, line by line. Checks every claim in the stage's section of `docs/PROGRESS.md` against the repo and its own results |

**Overflow check, for all engine code.** For every number that comes from outside or keeps growing (UCI values, FEN counters, time sums, node counts, scores, ply and array indexes), QA works out the largest and smallest possible value, and confirms that the type holds it through every step of the calculation and that a test covers the extreme. UBSan is not enough: it only catches an overflow that a test triggers, and does not report unsigned wraparound or most narrowing conversions.

**Stage report.** Before asking to push, the lead adds a short section to `docs/PROGRESS.md`, in plain language: what was built; what was checked and how; the measured numbers; what is still open; design changes the user approved.

### When to stop and ask the user

The lead stops the task and asks when:

- the same task has failed QA **twice**;
- a dev and QA read the design differently, or the design has a gap or mistake;
- a foundation row fails its match (section 9);
- perft is slower than the target, or round 1 of the net fails;
- anything must be installed, pushed or typed in by the user.

The other dev may carry on with work that does not depend on the answer.

## 6. Stage 1: the rules of chess

**Result:** a program that counts chess positions correctly and fast.

### [x] 1.1 Project skeleton and basic types

- **Who:** Dev A. Everything waits for this, so Dev B has nothing to do yet.
- **Builds:** all CMake targets and every preset except `tune`, with source files found by `file(GLOB ... CONFIGURE_DEPENDS)` so that later tasks need not edit `CMakeLists.txt`; `types.h`; a `main.cpp` that only prints a usage line.
- **Files:** `CMakeLists.txt`, `CMakePresets.json`, `types.h`, `main.cpp`, `tests/test_main.cpp`, `tests/test_types.cpp`
- **Tests first:** LLD 3. Also `toText` for a normal move, a promotion and "no move".
- **Needs:** nothing
- **Done when:** the task check passes; `mull`, `tsan` and `windows` also build; the Windows program starts from WSL.
- **Commit:** `Add build setup and basic types`

### [x] 1.2 Attacks

- **Who:** Dev A, alongside 1.3.
- **Builds:** LLD 4.
- **Files:** `attacks.h/.cpp`
- **Tests first:** LLD 4, tests 1-4
- **Needs:** 1.1
- **Done when:** task check passes.
- **Commit:** `Add attack tables`

### [x] 1.3 Mutation script

- **Who:** Dev B, alongside 1.2. Write the script against the small `types` suite first, then finish on `attacks` once 1.2 is merged.
- **Builds:** `tools/mutate.sh` and `mull.yml`, as in LLD 18. Proving this early, on a small part, avoids surprises later.
- **Files:** `mull.yml`, `tools/mutate.sh`, changes to `tests/test_attacks.cpp`
- **Tests first:** none, but check the script itself: temporarily delete one attacks test and see that a new survivor appears.
- **Needs:** 1.1 to start, 1.2 to finish
- **Done when:** `tools/mutate.sh attacks` runs only the `attacks` suite on only that part's files, an unknown part name gives an error, and every survivor is dealt with.
- **Commit:** `Add mutation script and close gaps in attack tests`

### [x] 1.4 Position: board, FEN and attacked squares

- **Who:** Dev A. Dev B finishes 1.3, then waits.
- **Builds:** storage, fingerprint from scratch, FEN in and out, `attackersTo`, `isAttacked`, `inCheck`, `insufficientMaterial`, and the "can this pawn legally capture en passant?" check that FEN rule 7 needs.
- **Files:** `position.h/.cpp`
- **Tests first:** LLD 5 in this order: 1, 2, 4, 3, 12, then the FEN half of 8. Test 4 comes before 3 because FEN rule 5 needs `isAttacked`.
- **Needs:** 1.2
- **Done when:** task check passes.
- **Commit:** `Add position, FEN and attack queries`

### [x] 1.5 Position: playing a move

- **Who:** Dev A, alongside 1.6.
- **Builds:** `play`, `playNull` and the fingerprint updates.
- **Files:** `position.h/.cpp`
- **Tests first:** LLD 5, tests 5, 6, 7, the rest of 8, 10, 11. After each `play`, compare the fingerprint with that of `fromFen(toFen())`, which is computed from scratch.
- **Needs:** 1.4
- **Done when:** task check passes. Test 9 waits for 1.7, because random games need a move generator.
- **Commit:** `Add playing moves and the null move`

### [x] 1.6 Movegen

- **Who:** Dev B, alongside 1.5.
- **Builds:** `MoveList`, `generate`, `generateLegal`, `isNoisy`.
- **Files:** `movegen.h/.cpp`
- **Tests first:** LLD 6, tests 1-4. `generate` needs only the queries from 1.4. `generateLegal`, test 4 and the last cases of test 3 need `play`, so do them last.
- **Needs:** 1.4 to start, 1.5 to finish
- **Done when:** task check passes, and moves come out in the fixed order in LLD 6. Bench totals depend on that order.
- **Commit:** `Add move generation`

### [x] 1.7 Random-game tests

- **Who:** Dev A, alongside 1.8. Movegen bugs go to Dev B.
- **Builds:** the random-game helper, and the tests that were waiting for it. Any bug they find is fixed here.
- **Files:** `tests/random_games.h`, `tests/test_position.cpp`, `tests/test_movegen.cpp`
- **Tests first:** LLD 5, test 9; LLD 6, tests 5 and 6
- **Needs:** 1.5, 1.6
- **Done when:** task check passes.
- **Commit:** `Test position and movegen over random games`

### [x] 1.8 Perft

- **Who:** Dev B, alongside 1.7. Position bugs go to Dev A.
- **Builds:** `perft`, and `chess_bro perft N [fen]`, printing the count below each first move, then the total, time and speed.
- **Files:** `movegen.h/.cpp`, `main.cpp`, `tests/test_perft.cpp` (its own file, so that 1.7 can use `test_movegen.cpp`)
- **Tests first:** LLD 6, test 7 in suite `movegen`; test 8 in suite `perft`, with start position depth 6 in `slow`.
- **Needs:** 1.5, 1.6
- **Done when:** the task check passes and so does `ctest --test-dir build/release -R slow`.
- **If a count is wrong:** compare the per-move counts with Stockfish's `go perft N`, follow the move that differs one level down, and repeat until the bad position is found. Add that position as a small test, then fix it.
- **Commit:** `Add perft and check all reference counts`

### [x] 1.9 Close stage 1

- **Who:** Dev A takes `position`, Dev B takes `movegen`, one commit each. The lead measures the speed.
- **Does:** time `build/release/chess_bro perft 6` three times and take the median. Mutation runs on `position` and `movegen`. Build `windows` and run `perft 5` with it.
- **Files:** tests only, plus comments beside harmless survivors
- **Needs:** 1.3, 1.7, 1.8
- **Done when:** speed is at least 10 million positions a second, or the user has decided what to do; all survivors are dealt with; DESIGN.md's "done when" for stage 1 holds.
- **Commit:** `Close gaps in position tests` and `Close gaps in movegen tests`. The lead puts the measured speed in the message that ticks this box.
- **User:** hears the speed, approves the push.

## 7. Stage 2: an engine that plays

**Result:** something you can play against in a chess app.

The search is built in an order that keeps a safety net under it. Plain rules come first, then the comparison with minimax, and only then move ordering, which must not change any score.

### [x] 2.1 Evaluate

- **Who:** Dev A, alongside 2.2.
- **Builds:** LLD 7. **Files:** `evaluate.h/.cpp`
- **Tests first:** LLD 7, tests 1-5
- **Needs:** stage 1
- **Done when:** task check passes. No mutation run, by design.
- **Commit:** `Add hand-written evaluation`

### [x] 2.2 Time budget

- **Who:** Dev B, alongside 2.1.
- **Builds:** LLD 8. **Files:** `timebudget.h/.cpp`
- **Tests first:** LLD 8, tests 1-5
- **Needs:** 1.1
- **Done when:** task check passes; `tools/mutate.sh timebudget` has every survivor dealt with.
- **Commit:** `Add time budget`

### [x] 2.3 Search: fixed depth

- **Who:** Dev A, alongside 2.7.
- **Builds:** `Searcher`, `Frame`, the main loop, the search function with alpha-beta, mate and stalemate scores, the best line and the `MaxPly` guard. Only the `depth` limit works so far. At depth 0 it calls Evaluate directly. No `Table` or `Features` yet: both arrive in 4.2.
- **Files:** `search.h/.cpp`
- **Tests first:** LLD 9, tests 1, 2, 3, 4, 13
- **Needs:** 2.1
- **Done when:** task check passes.
- **Commit:** `Add fixed-depth alpha-beta search`

### [x] 2.4 Search: quiescence and draws

- **Who:** Dev A, alongside 2.7.
- **Builds:** `quiesce`, and the repetition, 50-move and material checks.
- **Files:** `search.h/.cpp`
- **Tests first:** LLD 9, tests 5, 12, 6, 7, then **8**, the comparison with minimax. The minimax lives in the test file and shares no search code.
- **Needs:** 2.3
- **Done when:** task check passes. If test 8 fails, stop and find out why. Everything after this relies on it.
- **Commit:** `Add quiescence and draw detection, checked against minimax`

### [x] 2.5 Search: limits and stopping

- **Who:** Dev A, alongside 2.7.
- **Builds:** the remaining `Limits`, the `stopped` flag, soft and hard time, and discarding unfinished depths.
- **Files:** `search.h/.cpp`
- **Tests first:** LLD 9, tests 9, 10, 11
- **Needs:** 2.2, 2.4
- **Done when:** task check passes.
- **Commit:** `Add search limits and stopping`

### [x] 2.6 Simple move ordering

- **Who:** Dev A, alongside 2.8.
- **Builds:** "Simple move ordering" in LLD 9. The scoring function takes "the move to try first" as an input that may be "no move", and ignores it if it is not in the list. For now only the root passes one.
- **Files:** `moveorder.h/.cpp`, `search.cpp`
- **Tests first:** the LLD has no list for this, so: (1) captures come out in formula order; (2) a queen promotion counts its gain; (3) ties and quiet moves keep generated order; (4) the move to try first comes first, and one that is not in the list changes nothing; (5) at the root, that is the previous best move.
- **Needs:** 2.5
- **Done when:** task check passes with LLD 9 test 8 **unchanged**, and the position count for a depth 5 search of the start position is lower than before.
- **Commit:** `Order captures and the previous best move first`

### [x] 2.7 UCI: commands that do not search

- **Who:** Dev B, alongside 2.3 to 2.5.
- **Builds:** `Output`, `Uci` with `uci`, `isready`, `ucinewgame`, `position`, `setoption`, `perft`, `d` and `quit`. `main.cpp` becomes the real entry point. CMake supplies the version.
- **Files:** `uci.h/.cpp`, `main.cpp`, `CMakeLists.txt`
- **Tests first:** LLD 10, tests 1, 2, 3, and the "unknown name" case of 8. The rest of 8 needs an option, and there are none until 4.2.
- **Needs:** 2.1. `ucinewgame` only resets the position until 2.8 adds the search.
- **Done when:** task check passes.
- **Commit:** `Add UCI commands`

### [x] 2.8 UCI: searching

- **Who:** Dev B, alongside 2.6.
- **Builds:** `go` and `stop` on a second thread, `info` lines and mate text.
- **Files:** `uci.h/.cpp`
- **Tests first:** LLD 10, tests 4, 5, 6, 10, then 7. For test 7, keep the random numbers after `perft` and `go depth` small, or the test never ends.
- **Needs:** 2.5, 2.7
- **Done when:** task check passes, including `threads` under `tsan`.
- **Commit:** `Run searches from UCI on their own thread`

### [x] 2.9 Mutation review of search and UCI

- **Who:** Dev A takes `search` and `moveorder`, Dev B takes `uci` after 2.10. One commit each.
- **Does:** mutation runs on `search`, `moveorder` and `uci`. These are reviews, so harmless survivors are expected.
- **Files:** tests only
- **Needs:** 2.6 for `search` and `moveorder`, 2.8 for `uci`
- **Done when:** each survivor has been read, and real gaps have a test.
- **Commit:** `Close gaps in search tests` and `Close gaps in UCI tests`

### [x] 2.10 Bench

- **Who:** Dev B, alongside Dev A's half of 2.9.
- **Builds:** "Bench" in LLD 10. **Files:** `bench.h/.cpp`, `uci.cpp`
- **Tests first:** LLD 10, test 9
- **Needs:** 2.6, 2.8
- **Done when:** `build/release/chess_bro bench` twice, and once in `asan`, all give the same total.
- **Commit:** `Add bench`, with the first `Bench: N` line

### [x] 2.11 Automatic checks of the whole engine

- **Who:** The lead runs it. A problem goes to the dev who wrote that file.
- **Does:** `fastchess --compliance build/release/chess_bro`, then 100 games of the engine against itself at `8+0.08`, 18 at once. Download the opening book named in LLD 11 to `build/` for this, so that the games differ. It is committed in 3.1.
- **Files:** only fixes, each with a test that failed first
- **Needs:** 2.9, 2.10
- **Done when:** compliance passes; no game ends by illegal move, crash or time loss.
- **Commit:** one per fix, or just tick this box with the next commit

### [x] 2.12 Close stage 2

- **Who:** The lead and the user. Dev B fixes any Windows problem.
- **Does:** build `windows`, and check its `bench` total equals the Linux one. QA makes one overflow check (section 5) of the parts merged before that rule: `position`, `movegen`, `evaluate`, `timebudget`, 2.3 and 2.7. Write the stage report (section 5), and have QA check it.
- **Needs:** 2.11
- **Done when:** the user has played a full game in a Windows chess app without trouble. A friend of the user played a full game instead, and the user accepted that.
- **Commit:** `Finish stage 2`
- **User:** installs the app, adds `build/windows/chess_bro.exe`, plays, approves the push. If the app cannot open the WSL path, copy the `.exe` to a Windows folder.

## 8. Stage 3: matches

**Result:** one command that says whether a change made the engine stronger.

### [x] 3.1 Opening book

- **Who:** Dev B, alongside 3.2.
- **Builds:** `tools/8moves_v3.pgn.zip` from `https://github.com/official-stockfish/books` (0.8 MB, public domain).
- **Needs:** stage 2
- **Done when:** `python3 -m zipfile -t` accepts it and it holds 34,700 games.
- **Commit:** `Add opening book`

### [x] 3.2 Match script

- **Who:** Dev A. Once 3.1 is done, Dev B prepares the throwaway branches: a crashing engine, one that does not build, and one with the queen worth 100.
- **Builds:** LLD 11, "Script" and "Results log".
- **Files:** `tools/match.sh`, `docs/EXPERIMENTS.md` (heading and empty table)
- **Tests first:** run these by hand and see each fail before writing the part that handles it: LLD 11, stage 3 check 3 (bad name, failed build, crashing engine); an uncommitted change gives a warning; `--anchor` without `--fixed` is refused; a second run reuses the build. For the crashing engine and failed build, use throwaway branches and delete them after.
- **Needs:** 3.1 before the trial runs; the user has installed `stockfish`
- **Done when:** all of those behave, and a `--fixed 20` run adds a correct row. Remove the trial rows before committing.
- **Commit:** `Add match script and results log`

### [x] 3.3 Prove the script

- **Who:** The lead runs it. No dev is needed unless something breaks.
- **Does:** LLD 11, stage 3 checks 1 and 2.
- **Laptop:** about 1.5 hours
- **Needs:** 3.2
- **Done when:** a version against itself shows 0 within the error; the damaged version (queen worth 100, on a throwaway branch) loses clearly; section 4 of this plan has the measured games per hour. If over 60% of games are drawn, follow the LLD's book rule.
- **Commit:** `Record first match results`

### [x] 3.3b Check script and CI

One command for the standard checks, so that they run once per commit and everybody trusts the same result.

- **Who:** Dev A writes, and tests it between long runs
- **Builds:** LLD 2, "Check script and CI": `tools/check.sh`, and a GitHub workflow that calls it on every push and pull request.
- **Files:** `tools/check.sh`, `.github/workflows/ci.yml` (first called `check.yml`), LLD 2
- **Tests first:** run by hand: a clean tree passes; uncommitted changes are named in the last line; a failing test, a build error, a memory error in `asan` and a data race in `tsan` each fail; a wrong `--bench` fails; a refused lock and a CPU that is too old each give a clear message.
- **Needs:** 3.2
- **Done when:** all of those behave. The workflow counts as **untested** until a run on GitHub has passed, which needs an approved push.
- **Commit:** `Add check script and CI`

### [postponed] 3.4 Clock experiment

**Postponed by the user on 2026-12-29. Not done, and neither change has passed.** It came back as task 4.19b, which was skipped. The rest of this task is kept as it was planned.

- **First change:** played for 15,834 games, then stopped by hand without a verdict: +2.1 ± 4.0 Elo. It is not merged. Its branch `try/clock-divisor` is kept.
- **Second change:** not built.
- **Why it can wait:** in those games, search depth looks like the main weakness, not the clock. This is a reading of the games, not a proof.
  - The median depth was only 5 to 7 half-moves. In the first 10 moves after the book, the old clock spent 0.47 seconds a move and the new one 0.35, and both had a median depth of 5.
  - In 60% of the decisive games, the winner's own score went to +1.5 or more, and stayed there, within its first 30 moves after the book.
  - A side that once claimed +3 went on to win 95% of the time.

The script's first real use, because the engine spends its clock too fast.

- **Problem:** about 6% of the remaining clock goes on each move. Measured on build 91866b1 against itself, 10 games at 15+0.15 and 10 at 15+0. With increment, the median clock left was 54% after 10 engine moves, 30% after 20, 11% after 40 and 3% after 60. Without increment it was almost the same. No game was lost on time.
- **Who:** Dev B builds, the lead runs the matches.
- **Does:** two candidates, one change per match, with the normal match recipe. Both numbers are starting guesses.
  1. **Divide by 40 instead of 25** when `movesToGo` is not known. This goes first, for two reasons. In the 100 games of 2.11 the engine made about 55 moves a side after the opening, so 25 is too few. It also shrinks both limits together, so the share of thinking that is thrown away should stay about the same.
  2. **Lower the hard limit's factor from 5/2 to 3/2.** Second, because the search discards a depth it cannot finish: a lower hard limit alone cuts off more depths, and that time is lost. Build it on `main` as it is after the first match.
- **Files:** `timebudget.cpp`, `tests/test_timebudget.cpp`, LLD 8 in the same commit
- **Tests first:** LLD 8, tests 1-5, with the hand-worked numbers of test 1 changed first
- **Also log**, in the row's note: median clock left after 20 and 40 engine moves for both versions, worked out from the move times in the PGN.
- **Laptop:** 10 cores, 2 to 13 hours per match, like any small change (section 4)
- **Needs:** 3.3
- **Done when:** both matches are logged, and each change that passed is merged. The bench total is unchanged, because bench has no clock. If neither passes, keep the current formula and say so in the stage report.
- **Commit:** `Spread the clock over more moves` and `Lower the hard time limit`, on branches `try/clock-divisor` and `try/clock-hard`

The time group in 6.4 still comes on top of the result.

### [x] 3.5 Close stage 3

- **Who:** The lead
- **Does:** the first match against Stockfish: `tools/match.sh --fixed 400 --anchor 1320 main`. Raise the level and repeat if we score above 75%. DESIGN.md asks for this at the end of every stage. Stages 1 and 2 come before the script exists, so this is the first. Write the stage report (section 5), and have QA check it. Compare the numbers in "How much QA checks" with stage 3's, to see whether the limits and the supervisor helped.
- **Laptop:** 10 cores, 15 minutes per level
- **Needs:** 3.3b. Not 3.4, which is postponed.
- **Done when:** the Stockfish result is logged, and the report has the comparison.
- **Commit:** `Finish stage 3`
- **User:** approves the push.

## 9. Stage 4: getting stronger

**Result:** a much stronger engine, with a match behind every step.

Every row of the LLD 13 table is one task, **in that order**, using the match recipe. Two things to know:

- **Some rows are foundations.** Rows 1 (Table), 2 (zero-window), 4 (history) and 5 (exchange evaluation) are used by later rows. If one of them does not pass, it is almost certainly a bug. Look for it, then **stop and ask the user**. Do not go on without it. Any other failed row is simply left out, and later formulas that mention it drop that term.
- **Row 1 gains less than you may expect.** A Table hit can end a node only when the window is zero wide, and that hardly ever happens before row 2. Until then, Table mainly helps by suggesting the first move.

### [x] 4.0 Mistake collection

A small set of positions where our engine went clearly wrong, so that we can see whether each row fixes any of them. **For information only.** Matches still decide what is merged. Otherwise we would tune the engine for this test.

- **Who:** Dev B, before 4.6a. The lead runs the collection.
- **Builds:** one script and one file.
  - `tools/mistakes.py collect GAMES.pgn` picks random positions from games we already have, with a fixed seed and at most one per game. It takes only positions after the book where our engine's own score was within ±3 pawns. Stockfish searches each one for 2 million positions with `MultiPV` 4, and then our move alone, with `searchmoves` **(P)**.
  - It keeps a position if our move was at least 150 centipawns worse than Stockfish's best **(P)**. The good moves are those within 50 centipawns of the best **(P)**. If all four lines are that close, the position is dropped. A mate counts as 1500 centipawns, and no score counts as more **(P)**, so keeping +20 instead of mating is not a mistake.
  - It stops at 300 kept positions or 4,000 checked, whichever comes first **(P)**. The run is also cut off after 2 hours, and then keeps what it has.
  - `tools/mistakes.txt` has one line per kept position: `<FEN> | <good moves>`, such as `... w KQkq - 0 9 | e2e4 d2d4`.
  - `tools/mistakes.py count PROGRAM` gives every position to that build with `ucinewgame` and `go nodes 2000000` **(P)**, about what a move gets in our matches, and prints one line: how many of them it still gets wrong.
- **Keep it simple:** Python's standard library only. The moves in our game files are written like `Nf3`. The script matches them to the legal moves that Stockfish lists with `go perft 1`, so nothing has to be installed.
- **Files:** `tools/mistakes.py`, `tools/mistakes.txt`
- **Tests first**, by hand: moves that need care (castling, promotion, en passant, two knights that can reach the same square); a three-line file where the right count is known; a program that crashes gives an error and not a count.
- **Reading the count:** `main` starts near the worst possible count, because these positions were chosen where it failed. Any different build therefore fixes some of them by chance, so a small drop means nothing.
- **Stage 5:** these positions are not used there: 300 are nothing next to the 30 million and more of each round. Stockfish's scores and moves are **never** training targets: the net learns only from our own engine's games.
- **Laptop:** 2 cores for at most 2 hours, once. This is an estimate, not a measurement. Before the run, tell the user the cores and the time, and wait for a yes.
- **Needs:** stage 3
- **Done when:** the file is there, someone has looked over 20 of its positions, and the count for `main` is written here.
- **Result, 2026-12-29:** 300 positions kept of 3,275 checked, in about an hour and a half. 20 of them were looked over. The count for `main` (3f05a69) is **265 of 300 wrong**.
- **Commit:** `Add mistake collection`, on `main`, no match

### [x] 4.1 Table on its own

- **Who:** Dev A, alongside 4.6a.
- **Builds:** the `Table` class. Search does not use it yet.
- **Files:** `table.h/.cpp`
- **Tests first:** LLD 12, tests 1-6, then 9
- **Needs:** stage 3
- **Done when:** task check passes, `threads` is clean under `tsan`, the bench total is **unchanged**, and `tools/mutate.sh table` has every survivor dealt with.
- **Commit:** `Add transposition table`, on `main`, no match

### [x] 4.6a Exchange evaluation on its own

- **Who:** Dev B, alongside 4.1 and 4.2. It is exact logic that nothing uses yet, so it is the one part of this stage that is truly independent.
- **Builds:** `seeAtLeast`, LLD 13, "Exchange evaluation".
- **Files:** `moveorder.h/.cpp`, `tests/test_moveorder.cpp`
- **Tests first:** LLD 13, test 1
- **Needs:** stage 3
- **Done when:** task check passes, the bench total is **unchanged**, and a mutation run on `moveorder` leaves no unexplained survivor in the exchange code.
- **Commit:** `Add exchange evaluation`, on `main`, no match

### [x] 4.2 Row 1: Table in search

- **Who:** Dev A. Dev B finishes 4.6a.
- **Builds:** "Use in search" in LLD 12; `Features`; the `Hash` option; `hashfull`; `main` owning `Table`. The Table move goes in through the "move to try first" input from 2.6, so this task does **not** edit `moveorder`, which Dev B has in 4.6a. If that input turns out not to be enough, wait until 4.6a is merged.
- **Files:** `search.h/.cpp`, `uci.h/.cpp`, `bench.h/.cpp`, `main.cpp`
- **Tests first:** LLD 12, tests 7 and 8; the rest of LLD 10, test 8. (A search that really reaches `MaxPly` was planned here too. It is not possible yet: without row 2, Table can hardly end a node early, and the longest line found was 52 half-moves of 128. It moves to 4.7.)
- **Needs:** 4.0, 4.1
- **Done when:** LLD 9 test 8 still passes with all `Features` off, and the match passes.
- **Commit:** `Use the transposition table in search`

### Rows 2 to 18

**How two devs share this.** The rows are a chain, and nearly all of them edit `search.cpp`, so two rows are never *built* at once. The devs take turns instead:

- While one dev's row is with QA or in its match, the other dev reads the LLD for the next row, and writes no code yet. A draft on top of a row that then fails has to be taken apart again, which costs more than it saves.
- When the result is in and `main` is final, the other dev branches from `main` and builds the next row.
- Only one row is ever waiting for a match.

Each is one commit on its own branch, then the match recipe. Starting formulas are in LLD 13. All numbers go in `shortcuts.h`, which row 4 creates. From row 6 on, LLD 13 test 6 is part of the task check for every row.

| Task | Dev | Row | Files besides `search.cpp` | Tests first | Needs | Commit |
|---|---|---|---|---|---|---|
| [x] 4.3 | A | 2 Zero-window | | LLD 13, test 4 | 4.2 | `Add zero-window search` |
| [x] 4.4 | B | 3 Killers | `moveorder` | LLD 13, test 2, for the groups that exist so far | 4.3, 4.6a | `Try killer moves early` |
| [x] 4.5 | A | 4 History | `moveorder`, `shortcuts.h` | LLD 13, test 3; extend test 2 | 4.4 | `Order quiet moves by history` |
| [x] 4.6b | B | 5 Exchange evaluation | `moveorder` | Complete LLD 13, test 2; quiescence skips a losing capture | 4.5, 4.6a | `Use exchange evaluation in search` |
| [x] 4.7 | A | 6 Check extension | `shortcuts.h` | LLD 13, test 6; a search that reaches `MaxPly`, for the guards in `search` and `quiesce` and the size of `keys`. It was too slow in 4.3: the best line was 93 of 128, from `k7/1p1p2p1/1PpP2P1/p1P5/P7/8/8/6K1 b - - 0 1` | 4.3 | `Extend checks` |
| [x] 4.8 | B | 7 Aspiration window | `shortcuts.h` | Widening function: doubles, moves only the failing side, stops at the full window | 4.3 | `Add aspiration windows` |
| [x] 4.9 | A | 8 Reverse futility | `shortcuts.h` | Condition function at and either side of its limit | 4.3 | `Add reverse futility pruning` |
| [x] 4.10 | B | 9 Null move | `shortcuts.h` | LLD 13, test 5, on the condition function; never twice in a row | 4.3 | `Add null move pruning` |
| [x] 4.11 | A | 10 Late move reduction | `shortcuts.h` | Reduced depth always between 1 and `depth - 1`, for every depth and move number | 4.5 | `Reduce late moves` |
| [x] 4.12 | B | 11 Late move pruning | `shortcuts.h` | Condition function; the first move is always searched | 4.5 | `Prune late quiet moves` |
| [x] 4.13 | A | 12 Futility | `shortcuts.h` | Condition function; never the first move | 4.3 | `Add futility pruning` |
| [x] 4.14 | B | 13 Exchange pruning | `shortcuts.h` | Condition function, quiet and noisy | 4.6b | `Prune losing exchanges` |
| [x] 4.15 | A | 14 Internal reduction | `shortcuts.h` | Condition function | 4.2 | `Reduce when no best move is known` |
| [x] 4.16 | B | 15 Improving | `shortcuts.h` | Condition function, including the first 2 plies and after a check, where there is no earlier value | 4.9, 4.12 | `Prune less when improving` |
| [x] 4.17 | A | 16 Continuation history | `moveorder` | LLD 13, test 3 for this table; skipped after a pass | 4.5 | `Add continuation history` |
| [x] 4.18 | B | 17 Singular extension | `shortcuts.h` | Condition function; the LLD 9 mate tests at depth 10, so that it really runs; test 6 | 4.2, 4.7 | `Extend singular moves` |
| [failed] 4.19 | A | 18 Time by stability | `shortcuts.h` | Factor for changed, steady and in between; never above the hard limit | 4.2 | `Use more time when the best move changes` |

The "condition function" is the small inline function in `shortcuts.h` that says whether a shortcut applies. These tests check that it is wired up correctly. Whether the numbers are good is a question for the match, so `shortcuts.h` gets no mutation run.

**Laptop:** a match per row, 10 cores, 2 to 13 hours each. Overnight is ideal.

**Backup points:** after 4.2, 4.6b, 4.11 and 4.16 are logged, the lead asks the user to approve a push of `main` (section 2, "Pushing"). If the user says no, carry on without pushing.

If a "Needs" row other than a foundation failed, treat it as met. For 4.16, use whichever of rows 8 and 11 survived, and skip the task if neither did. For 4.18, if row 6 failed, keep its length limit anyway.

### [skipped] 4.19b Clock settings again

**Skipped by the user on 2026-12-31. Neither match was played.** Both changes make the engine spend its clock more slowly, and that is no longer needed. Rows 1 to 17 already leave a median of 51% after 20 moves and 28% after 40, against 26% and 7% in stage 3. The first match of row 18 also suggests that thinking less costs strength. The time settings can be tuned in 6.4. The rest of this task is kept as it was planned.

- **Who:** Dev B builds, the lead runs the matches.
- **Does:** both changes of the postponed task 3.4, in the same order and one match each, right after row 18. Each is built and tested against `main` as it is then, because the search will be different. The result from stage 3 does not count here.
- **Files, tests, laptop, commits:** as in 3.4. Build the first change again on `main`, and use the old branch `try/clock-divisor` only as an example.
- **Needs:** 4.19
- **Done when:** both matches are logged, and each change that passed is merged.

### [x] 4.20 Second chances

- **Who:** The dev who wrote the row.
- **Does:** retry a failed row once, using the match recipe, but only if there is a concrete reason to think that a bug or a badly chosen number made it fail. The reason is written down first. Other failed rows stay out.
- **Needs:** 4.3 to 4.19b
- **Done when:** every failed row has either a logged retry or one line here saying why it gets none.
- **Commit:** as for the row itself

**Row 18, time by stability: got a retry.** Its numbers were badly chosen. It lost with -3.5 ± 6.2 Elo over 5,876 games (2026-12-31).

- The best move had been steady far more often than it had just changed, so the row mostly saved time. In the first 10 moves after the book it thought 13% less, and searched 0.34 half-moves less deeply. At the end of a game it had 30% of its clock left, against 20% without the row.
- So the match tested "think less" more than "think when it matters".
- Retry with × 8/5 after a change and × 9/10 when steady. Worked out from the search times of 300 positions, these keep the average thinking time about the same: 119 ms against 120 with 2 seconds on the clock, and 183 against 181 with 4 seconds. The old numbers gave 109 and 164.
- **Result: unclear**, +2.2 ± 3.2 Elo over the full 20,000 games (2027-01-01). Unclear counts as a fail (LLD 11), and a row gets only one retry, so it stays out. Both commits are kept on `try/stability-1` and `try/stability`. If it helps at all, then by very little, so 6.4 does not tune it either.

No other row failed.

### [x] 4.21 Close stage 4

- **Who:** Dev A takes `search`, Dev B takes `moveorder` (and `table`, if needed). The lead runs the rest.
- **Does:** mutation runs on `search` and `moveorder`, and on `table` only if it changed after 4.1; one `tools/check.sh --slow --windows`, which covers the tests, the sanitizers and the Windows build; the bench total of the Windows program; compliance; 400 games against Stockfish, starting at level 1920 or higher. Write the stage report (section 5), and have QA check it.
- **Laptop:** under an hour, plus the mutation runs
- **Needs:** 4.20
- **Done when:** all clean, and the Stockfish result is logged.
- **Commit:** `Finish stage 4`
- **User:** approves the push.

## 10. Stage 5: the net

**Result:** a net trained on the engine's own games replaces the hand-written evaluation.

Datagen and the net maths share no files, so the two devs work side by side until 5.6. If 5.4 is late, it can be finished while round 1 is being generated.

### [x] 5.1 Install the training tools (user, with the session's help)

- **Who:** The user and the lead.
1. Rust, inside WSL, from the official installer at https://rustup.rs, with the `minimal` profile. Bullet needs 1.87 or newer. Installed on 2027-01-01: 1.101.0.
2. Three packages from NVIDIA's source for **Ubuntu 26.04** (`cuda-keyring`, see https://developer.nvidia.com/cuda-downloads): `cuda-cudart-dev-13-3`, `cuda-nvrtc-dev-13-3` and `libcublas-dev-13-3`, 0.9 GB to download. The plan first named the full toolkit from a separate WSL source. Bullet links only these three libraries, and NVIDIA has retired the WSL source. **Do not use Ubuntu's own `nvidia-cuda-toolkit`.** It is version 12.4, and the RTX 5060 needs 12.8 or newer. Nothing newer than the Windows driver's CUDA version either (13.4 on 2027-01-01). Do not install a Linux graphics driver: WSL uses the Windows one.
3. Add `export CUDA_PATH=/usr/local/cuda-13.3` to `~/.profile`, and open a new terminal.
4. The LLD 15 "Set up, once" command for `bullet-utils`.

- **Needs:** nothing, so it can be done early
- **Done when:** `cargo --version`, `nvidia-smi` and `bullet-utils help` all work, and `$CUDA_PATH/lib64` holds `libcudart.so`, `libnvrtc.so` and `libcublas.so`. There is no `nvcc`, because nothing uses it.
- **Commit:** `Record training tool versions`, updating DESIGN.md section 9

### [x] 5.2 Datagen

- **Who:** Dev B, alongside 5.4.
- **Builds:** the `datagen` command, LLD 15.
- **Files:** `datagen.h/.cpp`, `uci.cpp`
- **Tests first:** LLD 15, tests 2, 3, 4, 5, 1, 6. The ending rules are a pure function over a list of scores, so they come first.
- **Needs:** stage 4
- **Done when:** task check passes with an unchanged bench total; mutation run on `datagen` reviewed.
- **Commit:** `Add self-play data generation`

### [x] 5.3 Data scripts and trial run

- **Who:** Dev B. The lead runs the trial.
- **Builds:** `tools/datagen.sh` and `tools/prepare.sh`, LLD 15.
- **Careful:** `bullet-utils` prints a message but still reports success when lines are bad. `prepare.sh` must therefore stop if `convert` prints `error parsing`, or if `validate` does not print `No invalid positions!`.
- **Tests first:** a file with one broken line makes `prepare.sh` fail; an existing round is never overwritten.
- **Laptop:** 10 minutes
- **Needs:** 5.1, 5.2
- **Done when:** a 10-minute run into `data/r0/` goes through `prepare.sh`; the measured positions per hour replaces the estimate in section 4; the user and session have looked over 100 random lines, and the wins, draws and losses are plausible.
- **Commit:** `Add data generation scripts`

### [x] 5.4 Net maths

- **Who:** Dev A, alongside 5.2.
- **Builds:** `Network`, `refresh`, `update`, `evaluate` with plain and AVX2 versions. No embedded net yet, and Search does not use any of it.
- **Files:** `nnue.h/.cpp`
- **Tests first:** LLD 14, tests 1-4, with invented nets
- **Needs:** stage 4
- **Done when:** task check passes with an unchanged bench total; `tools/mutate.sh nnue` has every survivor dealt with; `windows` builds.
- **Commit:** `Add net evaluation maths`

### [x] 5.5 Training program

- **Who:** Dev A. Write it alongside 5.3, then check it once the trial data exists.
- **Builds:** `tools/train/`, LLD 15, "Training program".
- **Files:** `tools/train/Cargo.toml`, `Cargo.lock`, `src/main.rs`; add `tools/train/target/` to `.gitignore`
- **Check:** a trial with 1 superbatch on `data/r0/` produces a `quantised.bin` of exactly 197,440 bytes and prints 10 reference scores. Put the superbatch count back to 40 afterwards.
- **Needs:** 5.1 to start, 5.3 to finish
- **Done when:** the check passes, and the time for one superbatch, times 40, is in section 4.
- **Commit:** `Add training program`

### [x] 5.6 Round 1: data and training

- **Who:** The lead runs it. No dev is needed.
- **Does:** LLD 15, steps 1 to 6 for round 1.
- **User:** walks through `main.rs` with the session first.
- **Laptop:** about 1.7 hours for data on 10 cores, then about 3 minutes of training on the graphics card
- **Needs:** 5.3, 5.5
- **Done when:** `prepare.sh` reports no errors, the training loss falls and levels off, and the last checkpoint exists.
- **Result, 2027-01-02:** 30,018,509 positions from 318,261 games in 1 hour 46 minutes, made by commit `4dfd87f`. White won 33% of the games, 31% were drawn and Black won 36%. Training took 3 minutes. The loss fell from 0.0445 in the first superbatch to 0.0417 in the last, and hardly changed after the 20th.
- **Commit:** none. Data and checkpoints stay out of Git.

### [x] 5.7 Embed the net and switch to it

- **Who:** Dev A only. It touches most of the engine.
- **Builds:** `net_data.cpp`, one `Accumulator` per half-move in `Searcher`, and Search calling the net. Deletes `evaluate.h/.cpp` and `tests/test_evaluate.cpp`.
- **Files:** `net_data.cpp`, `nets/net.bin`, `nets/reference.txt`, `search.h/.cpp`, `uci.cpp` (`d` shows the net's score), `CMakeLists.txt`, `mull.yml` (drop the `evaluate.cpp` line), `tests/test_search.cpp` (the minimax in LLD 9 test 8 must now use the net too)
- **Tests first:** LLD 14, test 7 **first of all**, then 5, 6, and 3 again with the real net.
- **Needs:** 5.4, 5.6
- **Done when:** the task check passes in `asan`, `release` and `windows`, a net file of the wrong size stops the build, and the branch `try/net-1` wins its match.
- **If it loses:** follow "If a net loses" in LLD 15, in that order. If round 1 still fails, stop and talk to the user about public Leela data.
- **Result, 2027-01-02:** net 1 won 368 of 418 games, lost 25 and drew 25, which is about +400 Elo over the hand-written evaluation (350 to 460). The match took 14 minutes. Both versions searched equally deep, about 16 half-moves. On the 300 collected mistakes, 61 are still wrong, and 114 before.
- **Commit:** `Replace the hand-written evaluation with the first net`

### [ ] 5.7b The user's experiment: start the games from real openings

- **Question, asked by the user:** does self-play that starts from real openings train a better net than self-play that starts from 8 or 9 random moves?
- **Who:** Dev B for the code. The lead runs the long jobs.
- **Builds:** the `openings` option of `datagen`, LLD 15, "Starting from openings", and an option of `tools/match.sh` that picks the openings file.
- **Data:** 30 million positions, as in round 1, with the same settings and the same engine. By then `main` searches with net 1, so the code goes on a branch from `4dfd87f`, the commit that made round 1. Its bench total must still be 600170, which shows that only the start of the games changed. The round is called `r101`, so that it does not mix with the others.
- **Training:** the same program and settings as net 1, on `r101` alone. It runs from the branch `try/openings`, where `SCALE` in `main.rs` is still **400**. Task 5.8 changes it on `main`, and that number also turns each search score into the 25% part of the training target. With another `SCALE`, the two nets would differ in their targets too, and the match could not say which difference mattered.
- **In the match** both versions use the same scale in `evaluate`, the one `main` has by then. The trainer prints its reference scores at 400, so those for `nets/reference.txt` are multiplied by `main`'s scale / 400.
- **Two halves of the book.** Matches start from the same book. A net trained on those openings would then be tested on positions it has already seen, and could win for that reason alone. So the self-play uses only the odd-numbered openings, and the match only the even-numbered ones. That leaves 17,350 openings for each, and 20,000 games need 10,000. The halves share no opening and no final position. One move later they can still meet, in 1.4% of the positions, which is too few to matter.
- **Match:** the net from openings against net 1, otherwise the same commit, with the match recipe.
- **Decision, fixed before the match:**
  - **It passes:** the net from openings replaces net 1. Later rounds start from the odd-numbered openings, and round 2 trains on `r101` and `r2`. All later matches use the even-numbered openings.
  - **It fails or is unclear:** net 1 and the random starts stay, because they need no extra code or file. The code is not merged.
- **What it cannot show:** each way gets one net, and two nets from equal data can differ a little by chance. A narrow result is therefore weak evidence about openings in general. The games from openings also have hardly any positions from before move 9, which is part of what is being compared.
- **Not a training target:** the book's moves only set up the start. The net learns from the positions after them, with our engine's own scores and results.
- **Files:** `datagen.h/.cpp`, `uci.cpp`, `tools/datagen.sh`, `tools/match.sh`
- **Tests first:** LLD 15, tests 7 and 8
- **Laptop:** about 1.7 hours of self-play on 10 cores, 3 minutes of training and a match of up to 13 hours. **Each needs its own yes from the user.**
- **Needs:** 5.7. The match also waits for 5.8, because games are ended at fixed centipawn scores. 5.8 does not touch the data, which comes from the old engine. If the net from openings wins, its scale is measured too.
- **Done when:** the match is logged, and the result and the start that later rounds use are written here.
- **Commit, if it passes:** `Start self-play from real openings`

### [ ] 5.8 Refit two rules to the net's scale

- **Who:** Dev B only.
- **Why:** the numbers in rules 8 and 12 were chosen for the old evaluation. Net 1's scores are 2.37 times as large, measured on 10,000 positions from round 1. The plan was to multiply the numbers in both rules. But the same mismatch is in the root's window, in the ending rules of `datagen` and in the limits at which `tools/match.sh` ends a game: 600 centipawns were 6 pawns, and are about 2.5 now.
- **Does:** brings the net's scores back to the old scale instead, with one number: the 400 in `evaluate` becomes 169 (400 / 2.37) **(P)**. `SCALE` in the training program gets the same value, so that the scores of round 2 still mean the same winning chance. **This also changes the training target from round 2 on, on purpose:** a search score of +200 counts as a 77% winning chance at 169, and as 62% at 400. That holds for round 1's old scores too when round 2 trains on both. A gain in round 2 can therefore come from the new data, from the new target or from both. `nets/reference.txt` is scaled along. Rules 8 and 12 stay as they are. Delete round 1's text files after this task and 5.7b, not before.
- **Files:** `nnue.cpp`, `tools/train/src/main.rs`, `nets/reference.txt`, and tests with numbers worked out for 400
- **Needs:** 5.7
- **Done when:** the result is written here, and the match is logged if there was one. If it fails, the scale stays, and the limits in `datagen` and `tools/match.sh` are multiplied instead, which needs no match.
- **Commit:** `Bring the net's scores to the old scale`

### [ ] 5.9 Further rounds

- **Who:** The lead runs the long jobs. Dev B makes the branch for each net.
Repeat for round `N` = 2, 3, and so on, with the amounts in the LLD 15 "Rounds" table:

1. `tools/datagen.sh N POSITIONS`, then `tools/prepare.sh N`. **About 3.4 to 5.7 hours.**
2. Train on the files the table names.
3. On branch `try/net-N`, replace `nets/net.bin` and `nets/reference.txt`. LLD 14 tests 5 and 7 must pass.
4. Match recipe. After a pass, delete the text files of that round.

- **Needs:** 5.8
- **Done when:** one round from round 3 on has failed to gain. If round 2 fails, round 3 is still done. This holds while the laptop does the work, because one more round costs about 6 hours of data, the training and a match of up to 13 hours. If a second, always-on PC takes over, it is two rounds in a row again.
- **Commit, per winning round:** `Add net from round N`

### [ ] 5.10 Close stage 5

- **Who:** As 4.21, with Dev A also taking `nnue`.
- **Does:** the same list as 4.21, with `nnue` in place of `table`. Mutation runs only on parts whose code or tests changed since their last reviewed run. Add a match of the current version against the last commit before 5.7. The stage report is part of the list.
- **Needs:** 5.9
- **Done when:** all clean, and the net beats the hand-written evaluation clearly.
- **Commit:** `Finish stage 5`
- **User:** approves the push.

## 11. Stage 6: more threads, tuning, Lichess

### [ ] 6.1 Lazy SMP

- **Who:** Dev A, alongside the start of 6.3.
- **Builds:** `ParallelSearch`, the `Threads` option, atomic position counters. LLD 16.
- **Files:** `search.h/.cpp`, `uci.h/.cpp`, `bench.cpp` (always one thread, whatever `Threads` says)
- **Tests first:** LLD 16, tests 1-4
- **Needs:** stage 5
- **Done when:** the bench total is unchanged; the whole `threads` suite is clean under `tsan`; `search` and `uci` survivors reviewed.
- **Commit:** `Add multi-threaded search`, on branch `try/smp`. It cannot affect one-thread play, so 6.2 is its match.

### [ ] 6.2 Prove the threads help

- **Who:** The lead.
- **Does:** `tools/match.sh --threads 2:1 try/smp try/smp`, then the same with `--threads 4:1`. First check in `fastchess.log` that no engine lacks the `Threads` option: fastchess only warns about that, and would play on with one thread.
- **Laptop:** 10 cores, 2 to 6 hours each if the gain is large, as expected
- **Needs:** 6.1
- **Done when:** both pass and the branch is merged.
- **Commit:** `Log match: threads passed`

### [ ] 6.3 Tuning build

- **Who:** Dev B, alongside 6.1 for `shortcuts.h` and CMake. Leave `uci.cpp` until 6.2 is merged, because 6.1 is using it.
- **Builds:** the number list in `shortcuts.h` as one macro, and the `tune` preset. LLD 17. The late move reduction table must be rebuilt when one of its numbers changes.
- **Files:** `shortcuts.h`, `CMakePresets.json`, `CMakeLists.txt`, `uci.cpp`
- **Tests first:** in the `tune` build, each number appears as an option, setting one changes the search, and out-of-range values are refused.
- **Needs:** stage 5 to start, 6.2 to finish
- **Done when:** the bench total is unchanged in both `release` and `tune`.
- **Commit:** `Make search numbers tunable`

### [ ] 6.4 Tuning rounds

- **Who:** The lead runs the tuner. Dev B commits the values.
Set up weather-factory outside the repo, at the commit in LLD 17. Then, for each group:

1. Choose up to 12 related numbers. Suggested groups: pruning margins (rules 8, 12, 13); reductions and null move (9, 10, 11, 14); time (LLD 8); and last, history and singular (4, 16, 17), because these rules gained only about 20, 14 and 7 Elo as a whole. Rule 18 is in no group: it is not in the engine.
2. Run about 20,000 games, 10 at once. **About 13 hours.**
3. Put the new values in one commit and use the match recipe.

The numbers in LLD 8 live in `timebudget.cpp`, so the tuner cannot reach them until they join the list. Do that only if this group is reached.

- **Needs:** 6.3
- **Done when:** each group has been tried once.
- **Commit, per winning group:** `Tune <group> numbers`

### [ ] 6.5 Lichess bot (optional)

- **Who:** The user and the lead. Dev B builds the option below.
- **Does:** LLD 17, "Lichess bot", outside the repo.
- **First, before the bot goes online:** add a UCI option `Move Overhead`, in milliseconds, that replaces the fixed 30 ms margin in `timebudget.cpp`. Default 30, so nothing changes locally. Online, every move also loses time to the network, so the margin must be adjustable. Update LLD 8 and the options list in LLD 10 in the same commit, and test first, like any engine code.
- **Then test games with no extra time per move.** LLD 17 lets the bot accept 1+0, and this is where the engine can lose on time: with under about 31 ms left, a move costs more than its budget (found in 2.8, accepted by the user).
- **If 6.4 also reaches the time numbers:** this option goes in first, and the tuner leaves the margin alone. It is a safety setting, not a strength setting.
- **User:** creates the account and token, types the token in, and decides when the bot is online.
- **Needs:** 6.2
- **Done when:** the bench total is unchanged with the default; test games without increment show no time losses at the chosen setting; the bot has finished one rated or casual game.
- **Commit:** `Add the Move Overhead option`. None for the bot itself

### [ ] 6.6 Close the project

- **Who:** As 4.21, with both devs sharing the mutation runs.
- **Does:** the same list as 4.21, plus the parts that need every survivor investigated. Mutation runs only on parts whose code or tests changed since their last reviewed run. Play 400 games against Stockfish with one thread. The stage report is part of the list.
- **Needs:** 6.4
- **Done when:** DESIGN.md section 1, "The finished project can", is true line by line, and step 4 there is marked done.
- **Commit:** `Finish stage 6`
- **User:** final review, and approves the push.
