#!/usr/bin/env bash
# Builds and tests this folder as it is now: every check that a commit must pass.
# Exits 0 if every check passed, 1 if one failed or did not run, 2 if the checks could not start.
# It takes the shared lock itself, so do not call it through flock.
set -euo pipefail

die() { echo "check.sh: $*" >&2; exit 2; }
usage="usage: tools/check.sh [--slow] [--windows] [--bench N]"

slow='' windows='' bench=''
while [[ $# -gt 0 ]]; do
  case $1 in
    --slow) slow=1 ;;
    --windows) windows=1 ;;
    --bench)
      [[ ${2-} =~ ^[1-9][0-9]*$ ]] || die "--bench needs the expected total. $usage"
      bench=$2
      shift ;;
    *) die "unknown option '$1'. $usage" ;;
  esac
  shift
done

cd "$(dirname "${BASH_SOURCE[0]}")/.."
taskset -cp 0-9 $$ > /dev/null  # at most 10 cores, shared with every other job (DESIGN.md section 2)

# -march=x86-64-v3 needs these. Without them the programs would stop with "Illegal instruction".
flags=" $(grep -m 1 '^flags' /proc/cpuinfo | cut -d : -f 2) " || die "cannot read the CPU flags"
missing=''
for flag in cx16 lahf_lm popcnt pni ssse3 sse4_1 sse4_2 abm avx avx2 bmi1 bmi2 f16c fma movbe xsave; do
  [[ $flags == *" $flag "* ]] || missing+=" $flag"
done
[[ -z $missing ]] || die "this CPU cannot run x86-64-v3 programs, it lacks:$missing"

# Held until the script and everything it started have ended.
exec 9>> /tmp/chess_bro.lock || die "cannot open /tmp/chess_bro.lock"
flock -n -s 9 || die "refused: a match or a speed measurement holds /tmp/chess_bro.lock. Try again later"

# HEAD, the changed and new files, and when each file last changed. An edit that is undone again also shows.
snapshot() {
  git rev-parse HEAD
  git --no-optional-locks status --porcelain --untracked-files=all
  git ls-files -z --cached --others --exclude-standard | xargs -0 stat -c '%n %.Z' 2> /dev/null || true  # deleted files
}
before=$(snapshot)
commit=$(git rev-parse HEAD) || die "cannot read the commit"
changes=$(git --no-optional-locks status --porcelain --untracked-files=all) || die "cannot read the Git state"
tree="clean tree"
[[ -z $changes ]] || tree="WITH UNCOMMITTED CHANGES, so this says nothing about the commit alone"
echo "Commit $commit, $tree"
[[ -z $changes ]] || echo "$changes"

presets=(asan release tsan)
[[ -z $windows ]] || presets+=(windows)
tests=(unit-asan unit-release threads-tsan)
[[ -z $slow ]] || tests+=(slow-release)
expected=("${presets[@]/#/build-}" "${tests[@]}" bench-release)

logs=build/check
rm -rf "$logs"
mkdir -p "$logs"
declare -A result pid
unset DEBUGINFOD_URLS  # otherwise a sanitizer report waits for a download, up to a minute
trap 'kill $(jobs -p) 2> /dev/null || true' EXIT
trap 'exit 130' INT TERM HUP

# One build at a time, because each one already uses all 10 cores. Always from scratch (--clean-first): Ninja compares only
# file times, so it would miss a changed file with an old time.
for preset in "${presets[@]}"; do
  echo "Building $preset"
  if { cmake --preset "$preset" && cmake --build "build/$preset" --clean-first; } > "$logs/build-$preset.log" 2>&1; then
    result[build-$preset]=pass
  else
    result[build-$preset]="fail: does not build"
  fi
done

# The tests run side by side: at most five programs, with few threads each. A program that ignores being stopped is
# killed 2 seconds later (-k 2), so that it does not keep the lock.
start() {
  local name=$1 preset=${1#*-}
  shift
  if [[ ${result[build-$preset]} == pass ]]; then
    timeout -k 2 20m "build/$preset/$@" > "$logs/$name.log" 2>&1 &
    pid[$name]=$!
  else
    result[$name]="fail: not run, because $preset does not build"
  fi
}
echo "Testing"
start unit-asan tests --test-suite-exclude=slow
start unit-release tests --test-suite-exclude=slow
start threads-tsan tests --test-suite=threads
[[ -z $slow ]] || start slow-release tests --test-suite=slow
start bench-release chess_bro bench

for name in "${!pid[@]}"; do
  status=0
  wait "${pid[$name]}" || status=$?
  log=$logs/$name.log
  # doctest exits 0 when no test matches, so its count must be there and must not be 0.
  cases=$(sed -n 's/^\[doctest\] test cases: *\([1-9][0-9]*\) .*/\1/p' "$log")
  total=$(sed -n 's/^Bench: \([1-9][0-9]*\)$/\1/p' "$log")
  if [[ $status -eq 124 || $status -eq 137 ]]; then result[$name]="fail: stopped or killed, exit code $status (124: ran for 20 minutes)"
  elif [[ $status -ne 0 ]]; then result[$name]="fail: exit code $status"
  elif [[ $name != bench-release && -z $cases ]]; then result[$name]="fail: no test ran"
  elif [[ $name != bench-release ]]; then result[$name]="pass: $cases test cases"
  elif [[ -z $total ]]; then result[$name]="fail: no total"
  elif [[ -n $bench && $total != "$bench" ]]; then result[$name]="fail: total $total, expected $bench"
  else result[$name]="pass: total $total"
  fi
done

passed=0 failed=()
echo
for name in "${expected[@]}"; do
  line=${result[$name]:-fail: did not run}
  printf '%-14s %s\n' "$name" "$line"
  if [[ $line == pass* ]]; then
    passed=$((passed + 1))
  elif [[ -e $logs/$name.log ]]; then
    failed+=("$name")
  fi
done
for name in "${failed[@]}"; do
  echo
  echo "--- end of $logs/$name.log"
  tail -n 60 "$logs/$name.log"
done

echo
summary="$passed of ${#expected[@]} checks passed. Commit ${commit:0:7}, $tree"
if [[ $(snapshot) != "$before" ]]; then
  echo "FAIL: the commit or the files changed during the run, so this result belongs to neither state. $passed of ${#expected[@]} checks passed"
  exit 1
fi
if [[ $passed -ne ${#expected[@]} ]]; then
  echo "FAIL: $summary"
  exit 1
fi
echo "PASS: $summary"
