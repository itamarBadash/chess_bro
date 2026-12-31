#!/usr/bin/env bash
# Mutation run for one part: mutates only include/PART.h and src/PART.cpp, runs only the suite PART.
# Exits 0 if every mutant was killed, 1 if some survived, 2 if the run could not be done.
set -euo pipefail

die() { echo "mutate.sh: $*" >&2; exit 2; }

[[ $# -eq 1 && $1 =~ ^[a-z]+$ ]] || die "usage: tools/mutate.sh PART, for example: tools/mutate.sh attacks"
part=$1
taskset -cp 0-9 $$ > /dev/null  # at most 10 cores, shared with every other job (DESIGN.md section 2)
cd "$(dirname "${BASH_SOURCE[0]}")/.."

[[ -e include/$part.h || -e src/$part.cpp ]] || die "unknown part '$part': no include/$part.h or src/$part.cpp"
grep -qsF "TEST_SUITE_BEGIN(\"$part\")" tests/*.cpp || die "no test suite '$part' in tests/"

[[ -r mull.yml ]] || die "cannot read mull.yml"

# Mull picks the files while compiling, so it needs its own config and a clean build.
cmake --preset mull || die "configuring failed"
export MULL_CONFIG=$PWD/build/mull/mull.yml
sed -e "s#^  - src/\.\*\$#  - /src/$part\\\\.cpp\$#" \
    -e "s#^  - include/\.\*\$#  - /include/$part\\\\.h\$#" mull.yml > "$MULL_CONFIG"
grep -qF "/src/$part\\.cpp" "$MULL_CONFIG" || die "mull.yml has no 'src/.*' line to replace"
grep -qF "/include/$part\\.h" "$MULL_CONFIG" || die "mull.yml has no 'include/.*' line to replace"
cmake --build build/mull --clean-first --target tests || die "build failed"

# --no-cache: otherwise a mutant killed once counts as killed even after its test is gone.
# --timeout: for one run of the suite, in ms. The suite `search` takes 21 seconds, and Mull allows 3.
status=0
mull-runner-21 --no-cache --timeout 60000 build/mull/tests -- --test-suite="$part" 2>&1 | tee build/mull/mutate.log || status=$?
grep -q "Mutation score: [0-9]" build/mull/mutate.log || die "no result, see the output above"
exit "$status"
