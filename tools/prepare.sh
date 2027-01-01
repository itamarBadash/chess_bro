#!/usr/bin/env bash
# Turns the complete round N into data/rN/shuffled.data, for training: converts, joins, shuffles and checks it.
# Exits 0 if that worked, 1 if the data is bad or a step failed, 2 if it could not start.
# It takes the shared lock itself, so do not call it through flock.
set -euo pipefail

die() { echo "prepare.sh: $*" >&2; exit 2; }
fail() { echo "prepare.sh: $*" >&2; exit 1; }

[[ $# -eq 1 && $1 =~ ^(0|[1-9][0-9]{0,5})$ ]] || die "usage: tools/prepare.sh N, for example: tools/prepare.sh 1"
cd "$(dirname "${BASH_SOURCE[0]}")/.."
taskset -cp 0-9 $$ > /dev/null  # at most 10 cores, shared with every other job (DESIGN.md section 2)
command -v bullet-utils > /dev/null || die "bullet-utils is not on the PATH"
cd "data/r$1" || die "there is no round $1"

# Held until the script and everything it started have ended.
exec 9>> /tmp/chess_bro.lock || die "cannot open /tmp/chess_bro.lock"
flock -n -s 9 || die "refused: a match or a speed measurement holds /tmp/chess_bro.lock. Try again later"
exec 8< . || die "cannot open $PWD"
flock -n 8 || die "datagen.sh or prepare.sh is busy with $PWD"

[[ ! -e shuffled.data ]] || die "$PWD/shuffled.data exists already"
[[ -r round.txt && $(< round.txt) =~ $'\n'positions\ ([0-9]+)$'\n'file-size\ ([0-9]+)$ ]] || die "$PWD has no valid round.txt"
files=$(((BASH_REMATCH[1] + BASH_REMATCH[2] - 1) / BASH_REMATCH[2]))
names=()
for ((i = 0; i < files; i++)); do
  name=$(printf %03d "$i")
  [[ -e $name.txt ]] || die "round $1 is not complete: $name.txt is missing. Run tools/datagen.sh again"
  names+=("$name")
done

cleanup() { rm -rf -- [0-9][0-9][0-9].data all.data shuffled.part shuffled.part.tmp; }
cleanup  # from a run that was killed
trap cleanup EXIT
trap 'exit 130' INT TERM HUP

# bullet-utils reports success even if it left out lines, or could not write everything.
convert() {
  local output lines size
  output=$(bullet-utils convert --from text --input "$1.txt" --output "$1.data" 2>&1) && [[ $output != *"error parsing"* ]] || {
    echo "prepare.sh: $1.txt does not convert: $(grep -m 1 -i error <<< "$output")" >&2
    return 255  # tells xargs to stop
  }
  lines=$(wc -l < "$1.txt") size=$(stat -c %s "$1.data")
  [[ $size -eq $((32 * lines)) ]] || {
    echo "prepare.sh: $1.txt has $lines lines, but $1.data has $size bytes instead of 32 for each" >&2
    return 255
  }
}
export -f convert
echo "Converting $files files"
xargs -P 10 -n 1 bash -c 'convert "$1"' _ <<< "${names[*]}" || fail "converting failed"

echo "Shuffling"
cat "${names[@]/%/.data}" > all.data || fail "joining failed"
bullet-utils shuffle --input all.data --output shuffled.part --mem-used-mb 8192 > /dev/null || fail "shuffling failed"
size=$(stat -c %s all.data)
[[ $(stat -c %s shuffled.part) -eq $size ]] || fail "shuffling changed the size"

echo "Checking"
report=$(bullet-utils validate --input shuffled.part) || fail "validate failed"
if ! grep -qxF "No invalid positions!" <<< "$report"; then
  echo "$report" >&2
  fail "there are invalid positions"
fi
sync shuffled.part
mv shuffled.part shuffled.data
echo "$PWD/shuffled.data: $((size / 32)) positions"
echo "For the side to move: $(grep '^Wins: ' <<< "$report")"
