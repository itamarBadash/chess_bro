# chess_bro: high-level design

A Stockfish-style chess engine in C++: fast alpha-beta search on the CPU, with a small neural net (NNUE) trained on the engine's own games.

**Not goals:** a Leela-style engine, our own chessboard UI, a long hand-tuned evaluation, Chess960, pondering (thinking on the opponent's time), MultiPV, or endgame tablebases.

## Instructions for every session

1. **Git identity.** Every commit and pull request is the user's, under the name and email in this repo's Git config. Do not add `Co-Authored-By`, "Generated with" or any other AI attribution, and do not change the author or committer. This overrides any default attribution instruction.
2. **Where to work.** The repo is `~/chess_bro` in the WSL `Ubuntu` distro. From Windows it is `\\wsl.localhost\Ubuntu\home\itaba\chess_bro`. Run Git, builds and tests inside WSL.
3. **Documents.** All `.md` files go in `docs/`.
4. **Method.** Write the failing test first, then the code. See Testing.
5. **Scope.** Build one stage at a time, in order. Do not build ahead for later stages.
6. **Changing a decision.** If a decision here proves wrong, raise it with the user and update this file in the same commit as the change.
7. **Explanations.** The user knows C++ but not Rust, and prefers plain language.

### Next step: low-level design

Write `docs/LOW_LEVEL_DESIGN.md` for **stages 1 and 2**. Later stages get theirs when they start, because test results will shape them. It should settle:

- file layout, CMake presets (release, debug with AddressSanitizer and UBSan, ThreadSanitizer, Mull, Windows);
- exact types and function signatures for each part below;
- move encoding, square numbering and bitboard conventions;
- how attack tables are built and stored;
- the search loop, quiescence rules, time budget formula and mate score values;
- the list of tests for each part, in the order they will be written.

## Environment

| Thing | Choice |
|---|---|
| Where | WSL, Ubuntu 26.04, in the WSL filesystem |
| Language, build | C++20, CMake, Ninja, Clang 21 |
| CPU target | `-march=x86-64-v3` (gives AVX2 and PEXT) |
| Engine dependencies | None |
| Unit tests | doctest |
| Mutation testing | Mull 0.40.0 for LLVM 21. Its LLVM version must match Clang's |
| Race and memory checks | ThreadSanitizer, AddressSanitizer, UBSan |
| Engine matches | fastchess 1.8.3-alpha, in `~/.local/bin` |
| Windows `.exe` | MinGW-w64 cross-compiler (posix threads), linked statically |
| Net training (stage 5 only, not installed) | Bullet at a pinned commit, Rust, CUDA toolkit |

Ubuntu packages: `clang-21 libclang-rt-21-dev ninja-build doctest-dev g++-mingw-w64-x86-64-posix`. Mull comes from its GitHub release (`mull` and `mull-21`). The commands carry a version suffix: `clang++-21`, `mull-runner-21`.

Machine: 20 cores without hyper-threading, 32 GB RAM, RTX 5060 laptop GPU with 8 GB.

## Parts

Dependencies only point upward in this table.

| Part | Job | Depends on |
|---|---|---|
| Attacks | Lookup tables: which squares a piece attacks | - |
| Position | Board state, FEN, playing a move, "is this square attacked?", fingerprint (Zobrist hash) | Attacks |
| Movegen | Lists moves | Attacks, Position |
| Evaluate | `int evaluate(const Position&)` | Position |
| Table (stage 4) | Transposition table: remembers searched positions | - |
| Search | Picks the best move; includes the time budget | Position, Movegen, Evaluate, Table |
| UCI | Talks to chess apps | Position, Movegen, Search, Table |
| Datagen (stage 5) | Self-play, writes training positions | Position, Movegen, Search, Table |

Attacks is separate because both Position (king safety, en passant fingerprint) and Movegen need it.

UCI needs Movegen to turn text such as `e2e4` into a real move, and Table to resize or clear it.

## How the parts communicate

Everything is plain function calls inside one program, except for two boundaries: UCI text with the chess app, and files with the net trainer.

**One move, start to finish**

1. The chess app sends text: `position startpos moves e2e4 ...`, then `go wtime 60000 ...`.
2. The UCI thread parses it into a `Position`, the fingerprints of all earlier positions in the game, and `Limits` (clock times, depth, nodes or infinite).
3. UCI clears `stop`, hands all three to Search **by copy**, starts the search thread, and goes back to listening. `stop` is cleared before the thread starts, so an immediate `stop` command is never lost.
4. Search turns the clock into a time budget, then searches depth 1, 2, 3... For each position it:
   - checks for a draw (repetition, 50 moves, too little material);
   - asks Table whether the position is already known (from stage 4);
   - asks Movegen for the moves;
   - copies the Position, plays the move on the copy, and goes one level deeper;
   - at the end of the line, follows captures until things are quiet, then asks Evaluate for a score;
   - stores the result in Table (from stage 4).
5. After each depth, Search reports progress through a callback, which UCI prints as `info ...`.
6. Search ends when its limits run out or `stop` is set. Unfinished work is thrown away and never stored in Table. It reports the best move from the last completed depth (or any legal move if stopped before depth 1 finishes), and UCI prints `bestmove ...`. After `go infinite`, `bestmove` waits for `stop` even if the search finishes early.

**What crosses each boundary**

| From -> to | What | How |
|---|---|---|
| Chess app <-> UCI | UCI commands and replies | Text on stdin and stdout |
| UCI -> Search | Position, earlier fingerprints, `Limits` | Copied at the start |
| UCI -> Search, while running | `stop` | Atomic flag, checked every few thousand positions |
| Search -> UCI | Progress and best move | Callback, so Search never prints |
| Search -> Movegen, Evaluate | Position | Direct call, read-only |
| Search <-> Table | Fingerprint, score, depth, best move | Shared memory, atomic entries |
| Datagen -> Bullet | Scored positions | File |
| Bullet -> Evaluate | Net weights | `quantised.bin`, embedded in the engine when it is built |

**Ownership:** `main` owns Table and passes it to UCI and Search. UCI owns the search thread, and stops and joins it before starting another search, resizing or clearing Table, or quitting.

Datagen, bench and the tests call Search directly, in the same way as UCI. That is why Search must not print or read input itself.

**Output lock:** both threads print (`readyok` during a search, `info` from the search), so each line is written whole, under one lock, and flushed.

**UCI commands supported**

- Standard: `uci`, `isready`, `ucinewgame`, `position`, `go`, `stop`, `quit`, `setoption`.
- `go` limits: `wtime`, `btime`, `winc`, `binc`, `movestogo`, `movetime`, `depth`, `nodes`, `infinite`.
- Options: `Hash` from stage 4, `Threads` from stage 6.
- Our own: `perft N`, `bench`, `d` (print the board).

**Bad input:** a malformed FEN or illegal move is rejected with an `info string` message, and the previous position is kept. It must never crash the engine.

## Decisions

**Board and moves**
- **Board:** bitboards plus a 64-square piece array.
- **Playing a move:** copy the position and change the copy. There is no undo function.
- **Legal moves:** generate pseudo-legal moves, then reject those that leave the king attacked.
- **Sliding pieces:** PEXT lookup tables. Known limit: slow on some older AMD CPUs. Switch to magic bitboards if that ever matters.
- **Fingerprint keys:** generated from a fixed seed, so bench results are the same on every run. The en passant square is included only when an en passant capture is actually possible, otherwise some repetitions are missed.

**Search and scores**
- **Scores:** centipawns, always from the side to move's point of view.
- **Mate scores:** count moves from the root, so a faster mate scores higher. Table stores them counted from the stored position instead, and converts on the way in and out.
- **Draws:** Search keeps the list of earlier fingerprints, because a copied Position has no history. UCI supplies the ones from the game so far. Checkmate on the board takes priority over the 50-move rule.
- **Maximum depth:** a fixed limit on how deep one line can go, checked everywhere, so arrays cannot overflow.
- **Time:** always keep a small safety margin for communication delay. Losing on time is a bug.
- **First evaluation:** piece values plus piece-square tables, and no more. NNUE replaces it.

**Neural net (stage 5)**
- **Running totals** (accumulators) live in the search state, not in Position. The `evaluate` signature will gain the accumulator then. Comparing the old and new copies of the Position shows which pieces changed, so Position needs no knowledge of the net.
- **First net:** Bullet's `simple` example: `(768 -> 128)x2 -> 1`, loaded from `quantised.bin`. Check the file size when loading it, because a mismatched layout gives nonsense scores without an error.
- **Training data:** our own games. Start with Bullet's text format (`FEN | score | result`). Its score is from White's side, so Datagen must convert ours. Move to Viriformat binpacks if file size becomes a problem.
- **Position filter:** Datagen leaves out positions that are in check, where the best move is a capture, or with a mate score.
- **Varied games:** the engine is deterministic at a fixed node count, so from the same start it would replay the same game. Datagen starts each game with a few random moves from a recorded seed and searches a fixed number of nodes per move.
- **Training loop:** generate games, train, test the new net in a match, then repeat with the stronger engine. Expect several rounds.

## Threading rules (from day one)

1. No mutable globals. Lookup tables are built once before any thread starts and never change. Each search owns its state.
2. Only Table, `stop` and the output lock are shared between threads.
3. Table entries are two 64-bit relaxed atomics, `key ^ data` and `data`, so a half-written entry fails the key check and is ignored.
4. A move read from Table is only used to sort the generated moves. If it is not among them, it is ignored, so it can never be played illegally.
5. Unit tests, bench and mutation runs use one search thread. The exceptions are the ThreadSanitizer tests, which use several threads on purpose: on Table, on `stop`, and later on Lazy SMP.

Matches and data generation get their parallelism from many single-threaded games at once. Several threads on one move (Lazy SMP) wait until stage 6.

## Testing

Write the failing test first, then the code.

| Part | Main tests |
|---|---|
| Attacks | Table lookups equal a slow square-by-square version, for every square and many random boards |
| Position | FEN survives a round trip; malformed FENs are rejected |
| Fingerprint | Incremental value equals one computed from scratch, after every move; same position by different move orders gives the same value |
| Movegen | Perft, plus small cases for castling, en passant, promotion, pins and check |
| Evaluate | Swapping the colours gives the same score for the side to move |
| Basic search | Alpha-beta score equals plain minimax at the same depth; finds known mates; sees draws |
| Time budget | Never exceeds the clock, including at very low times |
| Table | Store and load, replacement, mate score conversion, corrupted entries rejected, clean under ThreadSanitizer |
| UCI | Command in, expected reply out; bad input is survived; `stop` works during a search |
| NNUE | Incremental totals equal a full recalculation; output matches a simple reference version |
| Search shortcuts | No crashes or illegal moves; strength is judged by matches only |

**Perft reference counts**

| Position | Depth | Count |
|---|---|---|
| Start position | 5 | 4,865,609 |
| Start position (slow, run separately) | 6 | 119,060,324 |
| Kiwipete `r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1` | 4 | 4,085,603 |
| En passant and pins `8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1` | 5 | 674,624 |
| Promotions `r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1` | 4 | 422,333 |
| Mixed `rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8` | 4 | 2,103,487 |

Source: https://www.chessprogramming.org/Perft_Results

**Minimax comparison:** run it with Table and all shortcuts off, since those can legitimately change the score.

**Mutation testing**
- **Investigate every surviving mutant** in Attacks, Position, Movegen, fingerprint, Table, time budget and NNUE maths: add a test, or note why the mutant changes nothing.
- **Basic search and UCI:** review survivors, but expect harmless ones. For example, `>` and `>=` at a cutoff often give the same score.
- **Left out:** evaluation numbers and search shortcuts. Changing them still gives legal chess, so a unit test should not fail.
- Run on changed files when a feature is finished, with shallow perft depths.

**Bench** (from stage 2): a fixed set of positions at a fixed depth, with a fixed and freshly cleared Table, printing the total positions visited and the speed. A speed-only change must not alter the total.

**Matches** (from stage 3)
- Every change meant to add strength must pass an old-vs-new match with a statistical stopping rule (SPRT). Simplifications must pass a "not worse" match.
- Starting settings: 8 seconds plus 0.08 per move, one thread each, at most 18 games at once so two cores stay free. SPRT with 5% error rates, testing 0 against 5 Elo for gains and -5 against 0 for simplifications.
- Use an opening book, playing each opening once with each colour, or the same games repeat.
- Both versions are built from Git commits with the same settings. Record each result, pass or fail, in `docs/EXPERIMENTS.md`.
- Self-play exaggerates gains. At the end of each stage, also play an outside engine at a fixed strength to see real progress.
- Run with the laptop plugged in and otherwise idle.

## Stages

| # | Build | Done when |
|---|---|---|
| 1 | Attacks, Position, Movegen, perft | All perft counts match; sanitizers are clean; surviving mutants reviewed |
| 2 | Basic search (deepening step by step, following captures to the end), simple move ordering, simple evaluation, time budget, UCI, bench, Windows build | Plays full games in a normal chess app with no illegal moves or time losses |
| 3 | Opening book and match setup | An old-vs-new match runs with one command; a version against itself shows no difference |
| 4 | Table, better move ordering, then shortcuts (null move, late move reductions, others) **one at a time** | Each one passes its match |
| 5 | Datagen, Bullet training, NNUE evaluation, repeated for several rounds | The net beats the hand-written evaluation in a match |
| 6 | Lazy SMP, parameter tuning, optional Lichess bot | Several threads beat one thread; clean under ThreadSanitizer |

## Main risks

1. **Stage 5 is the least certain.** The first training games come from a weak engine, so several rounds may be needed. If it stalls, public Leela data is the fallback, at the cost of the engine being fully our own.
2. **Search bugs hide well.** The engine can play decent chess with a serious bug. That is why shortcuts go in one at a time and bench totals are watched.
3. **Copying the board costs some speed.** Measure it with perft in stage 1 before considering an undo function.

## Licensing

Stockfish is GPL and Reckless is AGPL. Learn from them, but do not copy code unless this project adopts a compatible licence.
