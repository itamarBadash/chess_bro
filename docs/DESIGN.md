# chess_bro: high-level design

This document covers the whole project and stands on its own. It is the input for the low-level design.

**Contents**

1. Purpose and goals
2. How to use this document
3. How the engine works, in brief
4. Architecture
5. How the parts communicate
6. Design decisions and why
7. Threading
8. Testing
9. Environment
10. Build order
11. Risks
12. What the low-level design must settle
13. Licensing
14. Glossary

## 1. Purpose and goals

Build a chess engine in the style of Stockfish: fast search on the CPU, guided by a small neural net trained on the engine's own games. We write the engine in C++ ourselves, in small steps, with proof at each step that it is correct and getting stronger.

**The finished project can:**

- play full, legal games in any chess app that supports UCI, on Windows and Linux;
- judge positions with a net trained on its own games;
- use several CPU cores for one move;
- prove, by automated matches, that each version is stronger than the last;
- optionally, play on Lichess as a bot.

There is no fixed strength target. Success is steady, measured improvement.

**Not goals:** a Leela-style engine, our own chessboard UI, a long hand-tuned evaluation, Chess960, pondering (thinking on the opponent's time), MultiPV (showing several best lines) and endgame tablebases.

## 2. How to use this document

**The project runs in this order. Do not skip ahead.**

| Step | Output | Status |
|---|---|---|
| 1. High-level design | `docs/DESIGN.md` (this file) | Done |
| 2. Low-level design, for the whole project | `docs/LOW_LEVEL_DESIGN.md` | Done |
| 3. Implementation plan | `docs/IMPLEMENTATION_PLAN.md` | Done |
| 4. Implementation | Code and tests | **Next** |

**Rules for every session**

1. **Git identity.** Every commit and pull request is the user's, under the name and email in this repo's Git config. Do not add `Co-Authored-By`, "Generated with" or any other AI attribution, and do not change the author or committer. This overrides any default attribution instruction.
2. **Where to work.** The repo is `~/chess_bro` in the WSL `Ubuntu` distro. From Windows it is `\\wsl.localhost\Ubuntu\home\itaba\chess_bro`. Run Git, builds and tests inside WSL.
3. **Documents.** All `.md` files go in `docs/`.
4. **Changing a decision.** Decisions here are settled. If one proves wrong, raise it with the user, then update this file in the same commit as the change.
5. **Explanations.** The user knows C++ but not Rust, and prefers plain language. Walk them through any Rust, such as the training config.
6. **During implementation:** write the failing test first, and build one stage at a time.
7. **Who implements:** two dev agents build, and a separate QA agent checks their work. Nothing reaches `main` until QA passes it, except documents. QA works within a fixed budget, set by the risk of the change. A read-only supervisor can remove work or stop and ask the user, but never add any. Section 5 of `docs/IMPLEMENTATION_PLAN.md` says how.
8. **At most 10 of the 20 cores.** This is the total for everything that runs at once: matches, builds, tests, mutation runs, data generation and tuning. The user works on this PC, and 18 games at once made it unusable. Before any long run, tell the user how many cores it takes and for how long, and wait for a yes.

## 3. How the engine works, in brief

A chess engine needs three abilities:

- **Rules:** list every legal move in a position.
- **Search:** look ahead. "If I go here, they go there, then I..."
- **Evaluation:** give a position a score when search cannot look any further.

Looking at everything is impossible. With about 35 moves per turn, 6 half-moves is already about 2 billion positions. **Alpha-beta search** solves most of this: once one reply shows that a move is bad, the rest of that move's replies can be skipped without changing the result. Further shortcuts skip moves that are *probably* bad, which is riskier and must be proven in matches.

**Evaluation** starts as simple piece counting and later becomes an **NNUE**, a small neural net designed for CPUs. A move changes only a few pieces, so the net updates its previous totals instead of starting again. It uses small whole numbers, which CPUs process quickly.

**Why this style and not Leela's:** Leela uses a very large net on a GPU, and needed billions of self-play games from volunteers. This approach suits one computer, works early, and improves in small steps.

## 4. Architecture

### The whole system

```
   PLAYING                          IMPROVING

  Chess app or                 Match runner (fastchess)
  Lichess bridge               old version vs new version
       |                                |
       | UCI text                       | UCI text
       v                                v
  +--------------------------------------------------+
  |                  chess_bro engine                |
  |                                                  |
  |   UCI ----> Search ----> Movegen --> Position    |
  |    |          |  |                       |       |
  |    |          |  +-----> Evaluate        v       |
  |    |          v             ^         Attacks    |
  |    +------> Table           |                    |
  |                             | net built in       |
  |   Datagen --> Search        |                    |
  +------|----------------------|--------------------+
         | positions file       | quantised.bin
         v                      |
      Bullet trainer (GPU) -----+
```

There is one engine program. Playing, benchmarking and generating training data are modes of it. Matches and training use existing outside tools, which only exchange text or files with the engine.

### Parts of the engine

Each part depends only on parts above it.

| Part | Job | Depends on | Arrives in stage |
|---|---|---|---|
| **Attacks** | Lookup tables: which squares a piece attacks | - | 1 |
| **Position** | Board state, FEN, playing a move, "is this square attacked?", fingerprint | Attacks | 1 |
| **Movegen** | Lists moves | Attacks, Position | 1 |
| **Evaluate** | Scores a position | Position | 2, replaced by the net in 5 |
| **Table** | Remembers positions already searched | - | 4 |
| **Search** | Picks the best move within the time budget | Position, Movegen, Evaluate, Table | 2, extended in 4 and 6 |
| **UCI** | Talks to chess apps | Position, Movegen, Search, Table | 2 |
| **Datagen** | Plays the engine against itself and writes training positions | Position, Movegen, Search, Table | 5 |

- **Attacks is separate** because both Position (king safety, en passant fingerprint) and Movegen need it. Without it they would depend on each other.
- **UCI needs Movegen** to turn text such as `e2e4` into a real move, and **Table** to resize or clear it.
- **Search never prints or reads input.** That lets UCI, bench, Datagen and tests all use it the same way.

### Outside tools

| Tool | Job | Connects by |
|---|---|---|
| Any UCI chess app | Playing against the engine | UCI text |
| fastchess | Old-vs-new matches | UCI text |
| Bullet | Trains the net on the GPU | Files |
| lichess-bot (optional) | Connects the engine to Lichess | UCI text |

### Repo layout

| Folder | Holds |
|---|---|
| `include/` | The engine's headers (`.h`) |
| `src/` | Engine code (`.cpp`). Everything except the program's entry point is built as a library, shared by the engine and the tests |
| `tests/` | Unit tests |
| `tools/` | Match script, opening book and training config |
| `nets/` | The current net. At about 200 KB it is small enough to keep in Git |
| `docs/` | All documents |
| `data/` | Training positions, kept out of Git |

## 5. How the parts communicate

Inside the engine, everything is plain function calls. The only outside boundaries are UCI text and files.

### What crosses each boundary

| From -> to | What | How |
|---|---|---|
| Chess app <-> UCI | Commands and replies | Text on stdin and stdout |
| UCI -> Search | Position, earlier fingerprints, `Limits` | Copied at the start |
| UCI -> Search, while running | `stop` | Atomic flag, checked every few thousand positions |
| Search -> UCI | Progress and best move | Callback |
| Search -> Movegen, Evaluate | Position | Direct call, read-only |
| Search <-> Table | Fingerprint, score, depth, best move | Shared memory, atomic entries |
| Datagen -> Bullet | Scored positions | File |
| Bullet -> Evaluate | Net weights | `quantised.bin`, embedded when the engine is built |

### Flow A: playing one move

1. The chess app sends `position startpos moves e2e4 ...`, then `go wtime 60000 ...`.
2. The UCI thread parses it into a `Position`, the fingerprints of all earlier positions in the game, and `Limits` (clock times, depth, nodes or infinite).
3. UCI clears `stop`, hands all three to Search **by copy**, starts the search, and goes back to listening. `stop` is cleared before the search starts, so an immediate `stop` command is never lost.
4. Search turns the clock into a time budget, then searches depth 1, 2, 3... For each position it:
   - checks for a draw (repetition, 50 moves, too little material);
   - asks Table whether the position is already known;
   - asks Movegen for the moves, and tries the most promising first;
   - copies the Position, plays the move on the copy, and goes one level deeper;
   - at the end of the line, follows captures until things are quiet, then asks Evaluate for a score;
   - stores the result in Table.
5. After each depth, Search reports progress, which UCI prints as `info ...`.
6. Search ends when its limits run out or `stop` is set. Unfinished work is thrown away and never stored in Table. The answer is the best move from the last completed depth, or any legal move if stopped before depth 1 finishes. UCI prints `bestmove ...`. After `go infinite`, that waits for `stop`, even if the search finishes early.

### Flow B: improving the net (stage 5)

1. Datagen runs as several separate processes, each with its own seed and output file.
2. Each game starts with a few random moves, for variety. The engine then plays both sides, searching a fixed number of positions per move.
3. Datagen drops unsuitable positions and writes the rest as `FEN | score | result`.
4. The files are converted and shuffled with Bullet's utilities.
5. Bullet trains on the GPU and writes `quantised.bin`.
6. The engine is rebuilt with the new net and plays a match against the old version.
7. If it wins, the net is committed, and the loop repeats with the stronger engine.

### Flow C: accepting a change (from stage 3)

1. One command builds two Git commits with the same settings.
2. fastchess plays them against each other from an opening book, each opening once with each colour, many games at once.
3. It stops when the result is statistically clear.
4. The result is recorded in `docs/EXPERIMENTS.md`, pass or fail. Only passing changes are kept.

### Ownership

- `main` owns Table and passes it to UCI and Search.
- UCI owns the running search. It stops the search and waits for it to end before starting another, resizing or clearing Table, or quitting.
- Search owns everything else it uses. What it learns about move ordering is kept between moves of one game, and cleared by `ucinewgame` and before each bench.
- Each Datagen process has its own Table.

### UCI commands

- **Standard:** `uci`, `isready`, `ucinewgame`, `position`, `go`, `stop`, `quit`, `setoption`.
- **`go` limits:** `wtime`, `btime`, `winc`, `binc`, `movestogo`, `movetime`, `depth`, `nodes`, `infinite`.
- **Options:** `Hash` (Table size) from stage 4, `Threads` from stage 6.
- **Our own:** `perft N`, `bench`, `d` (print the board), `datagen` from stage 5.

**Bad input:** a malformed FEN or illegal move is rejected with an `info string` message, and the previous position is kept. It must never crash the engine.

## 6. Design decisions and why

### Foundations

| Decision | Why | Considered instead |
|---|---|---|
| C++20, no engine dependencies | Fast, and the user can read and maintain it | Rust: equally suitable, but the user has not learned it. Python: far too slow |
| Alpha-beta search with a small CPU net | Works early and improves in small steps on one computer | Leela style: needs far more training than one computer can do |
| Existing tools for matches and training | Both are large projects of their own | Writing our own |

### Board and moves

| Decision | Why | Considered instead |
|---|---|---|
| Bitboards (one 64-bit number per kind of piece) plus a 64-square array | Bitboards make move generation fast. The array answers "what is on e4?" at once | Array only: slower |
| Play a move by copying the position and changing the copy | No undo function, which avoids a classic source of bugs | Make and unmake: a little faster, more error-prone |
| Generate roughly legal moves, then reject those that leave the king attacked | Much simpler than handling pins up front | Fully legal generation |
| PEXT lookups for rooks, bishops and queens | Fast with little code | Magic bitboards: switch to these if older AMD CPUs, where PEXT is slow, ever matter |
| Fingerprint keys from a fixed seed | Bench totals are the same on every run | Random keys |
| Fingerprint includes the en passant square only when such a capture is actually possible | Otherwise some repetitions are missed | Always including it |

### Search and scores

| Decision | Why |
|---|---|
| Scores are whole-number centipawns, from the side to move's point of view | One convention everywhere avoids sign errors |
| Mate scores count moves from the root. Table stores them counted from the stored position, and converts both ways | Otherwise the engine may see a mate but never play it |
| Search keeps the list of earlier fingerprints. UCI supplies those from the game so far | A copied Position has no history, and repetition needs one |
| Checkmate takes priority over the 50-move rule | That is the rule |
| A fixed maximum line length, checked everywhere | Arrays cannot overflow |
| A safety margin on the clock | Communication takes time, and losing on time is a bug |
| Search shortcuts are added one at a time, each with its own match | They interact, and intuition about them is often wrong |

### Evaluation and the net

| Decision | Why |
|---|---|
| First evaluation is piece values plus piece-square tables, with a second king table for when the opponent has no queen. Nothing more | The net replaces it, so polishing it is wasted work. The king table is the exception, because the first net learns from these games and should see sensible endgames |
| First net is Bullet's simple layout: `(768 -> 128)x2 -> 1` | Bullet's own guide warns beginners against copying Stockfish's complex layouts |
| The net's running totals live in the search state, not in Position | Position stays independent of the net. Comparing the old and new copies shows which pieces changed |
| The net is embedded in the program and its size is checked when built | One file to distribute. A mismatched layout would otherwise give nonsense without an error |
| Training data comes from our own games | The engine is truly ours. Public Leela data is stronger, and is the fallback |
| Text data format first | Easy to read and check. Its score is from White's side, so Datagen must convert ours. Move to Viriformat binpacks if file size becomes a problem |
| Datagen drops positions in check, with a capture as best move, or with a mate score | Their scores say little about the quiet position |

## 7. Threading

**Rules from day one**

1. No mutable globals. Lookup tables are built before any thread starts and never change.
2. Threads share only Table, `stop`, the output lock and, from stage 6, position counters. Everything else belongs to one thread.
3. Table entries are two 64-bit relaxed atomics, `key ^ data` and `data`. A half-written entry fails the key check and is ignored.
4. A move read from Table is only used to sort the generated moves. If it is not among them, it is ignored, so it can never be played illegally.
5. Each output line is written whole, under one lock, and flushed, because UCI and Search can both cause output.

**How threads are used**

| Use | Stage | Design |
|---|---|---|
| Hearing `stop` while thinking | 2 | UCI on one thread, search on another |
| Many games at once | 3 and 5 | Separate single-threaded processes. This is the most valuable use of the cores during development |
| Several threads on one move (Lazy SMP) | 6 | See below |

**Lazy SMP:** every thread searches the same position with its own copy of the search state. They cooperate only through Table, so each benefits from what the others find. The first thread manages time, reports progress and gives the answer. When it finishes, it stops the others and waits for them.

It comes last because results then vary from run to run, which makes other bugs harder to find.

## 8. Testing

There are three kinds of proof, for three kinds of question.

| Question | Proof |
|---|---|
| Is it correct? | Unit tests written first, perft, sanitizers |
| Are the tests any good? | Mutation testing |
| Does it play better? | Matches |

### Main tests for each part

| Part | Tests |
|---|---|
| Attacks | Table lookups equal a slow square-by-square version, for every square and many random boards |
| Position | FEN survives a round trip; malformed FENs are rejected |
| Fingerprint | Incremental value equals one computed from scratch, after every move; different move orders to one position agree |
| Movegen | Perft, plus small cases for castling, en passant, promotion, pins and check |
| Evaluate | Swapping the colours gives the same score for the side to move |
| Basic search | Alpha-beta score equals plain minimax at the same depth, with Table and shortcuts off; finds known mates; sees draws |
| Search shortcuts | No crashes or illegal moves. Strength is judged by matches only |
| Time budget | Never exceeds the clock, including at very low times |
| Table | Store and load, replacement, mate score conversion, corrupted entries rejected |
| UCI | Command in, expected reply out; bad input is survived; `stop` works during a search |
| Datagen | Same seed gives the same games; scores and results are from White's side; dropped positions stay out |
| Net | Incremental totals equal a full recalculation; output matches a simple reference version |
| Threads | Table, `stop` and Lazy SMP are clean under ThreadSanitizer |

Unit tests, bench and mutation runs use one search thread. Only the thread tests use more.

### Perft reference counts

Perft counts every position reachable in N half-moves. Any mismatch is a rules bug.

| Position | Depth | Count |
|---|---|---|
| Start position | 5 | 4,865,609 |
| Start position (slow, run separately) | 6 | 119,060,324 |
| Kiwipete `r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1` | 4 | 4,085,603 |
| En passant and pins `8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1` | 5 | 674,624 |
| Promotions `r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1` | 4 | 422,333 |
| Mixed `rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8` | 4 | 2,103,487 |

Source: https://www.chessprogramming.org/Perft_Results

### Mutation testing

Mull changes the code in small ways, such as `<` to `<=`, and checks that a test fails.

- **Investigate every survivor** in Attacks, Position, Movegen, fingerprint, Table, time budget and net maths. Add a test, or note why the change is harmless.
- **Review survivors** in basic search, UCI and Datagen, but expect harmless ones. For example, `>` and `>=` at a cutoff often give the same score.
- **Leave out** evaluation numbers and search shortcuts. Changing them still gives legal chess, so a unit test should not fail.
- Run it on changed files when a feature is finished, with shallow perft depths.

### Bench

A fixed set of positions at a fixed depth, with a freshly cleared Table. It prints the total positions visited and the speed. A speed-only change must not alter the total.

### Matches

- Every change meant to add strength must win a match with a statistical stopping rule (SPRT). Simplifications must pass a "not worse" match.
- **Starting settings:** 8 seconds plus 0.08 per move, one thread per engine, at most 10 games at once so that the PC stays usable. SPRT with 5% error rates, testing 0 against 5 Elo for gains and -5 against 0 for simplifications.
- Self-play exaggerates gains. At the end of each stage, also play an outside engine at a fixed strength.
- Run with the laptop plugged in and otherwise idle.

## 9. Environment

| Thing | Choice |
|---|---|
| Where | WSL, Ubuntu 26.04, in the WSL filesystem. Not in OneDrive, which would sync build output and training data |
| Language, build | C++20, CMake, Ninja, Clang 21 |
| CPU target | `-march=x86-64-v3` (gives AVX2 and PEXT) |
| Unit tests | doctest |
| Mutation testing | Mull 0.40.0 for LLVM 21. Its LLVM version must match Clang's. It has no Windows packages, which is one reason for WSL |
| Race and memory checks | ThreadSanitizer, AddressSanitizer, UBSan |
| Matches | fastchess 1.8.3-alpha, in `~/.local/bin` |
| Windows `.exe` | MinGW-w64 cross-compiler (posix threads), linked statically |
| Net training (stage 5) | Bullet at a pinned commit, Rust 1.101 (rustup, `minimal` profile), and three CUDA 13.3 packages from NVIDIA's own source for Ubuntu 26.04: `cuda-cudart-dev-13-3`, `cuda-nvrtc-dev-13-3` and `libcublas-dev-13-3`. Bullet uses nothing else of the toolkit, not even `nvcc`. Ubuntu's own CUDA 12.4 is too old for the RTX 5060, and a toolkit newer than the Windows graphics driver (13.4 now) may not work with it |
| Machine | 20 cores without hyper-threading, 32 GB RAM, RTX 5060 laptop GPU with 8 GB |

Ubuntu packages: `clang-21 libclang-rt-21-dev ninja-build doctest-dev g++-mingw-w64-x86-64-posix`. Mull comes from its GitHub release (`mull` and `mull-21`). The commands carry a version suffix: `clang++-21`, `mull-runner-21`.

## 10. Build order

The implementation plan will break these stages into tasks. Each stage ends with something that works.

| # | Build | Done when |
|---|---|---|
| 1 | Attacks, Position, Movegen, perft | All perft counts match; sanitizers are clean; surviving mutants reviewed |
| 2 | Basic search, simple move ordering, simple evaluation, time budget, UCI, bench, Windows build | Plays full games in a normal chess app with no illegal moves or time losses |
| 3 | Opening book and match setup | An old-vs-new match runs with one command; a version against itself shows no difference |
| 4 | Table, better move ordering, then search shortcuts one at a time | Each one passes its match |
| 5 | Datagen, Bullet training, net evaluation, repeated for several rounds | The net beats the hand-written evaluation in a match |
| 6 | Lazy SMP, parameter tuning, optional Lichess bot | Several threads beat one thread; clean under ThreadSanitizer |

**Why this order:** correct rules come first because every later result depends on them. Matches come before strength features because without them there is no way to tell whether a feature helps. The net comes after a decent search because it learns from that search's games.

## 11. Risks

| Risk | Response |
|---|---|
| **The net fails to beat the simple evaluation.** This is the least certain part, because the first games come from a weak engine | Run several rounds. If it stalls, use public Leela data |
| **Search bugs hide well.** The engine can play decent chess with a serious bug | Compare with minimax, add shortcuts one at a time, watch bench totals |
| **Copying the board is too slow** | Measure with perft in stage 1 before considering an undo function |
| **Matches take too long** | Run many short games at once and let SPRT stop early |
| **Training tools change** | Pin the Bullet commit |

## 12. What the low-level design must settle

It covers **the whole project**, stages 1 to 6. It should let someone write an implementation plan without having to make design choices.

**For every part:** files, types, function signatures, data layouts, error handling, and the list of tests in the order they will be written.

| Area | To settle |
|---|---|
| Build | CMake targets and presets: release, AddressSanitizer with UBSan, ThreadSanitizer, Mull, Windows |
| Attacks, Position, Movegen | Square numbering, move encoding, how attack tables are built and stored, FEN validation rules |
| Search | The main loop, quiescence rules, draw checks, time budget formula, mate score values, maximum line length, how a stopped search unwinds |
| Table | Exact bit layout of an entry, replacement rule, ageing, sizing |
| Move ordering and shortcuts | Which ones, in what order to try them, and the starting formula for each |
| UCI | Parsing, thread start and stop sequence, output lock, option handling |
| Evaluate and the net | Piece values and tables, accumulator layout and updates, embedding the net, whole-number maths and overflow limits |
| Datagen and training | Game settings, when to end games early, file handling, commands for each step of Flow B, number of positions per round |
| Matches | Script interface, opening book choice, results log format |
| Lazy SMP | Thread lifecycle, how threads are made to differ, position counting |

**Mark tuned numbers as provisional.** Formulas and constants for search shortcuts, time budget and training are starting points that matches will change. Their structure should be designed now, but the values should be easy to change later.

## 13. Licensing

Stockfish is GPL and Reckless is AGPL. Learn from them, but do not copy code unless this project adopts a compatible licence. Our own licence is undecided, and only matters when the project is published.

## 14. Glossary

| Term | Meaning |
|---|---|
| Accumulator | The net's running totals, updated after each move |
| Bench | A fixed search whose total shows whether behaviour changed |
| Centipawn | One hundredth of a pawn, the unit for scores |
| Elo | A rating scale for playing strength |
| FEN | A one-line text description of a position |
| Fingerprint | A 64-bit number identifying a position (Zobrist hash) |
| Lazy SMP | Several threads searching the same position and sharing one Table |
| NNUE | A small neural net designed for fast updates on a CPU |
| Perft | Counting all positions reachable in N half-moves |
| PEXT | A CPU instruction that gathers chosen bits, used to look up sliding moves |
| Quiescence | Following captures until the position is calm before scoring it |
| SPRT | A statistical test that ends a match as soon as the result is clear |
| Table | The transposition table: memory of positions already searched |
| UCI | The standard text language between chess apps and engines |
