# chess_bro: low-level design

This settles every item in section 12 of [DESIGN.md](DESIGN.md), for all six stages. DESIGN.md says what we build and why. This file says exactly how, so that the implementation plan only has to order the work.

**How to read it**

- **(P)** marks a *provisional* number: a sensible start that matches or measurement will change. Everything else is fixed.
- **[S2]**, **[S4]** and so on give the stage in which something arrives.
- Code blocks show interfaces and data layouts, not finished code.
- Each part ends with its tests, in the order to write them.

**Contents**

1. Conventions and files
2. Build
3. Basic types
4. Attacks [S1]
5. Position [S1]
6. Movegen and perft [S1]
7. Evaluate, first version [S2]
8. Time budget [S2]
9. Search core [S2]
10. UCI, output and bench [S2]
11. Matches [S3]
12. Table [S4]
13. Move ordering and shortcuts [S4]
14. The net [S5]
15. Datagen and training [S5]
16. Lazy SMP [S6]
17. Tuning and Lichess [S6]
18. Mutation testing
19. Left out on purpose

## 1. Conventions and files

- Everything is in namespace `cb`. Types are `PascalCase`; functions and variables are `camelCase`.
- **Errors:** outside input (UCI text, FEN, command arguments, files) is checked and reported. Internal mistakes, such as a full move list, are caught by `assert`, which is on in every build except release and Windows. The engine does not throw exceptions of its own.
- **No mutable globals.** Lookup tables are `const`. The tuning build (section 17) is the only exception.
- **No over-aligned local variables.** GCC on Windows does not reliably align the stack for AVX2. Data that needs 64-byte alignment lives in heap objects or in the program's read-only data.
- **Folders.** The engine's `.h` files are in `include/` and its `.cpp` files in `src/`, both without subfolders.

| File | Holds | Stage |
|---|---|---|
| `types.h` | Squares, pieces, moves, scores, bit helpers | 1 |
| `attacks.h/.cpp` | Attack tables | 1 |
| `position.h/.cpp` | Board, FEN, playing a move, fingerprint, draw by material | 1 |
| `movegen.h/.cpp` | Move lists, perft | 1 |
| `timebudget.h/.cpp` | Clock to time budget | 2 |
| `search.h/.cpp` | `Searcher`, and `ParallelSearch` from stage 6 | 2 |
| `moveorder.h/.cpp` | Move scoring; histories, killers and exchange evaluation from stage 4 | 2 |
| `uci.h/.cpp` | Commands, `Output` | 2 |
| `bench.h/.cpp` | Bench positions and run | 2 |
| `main.cpp` | Entry point only | 1 |
| `table.h/.cpp` | Transposition table | 4 |
| `shortcuts.h` | Formulas and numbers for all search shortcuts | 4 |
| `nnue.h/.cpp`, `net_data.cpp` | Net maths; the embedded net | 5 |
| `datagen.h/.cpp` | Self-play data | 5 |

`tests/` has one `test_<part>.cpp` per part, plus `test_main.cpp`, `test_perft.cpp` and the shared helper `random_games.h`.

In stage 1, `main.cpp` supports only `perft N [fen]`, which is enough to measure speed. Stage 2 replaces it with UCI.

## 2. Build

### CMake targets

| Target | Contents |
|---|---|
| `core` | Static library: all of `src/` except `main.cpp`, with the headers in `include/` |
| `chess_bro` | `main.cpp` + `core` |
| `tests` | `tests/*.cpp` + `core` + doctest. Not built for Windows |

Common settings: C++20, extensions off, `-march=x86-64-v3`, `-Wall -Wextra -Wshadow -Werror`. `tests` also gets `-Wno-cpp`, because doctest includes a header that warns under C++20.

### Presets (`CMakePresets.json`, each building into `build/<name>`)

| Preset | Compiler | Settings |
|---|---|---|
| `release` | `clang++-21` | `-O3`, link-time optimisation, asserts off |
| `asan` | `clang++-21` | `-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all` |
| `tsan` | `clang++-21` | `-O1 -g -fsanitize=thread` |
| `mull` | `clang++-21` | `-O0 -g -grecord-command-line -fpass-plugin=/usr/lib/mull-ir-frontend-21` |
| `windows` | `x86_64-w64-mingw32-g++-posix` | `CMAKE_SYSTEM_NAME=Windows`, `-O3`, link-time optimisation, asserts off, linked with `-static`, compiled with `-Wa,-muse-unaligned-vector-move` |
| `tune` [S6] | `clang++-21` | As `release`, plus `CHESS_BRO_TUNE` |

`-Wa,-muse-unaligned-vector-move` prevents crashes from the Windows stack alignment problem in section 1.

### Test suites

There is one test program. Each part is a doctest suite with the part's name. Three suites are special:

- `perft`: the full perft counts. Part of `unit`, but separate from `movegen` so that mutation runs, which take one part's suite, do not count 12 million positions for every mutant.
- `slow`: start position perft 6 and other long checks. Excluded by default.
- `threads`: tests that start threads. The only suite run under `tsan`.

CTest registers two entries: `unit` (everything except `slow`) and `slow`.

**Checked already:** embedding a file under both compilers, the size check, all three sanitizers, a static Windows program running from WSL, and Mull limited to one suite all work on this machine.

### Check script and CI

`tools/check.sh [--slow] [--windows] [--bench N]` runs the checks that every commit must pass, on the folder as it is:

| Check | When |
|---|---|
| Build `asan`, `release` and `tsan` | Always |
| `unit` in `asan` and `release`, suite `threads` in `tsan` | Always |
| `bench` in `release`, and print its total | Always. With `--bench N`, any total other than N fails |
| Suite `slow` in `release` | `--slow` |
| Build `windows` | `--windows` |

- It prints the commit, whether there are uncommitted or untracked files, one line per check, and `PASS` or `FAIL` last. After a failure the other checks still run. Full output is in `build/check/`.
- `PASS` needs every check on the list to have run and passed. A test run in which no test ran counts as failed.
- With uncommitted changes, the last line says so. If the commit or any file changes during the run, the result is `FAIL`.
- It takes the shared lock itself, without waiting, so it is not called through `flock`. It also keeps itself to 10 cores.
- It first checks that the CPU can run `x86-64-v3` programs.
- It exits 0 for `PASS`, 1 for `FAIL`, and 2 if it could not start.
- It runs no mutation runs, matches or speed measurements.

`.github/workflows/ci.yml` calls `tools/check.sh --slow --windows` on every push and pull request, on GitHub's `ubuntu-26.04` machine. The list of checks is only in the script. The workflow has no secrets and can only read the repository. Its job is called `build-and-test`. GitHub accepts a commit on `main` only after that check has passed on it, so do not rename the job without changing the rule there. The plan has the push steps (section 2).

## 3. Basic types

```cpp
using Bitboard = std::uint64_t;
using Square   = int;                       // a1=0, b1=1 ... h1=7, a2=8 ... h8=63
constexpr Square NoSquare = 64;

enum Color     : std::uint8_t { White, Black };
enum PieceType : std::uint8_t { Pawn, Knight, Bishop, Rook, Queen, King, NoPieceType };
enum Piece     : std::uint8_t { /* color * 6 + type, so 0..11 */ NoPiece = 12 };
```

- Bit `n` of a bitboard is square `n`. File is `sq & 7`, rank is `sq >> 3`, and `sq ^ 56` flips the board top to bottom.
- This numbering matches Bullet's, so the net needs no translation.

### Moves: 16 bits

| Bits | Meaning |
|---|---|
| 0-5 | From square |
| 6-11 | To square |
| 12-13 | Promotion piece: 0 knight, 1 bishop, 2 rook, 3 queen |
| 14-15 | Kind: 0 normal, 1 promotion, 2 en passant, 3 castling |

`struct Move { std::uint16_t raw; }`. Castling is stored as the king's move, `e1g1`, the same as in UCI. The value 0 means "no move".

### Scores: plain `int`, always from the side to move's point of view

| Name | Value | Meaning |
|---|---|---|
| `Infinite` | 32000 | Outside every real score |
| `Mate` | 31000 | Checkmate at the root. Mate in `n` half-moves is `Mate - n` |
| `MaxPly` | 128 | Longest line, in half-moves |
| `MateBound` | `Mate - MaxPly` | At or beyond this, a score is a mate |
| `NoScore` | 32001 | "Not computed" |

Evaluation is always limited to between `-(MateBound - 1)` and `MateBound - 1`, so it can never look like a mate. Every score fits in 16 bits.

**Tests:** move packing round trip for every field; score constants do not overlap.

## 4. Attacks

**What it does:** answers "which squares does this piece attack from here?" by lookup. Sliding pieces depend on what is in the way, so their table is indexed by the blocking pieces.

```cpp
namespace attacks {
  Bitboard pawn(Color c, Square s);
  Bitboard knight(Square s);
  Bitboard king(Square s);
  Bitboard bishop(Square s, Bitboard occupied);
  Bitboard rook(Square s, Bitboard occupied);
  Bitboard queen(Square s, Bitboard occupied);     // bishop | rook
}
```

**Storage:** one `const Tables` object in `attacks.cpp`:

```cpp
struct Slider { Bitboard mask; std::uint32_t offset; };
struct Tables {
  Bitboard pawn[2][64], knight[64], king[64];
  Slider   bishop[64], rook[64];
  Bitboard sliderAttacks[107648];                  // 5,248 bishop + 102,400 rook
};
```

- `mask` is the squares that can block the piece, leaving out board edges, which never change the answer.
- Lookup: `sliderAttacks[offset + pext(occupied, mask)]`. The functions are inline in the header.
- One function builds everything as the program starts, before `main` and so before any thread. It walks each direction one square at a time for every arrangement of blockers.
- No other static object may use Attacks while it is being built. The fingerprint keys do not, because the compiler computes them.

**Tests**

1. Knight, king and pawn attacks in a corner, on an edge and in the centre.
2. Knight, king and pawn on all squares against a slow file-and-rank version written in the test.
3. Rook and bishop on an empty board, then with blockers next to them and at the edge.
4. Rook, bishop and queen on every square with 1,000 random boards each (fixed seed) against the slow version.

## 5. Position

```cpp
class Position {
 public:
  static std::optional<Position> fromFen(std::string_view fen, std::string& error);
  static Position start();
  std::string toFen() const;

  bool play(Move m);        // changes *this; false if the mover's king is left attacked
  void playNull();          // passes the turn

  Bitboard pieces(Color c, PieceType t) const;     // and pieces(c), occupied()
  Piece    pieceOn(Square s) const;
  Color    sideToMove() const;
  int      castling() const;   Square epSquare() const;   int halfmove() const;
  std::uint64_t key() const;   Square king(Color c) const;

  Bitboard attackersTo(Square s, Bitboard occupied) const;             // both colours
  bool isAttacked(Square s, Color by) const;
  bool inCheck() const;
  bool insufficientMaterial() const;
 private:
  Bitboard      byType[6], byColor[2];
  Piece         board[64];
  std::uint64_t fingerprint;
  std::uint16_t halfmoves, fullmoves;
  std::uint8_t  castlingRights, ep;                // rights: 1 K, 2 Q, 4 k, 8 q
  Color         stm;
};
```

It is 144 bytes and plainly copyable. After `play` returns false, the copy must be thrown away.

### Playing a move

1. Remove the piece, and any captured piece (for en passant, the pawn beside the target square).
2. Place the piece, or the promoted piece. For castling, also move the rook.
3. Update rights with `rights &= keep[from] & keep[to]`. `keep` is a 64-entry table that clears rights when a king or rook leaves its home square, or a rook is captured there.
4. Set the en passant square (below), the counters and the side to move.
5. Return whether the mover's king is safe.

The fingerprint changes along with each step.

**En passant** is stored only if an enemy pawn can *legally* capture. After a double push, for each enemy pawn beside the pushed pawn, remove both pawns, put the capturer on the target, and check that its king is not attacked. Otherwise the square is `NoSquare`. Two positions with the same legal moves therefore always share a fingerprint.

**`playNull`** clears en passant, switches sides and sets `halfmoves` to 0. The zero stops the repetition check from looking back past a pass, which no real game could contain.

### Fingerprint

XOR of 64-bit keys: `piece[12][64]`, `castling[16]`, `epFile[8]` and `blackToMove`. The compiler generates them with SplitMix64 from the fixed seed `0x63686573735F6272`.

### Too little material

A draw if there are no pawns, rooks or queens, and either at most one knight or bishop on the board, or exactly one bishop each, both on the same colour of square.

### FEN rules

A FEN is rejected, with a message naming the rule, unless all of these hold:

1. It has 4 to 6 fields. A missing halfmove counter means 0; a missing move number means 1.
2. The board has 8 ranks that each describe exactly 8 squares, using only `PNBRQKpnbrqk1-8`.
3. Each side has exactly one king. No pawn is on rank 1 or 8.
4. For each side, pawns plus pieces beyond the starting set (more than 1 queen, or 2 of any of rook, bishop, knight) total at most 8. This also keeps the move list in bounds.
5. The side to move is `w` or `b`, and the other side is not in check.
6. Castling is `-` or distinct letters from `KQkq`, each with its king and rook at home.
7. En passant is `-` or an empty square on rank 6 (White to move) or rank 3 (Black to move), with the enemy pawn in front of it and the square behind it empty. If no legal capture exists, it is accepted and stored as none.
8. Halfmove is a whole number from 0 to 1000; move number is from 1 to 10000.

`toFen` always writes six fields.

**Tests**

1. Start position: every piece, right and counter.
2. FEN round trip for the bench positions (section 10).
3. One rejected FEN for each rule above, plus an empty string and random text.
4. `isAttacked` and `inCheck` for each piece type, both colours, blocked and open.
5. `play`: quiet move, capture, double push, en passant, each castling, each promotion with and without capture.
6. Rights lost by a king move, rook move and rook capture, for each corner.
7. `play` returns false for a pinned piece moving away, and for a king stepping into attack.
8. En passant square: kept if capturable; dropped if no pawn is adjacent, if the capturer is pinned, or if both pawns leaving a rank exposes the king.
9. Fingerprint equals one computed from scratch after every move of random games (fixed seed).
10. Two move orders reaching the same position agree; the same board with different rights, side or en passant differs.
11. `playNull` twice restores the fingerprint if there was no en passant square.
12. Too little material: K-K, KB-K, KN-K, and KB-KB on same and opposite colours; KNN-K and KP-K are not draws.

## 6. Movegen and perft

```cpp
struct MoveList { Move moves[256]; int size = 0; void add(Move m); };   // add() asserts

enum class Gen { All, Noisy, Quiet };
void generate(const Position& pos, Gen kind, MoveList& out);   // roughly legal
void generateLegal(const Position& pos, MoveList& out);        // generate + play on a copy
bool isNoisy(const Position& pos, Move m);
std::uint64_t perft(const Position& pos, int depth);
```

- **Noisy:** every capture, en passant, and queen promotion without capture.
- **Quiet:** everything else, including castling and non-capturing promotions to rook, bishop or knight.
- Noisy and Quiet never overlap, and together they make All.
- **Order is fixed**, because it affects bench. All produces every noisy move, then every quiet one. Inside each group: pawns, knights, bishops, rooks, queens, king, castling. For each piece type, by from square and then to square, lowest first. Promotions go queen, rook, bishop, knight.
- **Castling** is generated only if the right exists, the squares between king and rook are empty, the king is not in check, and the square it crosses is not attacked. `play` checks the destination.
- Search and Datagen use the same `play` check, so there is only one definition of "legal".

`perft` returns 1 at depth 0; otherwise it plays each move and adds up the legal ones.

**Tests**

1. Each piece type alone on a board: exact move lists.
2. Pawns: single and double push, blocked, captures at board edges, promotion, en passant.
3. Castling: allowed; blocked; out of, through and into check; no right. A rook passing over an attacked b1 or b8 is allowed.
4. Check, double check and pins: exact legal moves.
5. Noisy and Quiet are disjoint and together equal All, over random games.
6. Swapping the colours gives the same number of moves.
7. Perft from DESIGN.md section 8 at depth 3, for use with Mull.
8. In `perft`: the full DESIGN.md perft counts. Start position depth 6 is in `slow`.

**Speed check at the end of stage 1:** time perft 6 from the start in `release`. At or above 10 million positions per second per core **(P)**, copying the board is fast enough. Below that, raise it with the user before considering an undo function.

## 7. Evaluate, first version

The net replaced this in task 5.7. The code is in commit `72d7e63` and earlier ones.

```cpp
int evaluate(const Position& pos);
```

The sum over our pieces of `value + square bonus`, minus the same for the opponent, limited as in section 3. It is recalculated each time, because the net replaces it.

Bonuses come from small formulas of our own rather than copied tables. For a piece on file `f` and rank `r`, both 0-7, with `r` counted from its own side:

`centre = 4 - (|2f - 7| + |2r - 7|) / 2`, which runs from -3 in the corners to 3 in the middle.

| Piece | Value (P) | Square bonus (P) |
|---|---|---|
| Pawn | 100 | `5 * (r - 1)`; +15 on d or e when `r` is 3 or 4; -15 on d or e when `r` is 1; +30 when `r` is 6 |
| Knight | 320 | `10 * centre`; -10 when `r` is 0 |
| Bishop | 330 | `5 * centre`; -10 when `r` is 0 |
| Rook | 500 | +20 when `r` is 6; +5 on d or e when `r` is 0 |
| Queen | 900 | `3 * centre` |
| King, opponent has a queen | 0 | When `r` is 0: +30 on b, c or g, 0 elsewhere. Otherwise `-20 * min(r, 3)` |
| King, opponent has no queen | 0 | `10 * centre` |

The king stays safe at home while the opponent has a queen, and heads for the centre once that queen is gone. Each king is judged separately, by whether *its opponent* has a queen. This is the only endgame rule. It is here because the first net learns from games played with this evaluation, so bad endgame habits would end up in its training data. It affects only the score, never which moves are allowed.

**Tests**

1. The start position scores 0.
2. Swapping the colours gives the same score for the side to move, over random games.
3. An extra piece of each type raises its owner's score.
4. The extreme legal material difference stays below `MateBound`.
5. The king scores higher on g1 than on e4 when the opponent has a queen, and lower when it has none. Our own queen makes no difference.

## 8. Time budget

```cpp
struct Budget { std::int64_t softMs, hardMs; };
Budget timeBudget(std::int64_t timeMs, std::int64_t incMs, int movesToGo);
Budget moveTimeBudget(std::int64_t moveTimeMs);
```

These are pure functions, so they are tested without a clock.

- After the **soft** limit, do not start another depth.
- At the **hard** limit, stop in the middle.

```
usable  = max(1, timeMs - 30)                                   30 ms margin (P)
share   = usable / (movesToGo > 0 ? min(movesToGo, 40) : 25)    (P)
base    = share + incMs * 3/4                                   (P)
ceiling = usable * (movesToGo == 1 ? 90% : 50%)                 (P)
hard    = max(1, min(base * 5/2, ceiling))                      (P)
soft    = max(1, min(base * 3/5, hard))                         (P)
```

For `movetime`, both limits are `max(1, moveTimeMs - 30)`. All arithmetic is in whole milliseconds. Negative clock times, which some apps send, count as 0.

**Tests**

1. A normal case, worked out by hand.
2. For every combination of times from -100 ms to 1 hour, increments from 0 to 60 s and `movesToGo` from 0 to 50: `1 <= soft <= hard <= max(1, time - 30)`.
3. More time never gives a smaller budget.
4. `movestogo 1` uses most of the clock, and still keeps the margin.
5. `movetime` including 0, 1 and 30.

## 9. Search core

### Interface

```cpp
struct Limits {
  std::optional<std::int64_t> timeMs[2];
  std::int64_t  incMs[2] = {0, 0};
  int           movesToGo = 0;
  std::optional<std::int64_t> moveTimeMs;
  int           depth = 0;                         // 0 = no limit
  std::uint64_t nodes = 0;                         // 0 = no limit
  bool          infinite = false;
  std::chrono::steady_clock::time_point start;     // when the command arrived
};
struct SearchInfo {
  int depth, selDepth, score;
  std::uint64_t nodes;  std::int64_t timeMs;  int hashFull;
  std::vector<Move> line;
};
struct SearchResult { Move best; int score; int depth; std::uint64_t nodes; };
using InfoCallback = std::function<void(const SearchInfo&)>;

struct Features { bool table = true, zeroWindow = true, shortcuts = true; };   // tests turn these off

class Searcher {
 public:
  explicit Searcher(Table& table, Features features = {});       // no Table until [S4]
  SearchResult run(const Position& root, std::vector<std::uint64_t> earlierKeys,
                   const Limits& limits, const std::atomic<bool>& stop,
                   const InfoCallback& onInfo);
  void newGame();                                                // clears move-ordering memory
};
```

A `Searcher` always lives on the heap, because its tables are large. It holds one `Frame` per half-move:

```cpp
struct Frame {
  Move line[MaxPly + 1];  int lineLength;  // best line from here
  Move current, excluded;  Move killers[2];  int staticEval;    // [S4]
};
```

From stage 5 it also holds one `Accumulator` per half-move.

### Main loop

```
if there are no legal moves: return "no move", with the mate or draw score
best = first legal move
for depth = 1, 2, ... up to the depth limit or MaxPly - 1:
    score = search(root, depth, -Infinite, Infinite, ply 0)
    if stopped: break                 // discard this depth
    remember best move, score and line; call onInfo
    if past the soft limit: break
return the last completed result
```

A limit applies if it was given. The clock is used only if the side to move has `timeMs`. With several limits, the first one reached wins.

### Search function

`search(pos, depth, alpha, beta, ply)` returns a score. `alpha` is what we are already sure of; `beta` is what the opponent will allow. A score at or above `beta` ends the node. It is fail-soft: it returns the best score found, even outside the window.

Steps for stage 2:

1. If `depth <= 0`, go to quiescence.
2. **Enter the node:** add 1 to the position count and check for stopping.
3. If `ply > 0` and the position is a draw, return 0.
4. If `ply >= MaxPly`, return the evaluation.
5. Generate all moves and put them in order.
6. For each move: copy the position, `play`, skip if illegal. Otherwise search the copy with `-search(copy, depth - 1, -beta, -alpha, ply + 1)`. If stopped, return at once. Update best score, line and `alpha`. If `alpha >= beta`, stop looking.
7. If no move was legal, return `-Mate + ply` in check, or 0 for stalemate.

### Draws

- **Keys:** a vector holds the keys of the game's earlier positions, then one per half-move of the current line. It is indexed by `ply`, so nothing needs to be undone.
- **Repetition:** look back 4, 6, 8... half-moves, up to `halfmove()`. A match at or after the root is a draw at once. Matches before the root need two, making a true threefold.
- **50 moves:** when `halfmove() >= 100`, it is a draw, unless the side to move is in check with no legal move, which is mate.
- **Material:** `insufficientMaterial()`.

### Quiescence

`quiesce(pos, alpha, beta, ply)`:

1. Enter the node, and apply the draw and maximum-length checks, as above.
2. **In check:** search all moves. If none is legal, return `-Mate + ply`.
3. **Not in check:** the evaluation is a score we can already have ("stand pat"). If it reaches `beta`, return it. Otherwise raise `alpha` to it and search only noisy moves.

It does not detect stalemate, which would cost too much for how rarely it matters. It always ends. Without checks, only noisy moves are searched, and there are finitely many. A run of checks answered by checks ends through the draw rules or `MaxPly`.

### Stopping

- The `Searcher` has its own `stopped` flag. When a node is entered, it is set if the position limit is reached (checked every time, so the limit is exact). Every 2,048 positions **(P)**, it is also set if `stop` is on or the hard time limit has passed.
- Once set, every function returns 0 immediately, and every caller checks the flag before using a returned score or storing anything. No exceptions are used.

### Simple move ordering [S2]

1. At the root, the best move from the previous depth.
2. Noisy moves by `16 * (value of captured piece + promotion gain) - type of moving piece`, highest first. The promotion gain is the new piece's value minus the pawn's. Values are 100, 300, 300, 500, 900 **(P)**.
3. Quiet moves in generated order.

Moves are picked by repeatedly selecting the highest remaining score. Ties go to the earlier generated move, so results repeat exactly.

**Tests**

1. Mate in 1: `6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1` gives `d1d8` and `Mate - 1`.
2. Mate in 2: `7k/8/8/8/8/8/R7/1R4K1 w - - 0 1` gives `Mate - 3`.
3. Being mated gives a negative score with the right distance.
4. At the root, mate `7k/6Q1/6K1/8/8/8/8/8 b - - 0 1` and stalemate `7k/5Q2/8/6K1/8/8/8/8 b - - 0 1` return no move and the right score.
5. Takes an undefended queen; does not take a defended pawn with a queen.
6. Repetition: a losing side finds a perpetual check. One earlier occurrence before the root is not a draw, and two are.
7. 50 moves: a draw at 100, except when it is checkmate.
8. **Equals plain minimax:** a separate minimax in the test, with the same draw rules and quiescence but no cutoffs, gives the same score at depths 1-3. Use 20 positions with at most 12 pieces and all `Features` off.
9. A position limit of N visits exactly N, and the result comes from the last completed depth. A limit of 1 still returns a legal move.
10. `stop` set before starting still returns a legal move.
11. Two runs give the same position count, score and move.
12. A very deep limit in a tiny endgame never goes past `MaxPly` (under `asan`).
13. The best line consists of legal moves.

## 10. UCI, output and bench

```cpp
class Output {                       // the output lock
 public:
  explicit Output(std::ostream& os);
  void line(std::string_view text);  // lock, write the whole line, flush
};

class Uci {
 public:
  Uci(Table& table, Output& out);    // no Table until [S4]
  ~Uci();                            // stops and joins
  void run(std::istream& in);        // until quit or end of input
  int  runOnce(std::string_view command);   // for command-line use; returns the exit code
};
```

`main` creates `Table`, `Output` and `Uci`. Without arguments it calls `run(std::cin)`. With arguments it joins them into one command, calls `runOnce`, waits for it to finish and exits, so `chess_bro bench` works from a script.

### State

- `Position` and the fingerprints of earlier positions in the game (not the current one).
- One heap `Searcher`, one `std::thread` and `std::atomic<bool> stop`.

### Commands

Lines are split on spaces, and a trailing `\r` is removed. Unknown commands are ignored with an `info string`.

| Command | Action |
|---|---|
| `uci` | `id name chess_bro <version>`, `id author itaba`, options, `uciok`. The version is the short Git commit, set by CMake |
| `isready` | `readyok` at once, even during a search |
| `ucinewgame` | Stop and join; `newGame()`; clear Table |
| `position [startpos \| fen F] [moves ...]` | Build a new state on the side. Each move is matched to the text of a legal move. Replace the old state only if everything is valid |
| `go ...` | See below |
| `stop` | Set `stop` and wake the search thread |
| `setoption name N value V` | Stop and join; check the range; apply. Names ignore case |
| `quit`, end of input | Stop, join, return |
| `perft N [fen]` | Each root move with its count, then total, time and speed. `N` is from 1 to 12. Without a FEN, it uses the current position |
| `bench [depth]` | See below. `depth` is from 1 to 127 |
| `d` | Board, FEN, fingerprint in hex, evaluation |
| `datagen ...` [S5] | See section 15 |

**`go` parsing:** unknown words are skipped. A bad number prints an `info string`, and that limit is ignored. With no limits at all, it means `infinite`. `depth` is limited to `MaxPly - 1`.

Every time (`wtime`, `btime`, `winc`, `binc`, `movetime`) is held between -1,000,000,000 and 1,000,000,000 ms, so that no later sum can overflow. A larger one counts as 1,000,000,000 and a smaller one as -1,000,000,000, even if it is too long for 64 bits. It is not a bad number, because ignoring it could leave the engine without a limit.

`depth` and `nodes` below 1 and `movestogo` below 0 are bad numbers. `movestogo 0` means "not known". Values larger than the engine can hold count as the largest it can.

### Starting and stopping

1. `go`: record the start time, so that any wait counts against our clock. Stop and join any earlier search, set `stop = false`, then start a thread with **copies** of position, keys and limits.
2. The thread runs the search, printing `info` lines through the callback.
3. If `infinite`, it then waits on `stop` with `std::atomic::wait`.
4. It prints `bestmove <move>`, or `bestmove 0000` if there is no legal move.
5. "Stop and join" always means: set `stop`, `notify_all`, `join`. Only the UCI thread does this.

`isready`, `stop`, `d` and `position` never wait for a search. `bench`, `perft` and `datagen` first stop and join any search. `bench`, `perft` and `datagen` run on the UCI thread, so `stop` does not interrupt them.

**Info line:** `info depth D seldepth S score cp X nodes N nps V hashfull H time T pv ...`. A mate score prints as `score mate M` in full moves: `(Mate - score + 1) / 2` when winning, `-(Mate + score) / 2` when losing. `hashfull` appears from stage 4.

### Options

| Name | Type | Default | Range | Stage |
|---|---|---|---|---|
| `Hash` | spin, MB | 16 | 1 to 32768 | 4 |
| `Threads` | spin | 1 | 1 to 64 | 6 |

### Bench

It clears Table and calls `newGame()` once at the start, then searches each position to a fixed depth on one thread. It ends with `Bench: <total positions>` and `Speed: <positions per second>`.

The depth was 5 in stage 2, 7 from row 3 of stage 4 on, and 10 from row 11 on **(P)**. Raise it when a run takes under 2 seconds, in a commit that changes nothing else.

Positions:

```
rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1
r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1
8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1
r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1
rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8
r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10
r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3
rnbqkb1r/pp2pppp/3p1n2/8/3NP3/2N5/PPP2PPP/R1BQKB1R b KQkq - 2 5
4rrk1/pp3ppp/2p5/3q4/3P4/2P2Q2/PP3PPP/4RRK1 w - - 0 20
2rq1rk1/pb1nbppp/1p2pn2/2pp4/2PP4/1PN1PN2/PB2BPPP/2RQ1RK1 w - - 0 11
8/8/4kpp1/3p4/3P1PP1/4K3/8/8 w - - 0 40
8/5k2/3p4/1p1Pp3/pP2Pp2/P4P2/8/6K1 b - - 0 1
8/8/8/4k3/8/8/4P3/4K3 w - - 0 1
3r2k1/pp3pp1/2p1n2p/4P3/1P3P2/P3B1P1/6KP/3R4 w - - 0 28
```

Positions 10 and 14 were mate in 1 until the end of stage 4. The search uses no shortcuts once it has found a mate, so those two made up 89% of the total. Totals and speeds from before cannot be compared with later ones.

Commits that change search or evaluation end their message with a `Bench: N` line. A speed-only commit must show the same number as before.

**Tests**

1. `uci` and `isready` replies.
2. `position` with a start position, a FEN, moves, castling and promotion.
3. A bad FEN or an illegal move in the middle leaves the old position in place.
4. `go depth 3` prints `info` lines and exactly one `bestmove`.
5. Mate score text, both signs, with even and odd distances.
6. Each `go` limit reaches `Limits`; bad numbers and unknown words are survived.
7. 10,000 lines of random words never crash it (fixed seed, under `asan`).
8. `setoption`: valid, out of range, not a number, unknown name.
9. Bench gives the same total twice, and the same after other searches.
10. In `threads`: `go infinite` prints no `bestmove` until `stop`; `stop` right after `go` works; `go` during a search; `isready` during a search; `quit` during a search. Repeat each 100 times.

**Stage 2 also ends with** `fastchess --compliance build/release/chess_bro`, a 100-game run against itself with no illegal moves or time losses, and a full game in a Windows chess app.

## 11. Matches

### Script

```
tools/match.sh [options] NEW [OLD]
```

`NEW` and `OLD` are Git commits, branches or tags. `OLD` defaults to `main`.

| Option | Meaning | Default |
|---|---|---|
| `--simplify` | SPRT bounds -5 and 0 | 0 and 5 |
| `--fixed N` | Play exactly N games, without SPRT | off |
| `--anchor ELO` | Play Stockfish at that strength instead of `OLD`. Needs `--fixed` | off |
| `--tc T` | Time control | `8+0.08` **(P)** |
| `--threads A[:B]` | Threads for `NEW` and `OLD`. With one number, both use it. Games at once become 10 divided by the larger, rounded down | 1 |
| `--note "..."` | What is being tested, for the log | commit subject |

What it does:

1. Turns both names into commit hashes. Uncommitted changes are never tested, and the script warns if there are any.
2. Builds each commit with the `release` preset in a temporary `git worktree`, and keeps the program in `build/engines/<hash>/`. An existing build is reused.
3. Unpacks the opening book into `build/` if needed, with `python3 -m zipfile`.
4. Runs this (paths shortened) from inside `build/match/<date>-<new>/`:

```
fastchess -engine cmd=... name=new-<hash> -engine cmd=... name=old-<hash>
  -each tc=8+0.08 -rounds 10000 -repeat -concurrency 10
  -openings file=8moves_v3.pgn format=pgn order=random
  -sprt elo0=0 elo1=5 alpha=0.05 beta=0.05 model=logistic
  -resign movecount=3 score=600 twosided=true
  -draw movenumber=40 movecount=8 score=10
  -pgnout file=games.pgn
```

5. Counts games lost on time, by illegal move or by crash. Any of these fails the run, whatever the score.
6. Adds a row to `docs/EXPERIMENTS.md`.

The resign and draw settings are **(P)**. Reaching 20,000 games without an SPRT result is logged as "unclear" and treated as a fail.

`model=logistic` makes "5 Elo" mean ordinary Elo. fastchess's default is a different scale.

### Opening book

`8moves_v3.pgn` from the Stockfish books repository: 34,700 balanced openings, public domain (CC0), about 0.8 MB zipped. It is committed as `tools/8moves_v3.pgn.zip`.

If more than 60% of self-play games are drawn **(P)**, switch to `UHO_4060_v4.epd` from the same place. Its openings favour one side, which produces fewer draws. A switch gets its own commit and a note in the log.

### Results log

`docs/EXPERIMENTS.md` is one table, newest last:

| Date | New | Old | Test | Games | Elo | Result | Bench | Note |
|---|---|---|---|---|---|---|---|---|
| 2027-01-10 | a1b2c3d | 9f8e7d6 | 0..5 | 3120 | +14.2 ± 7.9 | pass | 123456 | Example row |

Results are `pass`, `fail`, `unclear`, `fixed` or `broken`. A match ended by hand gets no row from the script, unless only fastchess was stopped and a game was already lost on time, by an illegal move or by a crash (`broken`). The lead checks `fastchess.log` for such games, then adds a row with the result `stopped`: no verdict, so nothing is merged.

### Outside opponent

Stockfish 17 from Ubuntu's `stockfish` package, with `UCI_LimitStrength=true` and `UCI_Elo=ELO`. Its lowest setting is 1320. At the end of each stage, play 400 games at a level where we score between 25% and 75%.

**Stage 3 checks**

1. A commit against itself with `--fixed 2000`: 0 Elo lies within the reported error.
2. A deliberately damaged version (queen worth 100) loses clearly.
3. A bad commit name, a failed build and an engine that crashes each give a clear error.

## 12. Table

```cpp
enum class Bound : std::uint8_t { None, Upper, Lower, Exact };
struct TableHit { Move move; int score, eval, depth; Bound bound; };

class Table {
 public:
  explicit Table(std::size_t megabytes);
  bool resize(std::size_t megabytes);     // also clears; false if memory ran out
  void clear();
  void newSearch();                       // makes existing entries one step older
  std::optional<TableHit> probe(std::uint64_t key, int ply) const;
  void store(std::uint64_t key, int ply, Move m, int score, int eval, int depth, Bound b);
  int  hashFull() const;                  // out of 1000
};
```

`resize`, `clear` and `newSearch` are called only when no search is running.

### Entry: 16 bytes

Two `std::atomic<std::uint64_t>` with relaxed order: `check = key ^ data`, and `data`:

| Bits of `data` | Field |
|---|---|
| 0-15 | Move |
| 16-31 | Score, signed 16-bit |
| 32-47 | Static evaluation, signed 16-bit (`NoScore` when in check) |
| 48-55 | Depth, 0 to 127. Quiescence uses 0 |
| 56-57 | Bound. `None` means empty |
| 58-63 | Age, 0 to 63, wrapping round |

### Layout and size

- Entries sit in groups of 4, aligned to 64 bytes, so one lookup touches one cache line.
- The group is `(key * groupCount) >> 64`, using 128-bit multiplication. Any size works, not just powers of two.
- `groupCount = megabytes * 1024 * 1024 / 64`. Memory comes from `new (std::nothrow)`.
- `resize` frees the old table first, so both never exist at once. If it fails, it falls back to 16 MB, and UCI reports that.

### Replacement

Within the group, pick the first that applies:

1. The entry with the same key. Keep it unchanged if it is from this search, at least 4 deeper **(P)**, and the new bound is not `Exact`.
2. An empty entry.
3. The entry with the lowest `depth - 8 * age difference` **(P)**.

When the new move is "none" and the key matches, the old move is kept.

### Mate scores

Stored as distance from the stored position: add `ply` to scores at or above `MateBound`, and subtract it from those at or below `-MateBound`. `probe` does the reverse.

### Use in search

- After the draw check, probe. A hit may end the node only if it is not on the main line (`beta - alpha == 1`), its depth is enough, its bound fits, and `halfmove() < 90` **(P)**. The last condition avoids trusting old scores close to the 50-move limit.
- Its move is searched first **if it is in the generated list**. Otherwise it is ignored.
- Its static evaluation saves calling Evaluate.
- Store at the end of each completed node: `Lower` if the score reached `beta`, `Exact` if it raised `alpha`, otherwise `Upper`, with no move for `Upper`.
- Quiescence probes and stores in the same way, with depth 0.

**Tests**

1. Store and probe, with every field at its lowest and highest value.
2. A different key in the same group misses.
3. Mate scores stored at one ply and read at another, both signs. A normal score is unchanged.
4. Each replacement rule, including age wrapping round.
5. An entry with one flipped bit, in either half, misses.
6. `clear`, `resize` to 1 MB and to an odd size, and `hashFull` when empty and full.
7. Search with Table on and the other `Features` off finds the same mates as before.
8. A bad move planted in Table is never played.
9. In `threads`: 4 threads store and probe the same few groups; every hit is a value some thread really stored.

## 13. Move ordering and shortcuts

Every row is one commit and one match, **in this order**. Failed ones are removed, logged, and may be retried once at the end of the stage.

Rows 1, 2, 4 and 5 are foundations, because later rows use them. If one of them does not pass, look for a bug, then stop and ask the user instead of going on without it.

All formulas and numbers live in `shortcuts.h` as small inline functions and constants. `search.cpp` only calls them. So numbers change in one place, and mutation testing can skip that file.

`Features::shortcuts` switches off every row that can change the result: 5 to 15 and 17. For row 5, only the skipping in quiescence counts. Rows 3, 4 and 16 only change the order. Row 18 only affects time.

Unless stated otherwise, a shortcut applies only off the main line, not in check, and when `alpha`, `beta` and the best score so far are not mate scores. `eval` is the static evaluation.

| # | Name | In plain words | Starting rule, all numbers (P) |
|---|---|---|---|
| 1 | **Table** | Reuse earlier results | Section 12 |
| 2 | **Zero-window search** (PVS) | Assume the first move is best, and only check that the others are not better | Later moves use window `(-alpha - 1, -alpha)`. If the score lands above `alpha` and below `beta`, search again with the full window |
| 3 | **Killers** | Try quiet moves that just refuted a sibling | 2 per ply, newest first. Cleared at the start of each search. Quiescence neither records nor uses them |
| 4 | **History** | Prefer quiet moves that worked elsewhere | See below |
| 5 | **Exchange evaluation** (SEE) | Work out who wins a series of captures on one square | Losing captures go last. Quiescence skips captures with SEE below 0, on the main line too and whatever the mate scores, but not when in check. The Table move is always searched |
| 6 | **Check extension** | Look one further when in check | `depth + 1` in check, while `ply < 2 * root depth`, but never above `MaxPly - 1`, the most Table can hold. Applies at every node, main line included and whatever the scores, and before the test for quiescence |
| 7 | **Aspiration window** | Guess the score is near the last one | From depth 5, window ±25. On a miss, double the width and move only the failing side. The width is the whole window: 50, then 100. If the last score is a mate, use the full window |
| 8 | **Reverse futility** | Already far ahead, so stop | `depth <= 6` and `eval - 80 * depth >= beta`: return `eval` |
| 9 | **Null move** | If passing the turn still wins, stop | `depth >= 3`, `eval >= beta`, the last move was not a pass, and we have a piece besides pawns and king. Search at `depth - 4 - depth / 4`. If `>= beta`, return it, or `beta` if it is a mate score |
| 10 | **Late move reduction** | Search later moves less deeply | See below |
| 11 | **Late move pruning** | Skip very late quiet moves | `depth <= 5`, after `4 + depth * depth` quiet moves |
| 12 | **Futility** | Skip quiet moves when far behind | `depth <= 6` and `eval + 120 + 90 * depth <= alpha`, never for the first move |
| 13 | **Exchange pruning** | Skip moves that lose material | `depth <= 6`; quiet with SEE below `-50 * depth`, or noisy below `-20 * depth * depth` |
| 14 | **Internal reduction** | No known best move, so spend less | `depth >= 4` and no Table move (no entry, or one without a move): `depth - 1`. Also on the main line, but never at the root. An open `beta` does not count as a mate score here. Rows 8 and 9 still use the full depth. Table stores the reduced one |
| 15 | **Improving** | Prune more when our position is getting worse | `improving` = `eval` is above ours 2 plies ago, or that one is not known (the first 2 plies, or we were in check). In 8, use `depth - 1` if improving. In 11, halve the count if not |
| 16 | **Continuation history** | History that also considers the previous move | See below |
| 17 | **Singular extension** | One move is much better than the rest, so look deeper | See below |
| 18 | **Time by stability** | Think longer when the best move keeps changing | Soft limit × 1.6 if the best move changed at this depth, × 0.9 if unchanged for 4 depths. Never above hard. **Not in the engine:** it lost its match with 1.4 and 0.75, and the retry with these numbers was unclear (plan, task 4.20) |

### Move order after all of these

| Order | Moves | Score |
|---|---|---|
| 1 | Table move | `2^30` |
| 2 | Noisy with SEE at or above 0 | `2^28` + capture score |
| 3 | Killers | `2^27 + 1`, `2^27` |
| 4 | Other quiet moves | Sum of histories |
| 5 | Losing noisy moves | `-2^28` + capture score |

All moves are generated and scored together. Generating them in steps is faster, but is added only if profiling shows it matters.

### Details

**History.** `int16_t history[2][64][64]`, by colour, from and to. When a quiet move causes a cutoff, it gains `b = min(1600, 150 * depth)` and quiet moves tried before it lose `b`, using `h += b - h * |b| / 16384`. Values therefore stay within ±16384. It is halved at the start of each search.

**Exchange evaluation.** `bool seeAtLeast(const Position&, Move, int threshold)`. Each side in turn captures with its least valuable attacker, uncovering sliders behind it, and may stop when continuing would lose. A king cannot capture onto an attacked square. Pins are ignored. Values are those in section 9. The gain for a promotion counts only for the move itself: a pawn that recaptures on the last rank later in the exchange still counts as a pawn. Between a knight and a bishop, the knight captures first. Between two pieces of the same kind, the one on the lowest square does. This is exact logic, so it lives in `moveorder.cpp` and is fully tested.

**Late move reduction.** For quiet moves from the fourth legal move on, at `depth >= 3`:

`r = 0.8 + ln(depth) * ln(move number) / 2.3`, rounded down, from a table built at start-up. One less on the main line, one less for a killer, and minus `history / 8192`. Then `r` is limited so the reduced depth is between 1 and `depth - 1`. If the reduced search beats `alpha`, repeat it at full depth with the zero window, then follow rule 2. The move number counts all legal moves, noisy ones too. An open `beta` (`Infinite`) does not count as a mate score here, so the root can reduce as well. Without row 2 there are no reductions.

**Continuation history.** `int16_t cont[12][64][12][64]`: previous piece and target, then this piece and target, about 1.2 MB per thread. One table, used for the move 1 ply back and the move 2 plies back. Updated, halved, cleared and limited like history, and added to it for the move order. The late move reduction still uses `history` alone. Skipped where that earlier move was a pass or lies before the root. Quiescence does not use it. A promotion counts as the pawn that moved.

**Singular extension.** When `ply > 0`, `depth >= 8`, the Table move has stored depth of at least `depth - 3`, its bound is `Lower` or `Exact`, and its score `s` is not a mate: search this node without that move at `(depth - 1) / 2` with a zero window just below `t = s - 2 * depth`. Below `t`: extend the Table move by 1. Otherwise, if `t >= beta`: return `t`. From `ply >= 2 * root depth` on, the whole row is skipped, as in rule 6. A node in check can get both extensions, so by arithmetic a line can reach about four times the root's depth. In practice it stayed close to it. The extension also applies on the main line and in check. Returning `t` is a shortcut, so the general conditions above hold for it.

This comes after rows 8, 9 and 14, and before the moves are scored. `depth` here includes the check extension. The inner search is `search` at the same ply with one more argument, the move to leave out. It differs from a normal search in this:

- It does not extend for check again, because `depth` already has that.
- It neither uses Table cutoffs nor stores. It still takes the evaluation from Table.
- Rows 8 and 9 do not apply at this node: they say that the position is good, not that another move is. They do apply below it.
- It does not look for a singular move at this node. It may below it.
- The move left out counts nowhere: not in the move number, nor among the quiet moves.
- With no other legal move it returns its `alpha`, so an only move is always singular. It must not return a mate or a draw.
- Killers and histories learn from it as usual.

It uses the same frame, so its best line must be cleared before the outer search goes on. Otherwise a node where no move beats `alpha` would store a move from it.

**Time by stability** (not in the engine, kept as a record). Only depths that finished count. After each one, compare its best move with that of the depth before:

- Different: soft limit × 8/5.
- The same, and this has now been so for at least 4 depths in a row: soft limit × 9/10.
- Otherwise, and at depth 1, which has nothing to compare with: the soft limit as it is.

The factor always applies to the original soft limit, so factors never pile up. The result is never above the hard limit, which itself never changes. It is only for a game clock. With `movetime` nothing changes, because the app asked for all of that time. With both, the factor applies to the clock's soft limit, and then the smaller limit counts. A soft limit of 1 ms can round down to 0, which only means that the search stops after that depth. Searches limited by depth or nodes stay exactly the same, and so does the bench total. `Features::shortcuts` does not switch it off.

**Tests**

1. SEE: at least 15 hand-worked cases, including uncovered sliders, a king recapture, en passant and promotion.
2. Order: Table move, good captures, killers, history and bad captures come out in the order above.
3. History never leaves ±16384, for any sequence of updates.
4. With only `zeroWindow` on, the root score is the same as plain alpha-beta at fixed depth.
5. Null move is not tried with only pawns and a king.
6. With everything on: mate tests from section 9 still pass, and 1,000 positions from random games at depth 6 give only legal moves under `asan`.

## 14. The net

### Shape

`(768 -> 128)x2 -> 1`: 768 yes-or-no inputs, 128 totals from each side's viewpoint, one output.

**Input number**, seen from side `p`, for a piece of colour `c` and type `t` on square `s`:

`(c == p ? 0 : 384) + 64 * t + (p == White ? s : s ^ 56)`

### File

`nets/net.bin`, little-endian 16-bit numbers, exactly as Bullet writes `quantised.bin`:

```cpp
struct alignas(64) Network {                // 197,440 bytes
  std::int16_t inputWeights[768][128];      // scaled by 255
  std::int16_t inputBias[128];              // scaled by 255
  std::int16_t outputWeights[256];          // scaled by 64: ours, then theirs
  std::int16_t outputBias;                  // scaled by 255 * 64
};                                          // then 62 bytes of padding, also in the file
static_assert(sizeof(Network) == 197440);
```

**Embedding:** `net_data.cpp` uses the assembler's `.incbin`, and defines the symbol `netData`. An assembler `.if` stops the build if the file is not 197,440 bytes. It is placed in `.rodata` on Linux and `.rdata` on Windows, aligned to 64 bytes, because the AVX2 code relies on that. CMake lists the net as a dependency, so replacing it triggers a rebuild.

### Interface

```cpp
struct alignas(64) Accumulator { std::int16_t side[2][128]; };   // White's view, Black's view

extern "C" const Network netData;
void refresh(const Network&, const Position&, Accumulator& out);
void update(const Network&, const Position& before, const Position& after,
            const Accumulator& from, Accumulator& to);
int  evaluate(const Network&, const Accumulator&, Color sideToMove);
int  outputSum(const Network&, const Accumulator&, Color sideToMove);       // `sum` below, with AVX2
int  outputSumPlain(const Network&, const Accumulator&, Color sideToMove);  // the same, only for tests
```

Functions take the net as a parameter so that tests can use small invented ones.

**Updates.** For each of the 12 piece kinds, compare the old and new bitboards: `removed = old & ~new`, `added = new & ~old`. A move adds at most 2 pieces and removes at most 2. Search calls `refresh` at the root, and `update` after each legal `play`. A pass changes no pieces, so it copies.

This does some work that is never used. Delaying updates until an evaluation is needed is a later speed improvement, only if profiling supports it.

### Whole-number maths

```
v      = clamp(total, 0, 255)                  for each of the 256 totals, side to move first
sum    = Σ v * v * weight                      32-bit
output = (sum / 255 + outputBias) * 400 / (255 * 64)      64-bit
result = output, limited as in section 3
```

Division rounds towards zero, the same as Bullet's example.

**Why nothing overflows.** Training limits every weight to ±1.98, so input weights stay within ±505 and output weights within ±127.

| Step | Largest value | Limit | Fits |
|---|---|---|---|
| Running total: 32 pieces and a bias | 33 × 505 = 16,665 | 32,767 | Yes |
| `v * weight` in 16 bits | 255 × 127 = 32,385 | 32,767 | Yes |
| `sum` | 255 × 255 × 127 × 256 = 2,114,092,800 | 2,147,483,647 | Yes, just |
| `sum / 255 * 400` | about 3.3 billion | 2,147,483,647 | **No**, so this step uses 64 bits |

The limits depend on 128 totals and these scales. Changing either means redoing this table.

**Speed.** The output sum is written with AVX2: multiply `v * weight` in 16 bits, then `_mm256_madd_epi16` with `v`. A plain loop version stays for tests. Accumulator loops are plain code that the compiler vectorises.

### Replacing the old evaluation

Done in task 5.7: `evaluate.h/.cpp` is gone, and Search calls the net directly. Comparisons with the old evaluation use commit `72d7e63`.

- `Searcher` has one `Accumulator` per half-move, and a private pointer to its net. It points to `netData`, and only tests change it. Most search tests use a small invented net that scores much like the old evaluation, so a new net does not change their numbers.
- `net_data.cpp` is compiled without link-time optimisation, so that the assembler reads the net file right there.

**Tests**

1. Input numbers for a few pieces, by hand, from both sides.
2. A tiny invented net gives a hand-worked result.
3. `update` equals `refresh` after every move of random games, including castling, en passant and promotion, and after a pass.
4. The AVX2 version equals the plain one for random totals and weights, including the extremes in the table above.
5. The embedded net's weights are within the limits above.
6. Swapping the colours gives the same score.
7. **Matches the trainer:** `nets/reference.txt` holds the trainer's own output for the first 10 bench positions, one `FEN | score` per line, from the side to move. Ours is within 40 centipawns or 5%, whichever is larger **(P)**. This catches a wrong layout, which would otherwise give nonsense without an error. The trainer scores with the exact weights and we use rounded ones. With the trial net that alone made a typical difference of 11 centipawns, and 99.9% of 20,000 positions were within 40, so the first limit of 10 failed correct code. Every layout mistake tried was off by more than 150 on at least one of the 10 positions. A missing `outputBias` is too small to show here; test 2 covers it.

## 15. Datagen and training

### Command

```
datagen out FILE seed N positions N [nodes 5000]
```

It refuses to start if `FILE` exists, so data is never overwritten. It checks every write, and exits with code 1 and a message if the disk fills up. Each finished game is written in one go. It stops after the game that reaches `positions`, and prints progress once a minute.

### One game

1. Clear Table and move-ordering memory. Start from the start position.
2. Play 8 or 9 random legal moves, with equal chance **(P)**, so both sides get to move first. If the game ends during these, start again.
3. Search each position with exactly `nodes` positions. If the first score is beyond ±400 **(P)**, drop the game.
4. Play the best move, and repeat until the game ends.

| Ending | Result |
|---|---|
| Checkmate, stalemate, threefold repetition, 50 moves, too little material | By the rules |
| A mate score | Win for that side |
| Score beyond ±900 for the same side, 4 half-moves in a row (P) | Win for that side |
| Score within ±10 for 10 half-moves in a row, from half-move 80 (P) | Draw |
| 400 half-moves (P) | Draw |

Half-moves are counted from the start position, random ones included. The draw rule looks only at scores from half-move 80 on, so it needs ten of those. The endings by the rules are checked before a search, and checkmate goes before the 50-move rule. The win limit was first ±1500. The old evaluation scores king and queen against king lower than that, and 5,000 positions per move do not always find the mate, so a quarter of those positions in the trial were saved as draws. With ±900, a sample of 400,000 positions had none.

**Kept positions:** all searched ones, except in check, with a noisy best move, with a mate score, or if the search ran out of positions before it finished depth 1. Such a search has no score, and the ending rules count it as 0.

**Line format:** `<FEN> | <score> | <result>`, for example `... w KQkq - 0 9 | 35 | 1.0`. Score is in centipawns from **White's** side, so it is negated when Black is to move. Result is `1.0` for a White win, `0.5` or `0.0`.

**Starting from openings.** Only for the experiment in task 5.7b of the plan. `datagen ... openings FILE` replaces step 2 above: pick a random line of `FILE`, then play 1 or 2 random legal moves, with equal chance. The random moves are needed because a round of 30 million positions takes about 300,000 games, and the book has far fewer openings. After an emptied Table, the same position always gives the same game.

- `FILE` has one FEN per line: the position after the 8 moves of each odd-numbered opening in `8moves_v3.pgn`.
- Half-moves are still counted from the start position, so the FEN's move number gives the count.
- Without `openings`, nothing changes: the same seed gives the same file as before.

**Random numbers** come from our own SplitMix64 generator, not the standard library's distributions, which differ between compilers. The same seed always gives the same file.

### Commands for one round

Round `N` lives in `data/rN/`. Bullet is pinned to commit `ba82af5be80205abb930a9f94a7024d7ecd3ea6a` in both places below.

| Step | Command |
|---|---|
| Set up, once | `cuda-cudart-dev`, `cuda-nvrtc-dev` and `libcublas-dev`, version 12.8 or newer but not newer than the Windows driver, from NVIDIA's Ubuntu source, with `CUDA_PATH` set to their folder. Ubuntu's own package is 12.4, which is too old for the RTX 5060 |
| Set up, once | `cargo install --git https://github.com/jw1912/bullet --rev <commit> bullet-utils` |
| 1. Generate | `tools/datagen.sh N POSITIONS`: 10 processes at a time. Files of 100,000 positions, at most 1,000 of them, with seeds `1000 * N + 0..999`, named `data/rN/000.txt` and so on |
| 2. Convert each file | `bullet-utils convert --from text --input 000.txt --output 000.data` |
| 3. Join | `cat data/rN/[0-9][0-9][0-9].data > data/rN/all.data` |
| 4. Shuffle | `bullet-utils shuffle --input all.data --output shuffled.data --mem-used-mb 8192` |
| 5. Check | `bullet-utils validate --input shuffled.data` |
| 6. Train | `cargo run --release --manifest-path tools/train/Cargo.toml -- rN data/rN/shuffled.data [more files]` |
| 7. Install the net | Copy `checkpoints/rN-<last>/quantised.bin` to `nets/net.bin`, and the printed reference scores to `nets/reference.txt` |
| 8. Prove it | Run the tests, commit on a branch, `tools/match.sh` |

**Stopping and continuing.** The laptop is often unplugged, so a round must survive that. A file is called `.part` until it is complete. Running `tools/datagen.sh` again with the same numbers keeps the complete files and makes the missing ones, so a restart of the PC costs at most the files in progress. The round keeps its own copy of the engine, and `round.txt` with its commit and size. While the charger is out, the processes can simply be frozen (`SIGSTOP`), which costs nothing.

`tools/prepare.sh N` runs steps 2 to 5, and stops if any line fails to convert or `validate` reports an error.

Before the first round, look over 100 random lines by hand, and check that wins, draws and losses are plausible.

### Training program

`tools/train/` is a small Rust project: `Cargo.toml` naming the pinned `bullet_lib` with its `cuda` feature, and one `src/main.rs` based on Bullet's `simple` example. The session that writes it walks the user through each line. Settings:

| Setting | Value | Meaning |
|---|---|---|
| Inputs, layers | `Chess768`, 128, both viewpoints, SCReLU | The shape above. SCReLU is "limit to 0..1, then square" |
| Saved as | `l0w`, `l0b` × 255; `l1w` × 64; `l1b` × 16320; all rounded | The file layout above |
| Scale | 400 | Turns centipawns into a winning chance |
| Optimiser | AdamW, defaults | Its defaults limit weights to ±1.98, which the overflow table needs |
| Batch, batches per superbatch | 16,384 and 6,104 | One superbatch is about 100 million positions |
| Superbatches | 40 (P) | |
| Learning rate | 0.001, × 0.1 every 18 superbatches (P) | |
| Result weight | 0.75 (P) | The target is 75% game result and 25% search score |
| Save | Every 10 superbatches | |
| At the end | Print `400 * trainer.eval(fen)` for the first 10 bench positions | Makes `reference.txt` |

### Rounds

| Round | Data from | New positions (P) | Trained on |
|---|---|---|---|
| 1 | Hand-written evaluation | 30 million | Round 1 |
| 2 | Net 1 | 60 million | Rounds 1 and 2 |
| 3 and later | Latest net | 100 million | The last two rounds |

- **Time:** the trial run kept 17.7 million positions an hour with 10 processes, on mains power. That is about 1.7 hours for round 1, 3.4 for round 2 and 5.7 for later ones. It will change with the net's speed, and the laptop sometimes runs at half speed, so measure just before each round.
- **Disk:** about 63 bytes a line, so 100 million is about 6.3 GB of text and 3.2 GB converted. Delete a round's text once its net is accepted.
- **If a net loses:** first check test 7 in section 14 and the data by eye. Then try a result weight of 0.4, then twice the data. If round 1 still fails after these, use public Leela data, as DESIGN.md says.
- **Stop**, from round 3 on, after one round that fails to gain. If a second, always-on PC does the work instead of the laptop, stop after two in a row.
- **The net's scale.** Net 1's scores are 2.37 times as large as the old evaluation's, as an average over 10,000 positions from round 1. Centipawn numbers chosen for the old evaluation therefore mean less now: those in rules 8 and 12 in section 13, the root's window, the ending rules above, and the limits at which `tools/match.sh` ends a game. Task 5.8 brings the scores back to the old scale with one number, the 400 in section 14. The training program must use the same number as its scale, or the next net would learn from scores that mean something else. This is one change with one match. A later net whose scale is within 10% of that needs no change.

**Tests**

1. The same seed gives identical bytes; different seeds differ.
2. Each ending rule, using invented score sequences.
3. Score and result are from White's side for both sides to move, with a known winning position.
4. No written position is in check, has a noisy best move or has a mate score.
5. Every line's FEN is accepted by `fromFen`, and every line has three fields.
6. An existing file, and a folder that cannot be written to, give an error and exit code 1.
7. For task 5.7b: with `openings`, every game starts from a line of the file plus 1 or 2 moves, and both sides get to move first. A missing or empty file, or a line that `fromFen` refuses, gives an error and exit code 1.
8. For task 5.7b: without `openings`, a fixed seed gives the same bytes as commit `4dfd87f`.

## 16. Lazy SMP

```cpp
class ParallelSearch {                       // replaces the single Searcher in Uci
 public:
  ParallelSearch(Table& table, int threads);
  void setThreads(int n);                    // recreates the searchers
  void newGame();
  SearchResult run(/* same as Searcher::run */);
};
```

- **Searchers** are kept between moves, so each keeps its move-ordering memory.
- **Threads** are created for each search and joined at its end. Creating one takes a fraction of a millisecond, which is much simpler than keeping them waiting.
- **The first searcher** runs on the thread that called `run`. It alone checks limits, watches the UCI `stop`, calls `onInfo` and gives the answer.
- **Helpers** get the position, no time limits, no callback, and a private `helperStop` flag. When the first searcher ends, it sets `helperStop` and joins them.
- **Making them differ:** helpers with odd numbers start at depth 2 instead of 1. Small timing differences do the rest, through Table.
- **Counting:** each searcher's position count is a relaxed `std::atomic<uint64_t>` that only its owner writes. The first searcher adds them up for `info` and for `nodes` limits, every 2,048 positions. A `nodes` limit is therefore exact with one thread, and approximate with more.
- `newSearch()` on Table is called once per `go`, before any helper starts.
- With `Threads = 1`, results are identical to before, and bench must not change.

**Tests**

1. One thread gives the same bench total as `Searcher` alone.
2. In `threads`: 4 threads find the mates from section 9.
3. In `threads`: `stop`, `nodes` and `depth` limits end all threads. Repeat 100 times.
4. In `threads`: changing `Threads` between searches; `quit` during a 4-thread search.
5. The whole `threads` suite is clean under `tsan`.

**Matches:** the same commit with 2 threads against 1 (`--threads 2:1`), then 4 against 1 (`--threads 4:1`).

## 17. Tuning and Lichess

### Tuning numbers

- Numbers in `shortcuts.h` are listed once in a macro: `X(name, value, min, max, step)`. Normal builds turn each into a compile-time constant. The `tune` build turns them into variables with a UCI option each, changed only while no search is running.
- The tuner is **weather-factory** at commit `19b4805`, used outside the repo with fastchess. It changes many numbers slightly at once, plays games, and moves them in the direction that wins (SPSA).
- Tune in groups of at most 12 related numbers, for about 20,000 games at `8+0.08`, 10 at once **(P)**. The outcome is one commit, which must pass a normal match.

### Lichess bot (optional)

- Use `lichess-bot` in its own folder outside the repo, running the `release` program with `Hash` 256 and `Threads` 4 **(P)**. Accept standard chess only, from 1+0 up to 15+10.
- The user creates the bot account and its token, and types the token into the config themselves. It is never committed.

## 18. Mutation testing

`mull.yml` in the repo root:

```yaml
mutators:
  - cxx_default
  - cxx_bitwise
  - cxx_bitwise_assignment
  - cxx_arithmetic_assignment
  - cxx_remove_void_call
includePaths:
  - src/.*
  - include/.*
excludePaths:
  - include/shortcuts\.h
  - src/main\.cpp
```

`tools/mutate.sh PART` does a clean `mull` build of only that part's files, then runs `mull-runner-21 --no-cache --timeout 60000 build/mull/tests -- --test-suite=PART -aa=1`. `-aa=1` stops a run at its first failed check, which cuts the run on `search` from 27 minutes to 10. The script takes the shared lock itself, like `check.sh`. Mull picks files at compile time, so the script writes its own config, with only `src/PART.cpp` and `include/PART.h`, and points `MULL_CONFIG` to it.

- `--no-cache`: without it, old results are reused even after the tests change.
- The `mull` build has no coverage data on purpose. With it, Mull skips code it thinks no test runs, and it is sometimes wrong. Without it, every mutant is run, and code that no test runs shows up as survivors.
- Mull makes no mutants for an inline header function that nothing calls, so QA checks by eye that each one has a test.

| Part | Investigate every survivor | Review only |
|---|---|---|
| `attacks`, `position`, `movegen`, `timebudget`, `table`, `nnue`, exchange evaluation in `moveorder` | Yes | |
| `search`, `uci`, `datagen`, rest of `moveorder` | | Yes |

A harmless survivor gets a short comment beside the code, saying why no test can tell the difference.

## 19. Left out on purpose

These are possible later, but are not part of the plan:

- **Search:** correction history, capture history, probcut, generating moves in steps, delayed net updates.
- **Net:** larger layers, king-dependent inputs, several outputs.
- **System:** large memory pages, persistent threads, a check for old CPUs at start-up.

Each would be an ordinary change that must win a match. DESIGN.md's non-goals still apply.
