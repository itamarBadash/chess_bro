#!/usr/bin/env bash
# Plays the commit NEW against the commit OLD (or Stockfish), and adds a row to docs/EXPERIMENTS.md.
# Exits 0 if the match finished, whatever the score, 1 if it was broken, 2 if there is no result and no row.
# It does not take the lock: flock -x /tmp/chess_bro.lock tools/match.sh ...
set -euo pipefail

die() { echo "match.sh: $*" >&2; exit 2; }
usage="usage: tools/match.sh [--simplify | --fixed N] [--anchor ELO] [--tc T] [--threads A[:B]] [--note TEXT] NEW [OLD]"

max_games=20000
max_threads=10  # all jobs together use at most 10 of the 20 cores (DESIGN.md section 2)
elo0=0 elo1=5 simplify='' fixed='' anchor='' tc='' threads='' note='' names=()
while [[ $# -gt 0 ]]; do
  case $1 in
    --fixed | --anchor | --tc | --threads | --note) [[ -n ${2-} ]] || die "$1 needs a value. $usage" ;;
  esac
  case $1 in
    --simplify) simplify=1 elo0=-5 elo1=0 ;;
    --fixed) fixed=$2; shift ;;
    --anchor) anchor=$2; shift ;;
    --tc) tc=$2; shift ;;
    --threads) threads=$2; shift ;;
    --note) note=$2; shift ;;
    -*) die "unknown option '$1'. $usage" ;;
    *) names+=("$1") ;;
  esac
  shift
done

[[ ${#names[@]} -eq 1 || ${#names[@]} -eq 2 ]] || die "$usage"
[[ -z $fixed || $fixed =~ ^[1-9][0-9]{0,5}$ ]] || die "--fixed needs a number of games, not '$fixed'"
[[ -z $fixed || $((fixed % 2)) -eq 0 ]] || die "--fixed needs an even number: each opening is played with both colours"
[[ -z $fixed || -z $simplify ]] || die "--simplify is about the SPRT, and --fixed plays without it"
[[ -z $anchor || -n $fixed ]] || die "--anchor needs --fixed"
[[ -z $anchor || ${#names[@]} -eq 1 ]] || die "--anchor plays Stockfish instead of OLD, so leave out '${names[1]}'"
[[ -z $threads || $threads =~ ^[1-9][0-9]?(:[1-9][0-9]?)?$ ]] || die "--threads needs A or A:B, not '$threads'"

new_threads=${threads%:*} old_threads=${threads#*:}
most=$((${new_threads:-1} > ${old_threads:-1} ? ${new_threads:-1} : ${old_threads:-1}))
[[ $most -le $max_threads ]] || die "at most $max_threads threads"

cd "$(dirname "${BASH_SOURCE[0]}")/.."
root=$PWD log=docs/EXPERIMENTS.md date=$(date +%F)
[[ -w $log ]] || die "cannot write $log"
command -v fastchess > /dev/null || die "fastchess is not on the PATH"

commit() { git rev-parse --verify --quiet --end-of-options "$1^{commit}" || die "no commit, branch or tag '$1'"; }
new=$(commit "${names[0]}")
new_short=$(git rev-parse --short "$new")
if [[ -n $anchor ]]; then
  stockfish=$(PATH=$PATH:/usr/games command -v stockfish) || die "stockfish is not installed"
  # Stockfish ignores a level outside its range, and would play at full strength.
  read -r min max < <(echo uci | "$stockfish" | sed -n 's/^option name UCI_Elo .* min \([0-9]*\) max \([0-9]*\).*/\1 \2/p') || die "'$stockfish' has no UCI_Elo option"
  [[ $anchor =~ ^[1-9][0-9]{3}$ && $anchor -ge $min && $anchor -le $max ]] || die "--anchor must be from $min to $max"
  old_short=sf-$anchor
  opponent=(cmd="$stockfish" name="$old_short" option.UCI_LimitStrength=true option.UCI_Elo="$anchor")
else
  old=$(commit "${names[1]:-main}")
  old_short=$(git rev-parse --short "$old")
  opponent=(cmd="$root/build/engines/$old/chess_bro" name="old-$old_short")
fi
[[ -z $(git status --porcelain) ]] || echo "match.sh: warning: there are uncommitted changes, and they are not tested" >&2

tree=$root/build/engines/tree-$$
cleanup() {
  [[ ! -e $tree ]] || git worktree remove --force "$tree" || echo "match.sh: could not remove the worktree $tree" >&2
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP

# The program is moved into place last, so an interrupted build is never reused.
build() {
  local dir=build/engines/$1
  if [[ -x $dir/chess_bro ]]; then
    echo "Reusing $dir"
    return
  fi
  mkdir -p "$dir"
  git worktree add --quiet --detach "$tree" "$1" || die "could not check out $1"
  (cd "$tree" && cmake --preset release && taskset -c 0-9 cmake --build build/release --target chess_bro) || die "commit $1 does not build"
  mv "$tree/build/release/chess_bro" "$dir/chess_bro"
  git worktree remove --force "$tree"
}
build "$new"
[[ -n $anchor ]] || build "$old"
bench=$("build/engines/$new/chess_bro" bench | sed -n 's/^Bench: \([0-9]*\)$/\1/p') || die "bench failed in commit $new"
[[ -n $bench ]] || die "bench gave no total in commit $new"

python3 -m zipfile -e tools/8moves_v3.pgn.zip build/book

# A second match on the same day gets a number.
dir=build/match/$date-$new_short count=1
mkdir -p build/match
until mkdir "$dir" 2> /dev/null; do
  count=$((count + 1)) dir=build/match/$date-$new_short-$count
  [[ $count -lt 1000 ]] || die "cannot make a folder in build/match"
done
cd "$dir"

games=${fixed:-$max_games}
sprt=(-sprt elo0="$elo0" elo1="$elo1" alpha=0.05 beta=0.05 model=logistic)
[[ -z $fixed ]] || sprt=()
echo "Playing $new_short against $old_short. To watch: tail -f $PWD/fastchess.log"
status=0
fastchess \
  -engine cmd="$root/build/engines/$new/chess_bro" name="new-$new_short" ${threads:+option.Threads="$new_threads"} \
  -engine "${opponent[@]}" ${threads:+option.Threads="$old_threads"} \
  -each tc="${tc:-8+0.08}" -rounds $((games / 2)) -repeat -concurrency $((max_threads / most)) \
  -openings file="$root/build/book/8moves_v3.pgn" format=pgn order=random \
  "${sprt[@]}" \
  -resign movecount=3 score=600 twosided=true \
  -draw movenumber=40 movecount=8 score=10 \
  -pgnout file=games.pgn > fastchess.log 2>&1 || status=$?

# fastchess prints a line for each finished game. Games still running when the SPRT ends get none, and a time loss or
# crash there is only in the summary at the end. After a crash it stops at once, without a summary.
read -r finished late illegal crashed < <(awk '
  /^Finished game / { finished++ }
  /^Finished game .*loses on time/ { late++ }
  /^Finished game .*makes an illegal move/ { illegal++ }
  /^Finished game .*(disconnects|connection stalls)/ { crashed++ }
  /^ *Timeouts: / { late2 += $2 }
  /^ *Crashed: / { crashed2 += $2 }
  END { print finished + 0, (late > late2 ? late : late2) + 0, illegal + 0, (crashed > crashed2 ? crashed : crashed2) + 0 }
' fastchess.log)

result='' elo='-'
if [[ $crashed -eq 0 && $status -ne 0 ]]; then
  tail -n 6 fastchess.log >&2
  die "fastchess stopped without a result, see $PWD/fastchess.log"
elif [[ $((late + illegal + crashed)) -gt 0 ]]; then
  result=broken games=$finished
else
  played=$(sed -n 's/^Games: \([0-9]*\),.*/\1/p' fastchess.log | tail -n 1)
  read -r value error < <(sed -n 's/^Elo: \([^ ]*\) +\/- \([^ ,]*\),.*/\1 \2/p' fastchess.log | tail -n 1) || die "no score in $PWD/fastchess.log"
  elo=$(LC_ALL=C printf '%+.1f ± %.1f' "$value" "$error")
  if grep -q '^SPRT .* completed - H1 was accepted' fastchess.log; then result=pass
  elif grep -q '^SPRT .* completed - H0 was accepted' fastchess.log; then result=fail
  elif [[ $played != "$games" ]]; then die "only ${played:-0} of $games games in $PWD/fastchess.log"
  elif [[ -n $fixed ]]; then result=fixed
  else result=unclear
  fi
  games=$played
fi

test="$elo0..$elo1"
[[ -z $fixed ]] || test=fixed
test+="${tc:+, tc $tc}${threads:+, threads $threads}"
[[ -n $note ]] || note=$(git log -1 --format=%s "$new")
note=${note//$'\n'/ }
row="| $date | $new_short | $old_short | $test | $games | $elo | $result | $bench | ${note//|/\\|} |"
echo "$row" >> "$root/$log"
echo "$row"
if [[ $result == broken ]]; then
  echo "match.sh: broken: $late games lost on time, $illegal by illegal move, $crashed by crash or stall. See $PWD" >&2
  exit 1
fi
