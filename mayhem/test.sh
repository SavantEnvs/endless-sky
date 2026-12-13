#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. EDIT per repo. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# 1) Upstream's Catch2 unit suite (DataFile/DataNode/DataWriter, ConditionSet, conditions, Format,
# WeightedList, Ship, ...), built by build.sh with normal flags. Counts come from Catch2's console summary,
# so a neutered runner (no output) reports 0 passes and fails.
RUNNER="$(find "$SRC/build/tests" -type f -name endless-sky-tests -perm -u+x | head -n1)"
if [ -z "$RUNNER" ]; then
  echo "endless-sky-tests missing: mayhem/build.sh did not build the unit tests" >&2
  emit_ctrf catch2 0 1 0
  exit 1
fi
# The console reporter (Catch2's XML/JUnit reporters break the suite's own stderr capture).
LOG="$(mktemp)"
(cd "$SRC" && "$RUNNER") >"$LOG" 2>&1 || true
tail -n 5 "$LOG"
passed=0 failed=0 skipped=0
if line="$(grep -E '^All tests passed \(.* in [0-9]+ test case' "$LOG")"; then
  passed="$(sed -E 's/.* in ([0-9]+) test case.*/\1/' <<<"$line")"
elif line="$(grep -E '^test cases:' "$LOG")"; then
  passed="$(grep -oE '[0-9]+ passed' <<<"$line" | grep -oE '[0-9]+' || echo 0)"
  failed="$(grep -oE '[0-9]+ failed' <<<"$line" | grep -oE '[0-9]+' || echo 0)"
  skipped="$(grep -oE '[0-9]+ skipped' <<<"$line" | grep -oE '[0-9]+' || echo 0)"
fi
rm -f "$LOG"
: "${passed:=0}" "${failed:=0}" "${skipped:=0}"
# The suite has ~100 test cases; an empty or truncated run is a failure.
if [ "$passed" -lt 50 ]; then failed=$(( failed + 1 )); fi

# Upstream's integration tests, as upstream CI runs them (`ctest --preset linux-ci`, which excludes only
# the `benchmark` and `integration-debug` labels): each runs the game headless as
# `endless-sky --test <name>` on a fresh copy of tests/integration/config and fails on any failed
# assertion in the test's script. build.sh registered them via the IntegrationTests target. These are
# the tests upstream marks `status active` (`endless-sky --tests` lists only those); its `partial` and
# `broken` tests are left out by upstream itself. Run serially, as upstream CI does:
# RunIntegrationTest.cmake stages every test's config through the same integration_configs/config path,
# so parallel tests (-j) clobber each other's copy and fail spuriously.
CTEST_LOG="$(mktemp)"
ctest --test-dir "$SRC/build/tests" -L '^integration$' --output-on-failure >"$CTEST_LOG" 2>&1 || true
grep -E '^(The following tests FAILED|[[:space:]]+[0-9]+ - |[0-9]+% tests passed)' "$CTEST_LOG" || true
it_total=0 it_failed=0
if line="$(grep -E '^[0-9]+% tests passed, [0-9]+ tests? failed out of [0-9]+' "$CTEST_LOG")"; then
  it_failed="$(sed -E 's/.*passed, ([0-9]+) tests? failed.*/\1/' <<<"$line")"
  it_total="$(sed -E 's/.* out of ([0-9]+).*/\1/' <<<"$line")"
fi
rm -f "$CTEST_LOG"
it_passed=$(( it_total - it_failed ))
passed=$(( passed + it_passed )); failed=$(( failed + it_failed ))
# Upstream has ~70 integration tests; none registered (or none run) is a failure.
if [ "$it_passed" -lt 40 ]; then echo "only $it_passed integration tests passed" >&2; failed=$(( failed + 1 )); fi

# Upstream CI's data parse checks (`endless-sky -p` and `endless-sky -p --config tests/integration/config`):
# load every data file, reference-check the universe (or the latest save), and print the verdict. Each
# runs on a scratch copy of its config dir so nothing is written into the tree or $HOME.
GAME="$(find "$SRC/build/tests" -type f -name endless-sky -perm -u+x | head -n1)"
parse_check() { # <label> <config dir to copy, or empty>
  local cfg out rc
  cfg="$(mktemp -d)"
  if [ -n "$2" ]; then cp -a "$2/." "$cfg/"; fi
  out="$(cd "$SRC" && "$GAME" -p --config "$cfg" --resources "$SRC" 2>&1)"; rc=$?
  rm -rf "$cfg"
  echo "parse $1: $(grep -E '^Parse completed' <<<"$out" || echo 'no verdict') (exit $rc)"
  if [ "$rc" -eq 0 ] && grep -qx 'Parse completed with no error(s).' <<<"$out"; then
    passed=$(( passed + 1 ))
  else
    tail -n 20 <<<"$out" >&2; failed=$(( failed + 1 ))
  fi
}
if [ -z "$GAME" ]; then
  echo "endless-sky missing: mayhem/build.sh did not build the game binary" >&2
  failed=$(( failed + 2 ))
else
  parse_check data ""
  parse_check integration-config "$SRC/tests/integration/config"
fi

emit_ctrf catch2+ctest "$passed" "$failed" "$skipped"
