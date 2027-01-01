#!/usr/bin/env bash
# Makes the training data of round N in data/rN/: 10 programs at a time, each with its own file and seed.
# Run it again with the same numbers after an interruption: it keeps the complete files and makes the missing ones.
# Exits 0 if the round is complete, 1 if a program failed, 2 if the run could not start.
# It takes the shared lock itself, so do not call it through flock.
set -euo pipefail

die() { echo "datagen.sh: $*" >&2; exit 2; }

[[ $# -eq 2 && $1 =~ ^(0|[1-9][0-9]{0,5})$ && $2 =~ ^[1-9][0-9]{0,8}$ ]] || die "usage: tools/datagen.sh N POSITIONS, for example: tools/datagen.sh 1 30000000"
round=$1 positions=$2
file_size=${DATAGEN_FILE_SIZE:-100000}  # positions in each file. Only tests change it
[[ $file_size =~ ^[1-9][0-9]{0,6}$ ]] || die "DATAGEN_FILE_SIZE must be a number, not '$file_size'"

cd "$(dirname "${BASH_SOURCE[0]}")/.."
taskset -cp 0-9 $$ > /dev/null  # at most 10 cores, shared with every other job (DESIGN.md section 2)
dir=data/r$round

# Both locks are held until the script and everything it started have ended. So if the script is killed and its programs
# go on, the next run is refused instead of working on the same files.
exec 9>> /tmp/chess_bro.lock || die "cannot open /tmp/chess_bro.lock"
flock -n -s 9 || die "refused: a match or a speed measurement holds /tmp/chess_bro.lock. Try again later"
lock_round() {
  exec 8< "$dir" || die "cannot open $dir"
  flock -n 8 || die "another run is busy with $dir, or its programs still are"
}

if [[ -e $dir ]]; then
  lock_round
  [[ -r $dir/round.txt && $(< "$dir/round.txt") =~ ^commit\ ([0-9a-f]{40})$'\n'positions\ ([0-9]+)$'\n'file-size\ ([0-9]+)$ ]] ||
    die "$dir has no valid round.txt, so it was never finished being set up. Look at it, delete it, and start again"
  commit=${BASH_REMATCH[1]} file_size=${BASH_REMATCH[3]}
  [[ ${BASH_REMATCH[2]} == "$positions" ]] || die "$dir was started with ${BASH_REMATCH[2]} positions, not $positions"
  [[ -x $dir/chess_bro ]] || die "$dir/chess_bro is missing"
fi
files=$(((positions + file_size - 1) / file_size))
[[ $files -le 1000 ]] || die "at most 1000 files of $file_size positions"

if [[ ! -e $dir ]]; then
  changes=$(git status --porcelain) || die "cannot read the Git state"
  [[ -z $changes ]] || die "there are uncommitted changes, so no commit would say how this data was made"
  commit=$(git rev-parse HEAD) || die "cannot read the commit"
  echo "Building ${commit:0:7}"
  { cmake --preset release && cmake --build build/release --clean-first --target chess_bro; } > /dev/null || die "commit $commit does not build"
  mkdir -p data
  mkdir "$dir" || die "cannot make $dir"
  lock_round
  # The round keeps its own program, so a later build cannot change it. round.txt is last: without it the round is not
  # ready.
  cp build/release/chess_bro "$dir/chess_bro" && sync "$dir/chess_bro" || die "cannot copy the program"
  printf 'commit %s\npositions %s\nfile-size %s\n' "$commit" "$positions" "$file_size" > "$dir/round.txt" && sync "$dir/round.txt" || die "cannot write $dir/round.txt"
fi

all=() missing=()
for ((i = 0; i < files; i++)); do
  name=$(printf %03d "$i")
  all+=("$name")
  [[ -e $dir/$name.txt ]] || missing+=("$name")
done
if [[ ${#missing[@]} -eq 0 ]]; then
  echo "Round $round is complete already: $files files in $dir"
  exit 0
fi
rm -f "$dir"/[0-9][0-9][0-9].part

# 255 tells xargs to start no more files. Those that are running are finished first.
make_file() {
  local file=$dir/$1
  "$dir/chess_bro" datagen out "$file.part" seed $((1000 * round + 10#$1)) positions "$file_size" > "$file.log" 2>&1 || {
    echo "datagen.sh: $file failed with exit code $?: $(tail -n 1 "$file.log")" >&2
    return 255
  }
  # First to the disk: after a power cut, a complete name must mean complete contents. One at a time, for the count.
  sync "$file.part" "$file.log" && flock 7 && mv "$file.part" "$file.txt" || return 255
  echo "$(date '+%F %T') $1.txt is complete, $(ls "$dir" | grep -c '^[0-9]*\.txt$') of $files files"
}
export -f make_file
export dir round file_size files

# In a group of their own, so that all of them can be killed. KILL, as it also ends programs that are frozen.
group=''
trap '[[ -z $group ]] || kill -KILL -- "-$group" 2> /dev/null || true' EXIT
trap 'exit 130' INT TERM HUP
echo "Round $round, commit ${commit:0:7}: making ${#missing[@]} of $files files"
begin=$SECONDS
setsid xargs -P 10 -n 1 bash -c 'make_file "$1" 7< "$dir/chess_bro"' _ <<< "${missing[*]}" &
group=$!
status=0
wait "$group" || status=$?
group=''
if [[ $status -ne 0 ]]; then
  echo "datagen.sh: stopped after an error. Run it again to continue" >&2
  exit 1
fi
seconds=$((SECONDS - begin))

# Adds up the last log lines of these files: "Finished: G games, P positions. White won W, drew D, lost L"
add_up() { (cd "$dir" && sed -n 's/^Finished: //p' "${@/%/.log}" | awk '{ g += $1; p += $3; w += $7; d += $9; l += $11 } END { printf "%d %d %d %d %d\n", g, p, w, d, l }'); }
read -r _ made _ < <(add_up "${missing[@]}")
read -r games total won drew lost < <(add_up "${all[@]}")
echo "Round $round is complete: $games games, $total positions. White won $won, drew $drew, lost $lost"
echo "This run: $made positions in $seconds seconds, $((made * 3600 / (seconds > 0 ? seconds : 1))) per hour"
