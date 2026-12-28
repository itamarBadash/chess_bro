#!/usr/bin/env bash
# Mutation run for one part: mutates only src/PART.h and src/PART.cpp, runs only the suite PART.
# Exits 0 if every mutant was killed, 1 if some survived, 2 if the run could not be done.
set -euo pipefail

die() { echo "mutate.sh: $*" >&2; exit 2; }

[[ $# -eq 1 && $1 =~ ^[a-z]+$ ]] || die "usage: tools/mutate.sh PART, for example: tools/mutate.sh attacks"
part=$1
cd "$(dirname "${BASH_SOURCE[0]}")/.."

[[ -e src/$part.h || -e src/$part.cpp ]] || die "unknown part '$part': no src/$part.h or src/$part.cpp"
grep -qsF "TEST_SUITE_BEGIN(\"$part\")" tests/*.cpp || die "no test suite '$part' in tests/"

# Mull picks the files while compiling, so it needs its own config and a clean build.
cmake --preset mull || die "configuring failed"
export MULL_CONFIG=$PWD/build/mull/mull.yml
sed "s#^  - src/\.\*\$#  - /src/$part\\\\.(h|cpp)\$#" mull.yml > "$MULL_CONFIG"
grep -qF "/src/$part\\." "$MULL_CONFIG" || die "mull.yml has no 'src/.*' line to replace"
cmake --build build/mull --clean-first --target tests || die "build failed"

# Run from the build folder, because the tests write default.profraw into the current one.
cd build/mull
# --include-not-covered: otherwise Mull leaves out code that no test runs, and still says 100%.
# --no-cache: otherwise a mutant killed once counts as killed even after its test is gone.
status=0
mull-runner-21 --no-cache --include-not-covered tests -- --test-suite="$part" 2>&1 | tee mutate.log || status=$?
grep -q "Mutation score: [0-9]" mutate.log || die "no result: a test fails, or mull.yml leaves out all of '$part'"
exit "$status"
