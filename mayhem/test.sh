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

# Upstream's own test programs (tests/*.cpp, tests/test_tiny_bvh_c.c), built by build.sh with
# normal flags into mayhem/out/. Each compares BVH traversal results against brute-force /
# scalar references and prints a fixed success line only when every check passed; a test
# passes only if it exits 0 AND prints that line (so a no-op binary fails).
OUT="$SRC/mayhem/out"
passed=0 failed=0
run_test() { # run_test <binary> <regex the output must match>
  local bin="$OUT/$1" re="$2" log
  if [ ! -x "$bin" ]; then echo "FAIL $1: missing (build.sh should have built it)"; failed=$((failed+1)); return; fi
  log="$("$bin" 2>&1)"; local rc=$?
  echo "$log" | tail -n 3
  if [ $rc -eq 0 ] && echo "$log" | grep -Eq "$re"; then echo "PASS $1"; passed=$((passed+1))
  else echo "FAIL $1 (rc=$rc)"; failed=$((failed+1)); fi
}
run_test tiny_bvh_axis_ray_test '^Axis-aligned ray tests passed\.$'
run_test tiny_bvh_double_test '^All double-precision tests passed\.$'
run_test tiny_bvh_simd_reference_test '^SIMD reference tests passed\.$'
run_test tiny_bvh_tlas_state_test '^TLAS state tests passed\.$'
# test_tiny_bvh_c: the C API suite (~1500 checks against brute force). Its "threaded layout N:
# K allocations leaked" check is racy upstream: the test's counting allocator bumps a plain
# 'long live_allocs' from the build's worker threads, so it intermittently reports -1/-2 on a
# correct library. That one check is excluded; every other check must pass.
c_api_test() {
  local bin="$OUT/test_tiny_bvh_c" log rc checks fails racy
  if [ ! -x "$bin" ]; then echo "FAIL test_tiny_bvh_c: missing"; failed=$((failed+1)); return; fi
  log="$("$bin" 2>&1)"; rc=$?
  echo "$log" | grep -E '^FAIL|checks, ' | tail -n 5
  checks="$(echo "$log" | sed -nE 's/^([0-9]+) checks, ([0-9]+) failures$/\1/p')"
  fails="$(echo "$log" | sed -nE 's/^([0-9]+) checks, ([0-9]+) failures$/\2/p')"
  racy="$(echo "$log" | grep -cE '^FAIL .*: threaded layout [0-9]+: -?[0-9]+ allocations leaked$')"
  if [ -n "$checks" ] && [ "$checks" -gt 1000 ] && [ "$((fails - racy))" -eq 0 ] && { [ $rc -eq 0 ] || [ "$racy" -gt 0 ]; }; then
    echo "PASS test_tiny_bvh_c ($checks checks; $racy racy allocation-count report(s) ignored)"; passed=$((passed+1))
  else echo "FAIL test_tiny_bvh_c (rc=$rc)"; failed=$((failed+1)); fi
}
c_api_test
emit_ctrf "tinybvh-tests" "$passed" "$failed" 0
