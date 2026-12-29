#!/usr/bin/env python3
"""Positions where our engine went clearly wrong in its own games. For information only: matches decide.

  mistakes.py collect GAMES.pgn   prints them, one "<FEN> | <good moves>" per line, and its progress on stderr
  mistakes.py count PROGRAM       prints how many of those in mistakes.txt, next to this script, PROGRAM gets wrong

Both use 2 cores. Neither takes the lock: flock -n -s /tmp/chess_bro.lock taskset -c 0-1 tools/mistakes.py ..."""
import atexit
import random
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Timer

NODES = 2_000_000
MAX_KEPT, MAX_CHECKED = 300, 4000
MISTAKE, GOOD = 150, 50  # centipawns below the best move
DECIDED = 1500  # A mate counts as this, and no score counts as more: +20 instead of a mate is not a mistake.
TIMEOUT = 60  # seconds for one answer
START = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'
MOVE = re.compile(r'([^\s{}]+)\s+\{([^}]*)\}')  # Nf3 {+0.35/6 0.512s}, or Nf3 {book}


class Engine:
    def __init__(self, program):
        self.name = program
        self.process = subprocess.Popen([program], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, errors='replace')
        atexit.register(self.process.kill)
        self.ask('uci', until='uciok')

    def ask(self, *commands, until):
        """Sends the commands, and returns the lines up to the one that starts with `until`."""
        timer = Timer(TIMEOUT, self.process.kill)
        timer.start()
        lines = []
        try:
            self.process.stdin.write('\n'.join(commands) + '\n')
            self.process.stdin.flush()
            for line in self.process.stdout:
                lines.append(line)
                if line.startswith(until):
                    return lines
        except BrokenPipeError:
            pass
        finally:
            timer.cancel()
        sys.exit(f"mistakes.py: {self.name} crashed, or gave no '{until}' in {TIMEOUT} s, after: {commands}")


def stockfish():
    engine = Engine('/usr/games/stockfish')
    engine.ask('setoption name MultiPV value 4', 'isready', until='readyok')
    return engine


def look(sf, fen, move=''):
    """The FEN after `move`, and the legal moves there."""
    out = ''.join(sf.ask(f'position fen {fen} moves {move}', 'd', 'go perft 1', until='Nodes searched'))
    return re.search(r'^Fen: (.*)', out, re.M)[1], re.findall(r'^(\w+): 1$', out, re.M)


def to_uci(fen, legal, san):
    """Nf3 to g1f3."""
    board, side = fen.split()[:2]
    rows = re.sub(r'\d', lambda digit: ' ' * int(digit[0]), board).split('/')
    rank = '1' if side == 'w' else '8'
    san = san.rstrip('+#')
    san = {'O-O': f'Ke{rank}g{rank}', 'O-O-O': f'Ke{rank}c{rank}'}.get(san, san)
    parts = re.fullmatch(r'([KQRBN]?)([a-h]?)([1-8]?)x?([a-h][1-8])=?([QRBN]?)', san)
    if parts:
        piece, file, rank, to, promoted = parts.groups()
        found = [m for m in legal if m[2:] == to + promoted.lower() and m[0].startswith(file) and m[1].startswith(rank)
                 and rows[8 - int(m[1])]['abcdefgh'.index(m[0])].upper() == (piece or 'P')]
        if len(found) == 1:
            return found[0]
    sys.exit(f"mistakes.py: cannot read the move '{san}' in {fen}")


def search(sf, fen, only=''):
    """The best lines as (score, move), with Stockfish's choice first."""
    out = sf.ask(f'position fen {fen}', f'go nodes {NODES}{only}', until='bestmove')
    lines = {}  # The last ones win. A score that is only a bound, when time ran out, is close enough.
    for rank, kind, score, move in re.findall(r' multipv (\d+) score (\w+) (-?\d+) .*? pv (\w+)', ''.join(out)):
        if kind == 'mate':
            score = -DECIDED if score[0] == '-' else DECIDED
        lines[int(rank)] = max(-DECIDED, min(DECIDED, int(score))), move
    return [lines[rank] for rank in sorted(lines)]


def check(sf, moves):
    """The line for mistakes.txt if the last move was a mistake, else None."""
    fen, legal = look(sf, START)
    for san in moves[:-1]:
        fen, legal = look(sf, fen, to_uci(fen, legal, san))
    played = to_uci(fen, legal, moves[-1])
    sf.ask('ucinewgame', 'isready', until='readyok')
    lines = search(sf, fen)
    best = lines[0][0]
    good = [move for score, move in lines if score >= best - GOOD]
    if len(good) == len(lines) or played in good:
        return None
    if best - search(sf, fen, f' searchmoves {played}')[0][0] < MISTAKE:
        return None
    return f'{fen} | {" ".join(good)}'


def picks(games):
    """The moves of each game up to a random one that our engine chose with a score within 3 pawns."""
    rng = random.Random(1)
    rng.shuffle(games)
    for game in games:
        # match.sh calls Stockfish sf-<Elo>.
        ours = [not name.startswith('sf-') for name in re.findall(r'\[(?:White|Black) "(.*)"', game)]
        moves = MOVE.findall(game)
        # The score is from the side of the player who moved. A book move has none, and a mate is +M5.
        choices = [ply for ply, (_, comment) in enumerate(moves)
                   if ours[ply % 2] and (score := re.match(r'[+-]?\d+\.\d+', comment)) and abs(float(score[0])) <= 3]
        if choices:
            yield [san for san, _ in moves[:rng.choice(choices) + 1]]


def two_at_once(function, items, make_engines):
    """function(engines, item) for each item, in order, by 2 workers."""
    idle = [make_engines(), make_engines()]

    def work(item):
        engines = idle.pop()
        result = function(engines, item)
        idle.append(engines)
        return result

    with ThreadPoolExecutor(2) as pool:
        yield from pool.map(work, items, buffersize=8)


def collect(pgn):
    kept, checked = set(), 0
    for line in two_at_once(check, picks(re.split(r'\n(?=\[Event )', Path(pgn).read_text())), stockfish):
        checked += 1
        if line and line not in kept:
            kept.add(line)
            print(line, flush=True)
        if checked % 100 == 0:
            print(f'{checked} checked, {len(kept)} kept', file=sys.stderr)
        if len(kept) == MAX_KEPT or checked == MAX_CHECKED:
            break
    print(f'Done: {checked} checked, {len(kept)} kept', file=sys.stderr)


def is_wrong(engines, line):
    sf, engine = engines
    fen, _, good = line.partition(' | ')
    legal = look(sf, fen)[1]
    if not good or not set(good.split()) <= set(legal):
        sys.exit(f"mistakes.py: bad line in mistakes.txt: '{line}'")
    answer = engine.ask('ucinewgame', f'position fen {fen}', f'go nodes {NODES}', until='bestmove')[-1]
    move = ''.join(answer.split()[1:2])
    if move not in legal:
        sys.exit(f"mistakes.py: {engine.name} answered '{answer.strip()}' in {fen}")
    return move not in good.split()


def count(program):
    lines = Path(__file__).with_name('mistakes.txt').read_text().splitlines()
    if not lines:
        sys.exit('mistakes.py: mistakes.txt is empty')
    wrong = sum(two_at_once(is_wrong, lines, lambda: (stockfish(), Engine(program))))
    print(f'{wrong} of {len(lines)} wrong')


if __name__ == '__main__':
    try:
        match sys.argv[1:]:
            case ['collect', pgn]: collect(pgn)
            case ['count', program]: count(program)
            case _: sys.exit(__doc__)
    except OSError as error:
        sys.exit(f'mistakes.py: {error}')
    except KeyboardInterrupt:
        sys.exit('mistakes.py: interrupted')
