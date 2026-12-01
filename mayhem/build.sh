#!/usr/bin/env bash
#
# mayhem/build.sh — build this repo's fuzz harness(es). EDIT per repo.
#
# Runs inside the commit image (mayhem/Dockerfile) as `mayhem` in /mayhem. The base image
# (ghcr.io/savantenvs/base) already exports the build contract — use these, don't redefine:
#   CC, CXX             stock clang / clang++
#   LIB_FUZZING_ENGINE  -fsanitize=fuzzer   (link into each harness that has a LLVMFuzzer entry)
#   SANITIZER_FLAGS     -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
#                       (ASan + UBSan, both set to HALT — so Mayhem catches memory AND UB defects)
#   DEBUG_FLAGS         -g -gdwarf-3   (DWARF debug info — always on for fuzz/standalone builds,
#                       independent of the sanitizer off-switch; DWARF version must be < 4)
#   RUST_DEBUG_FLAGS    -C debuginfo=2 -C force-frame-pointers=yes -C llvm-args=-gdwarf-3
#                       (thread through RUSTFLAGS on every cargo-fuzz build)
#   GO_DEBUG_FLAGS      -gcflags=all=-N -l
#                       (thread through go build / go-fuzz-build so the linked ELF keeps symbols)
#   SRC                 /mayhem (the repo source)
#
# Contract: build EVERYTHING here — one runnable binary per fuzz harness, AND the project's test
# suite (so mayhem/test.sh only has to RUN it, never compile). Keep it ADDITIVE (build upstream as
# upstream documents; don't edit upstream files). IMPORTANT: build the PROJECT ITSELF with
# $SANITIZER_FLAGS and $DEBUG_FLAGS (not just the harness) so the fuzzed code is instrumented
# AND carries DWARF < 4 symbols — otherwise ASan/UBSan only see the harness, not the library
# you're trying to find bugs in, and backtraces won't resolve project source lines. Build the TEST
# suite with the project's NORMAL flags (a clean, independent build) so test.sh stays an honest
# functional oracle and won't false-fail on benign UB. Leave the test binary/runner where test.sh
# expects it.
set -euo pipefail

# clang rejects SOURCE_DATE_EPOCH='' (empty) — it must be unset or a valid integer.
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

# Build knobs come from the ENVIRONMENT (overridable), with sane defaults — no if-statements,
# just parameter-expansion fallbacks. Default sanitizers are the base's ASan+UBSan (halting); override
# per build via the Dockerfile's `--build-arg SANITIZER_FLAGS="..."`.
# NB: SANITIZER_FLAGS uses `=` (no colon) on purpose — `=` only fills when the var is UNSET, so an
# explicit EMPTY value (`--build-arg SANITIZER_FLAGS=`) is honored and builds with NO sanitizers
# (useful when you want the program's natural crash / full backtrace, not an ASan report). The other
# knobs use `:=` (default on empty too). MAYHEM_JOBS sets build parallelism (falls back to nproc).
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
# DEBUG_FLAGS carries DWARF debug info INDEPENDENTLY of the sanitizer off-switch (so an empty
# SANITIZER_FLAGS still yields DWARF symbols). DWARF MUST be < 4 (Mayhem triage can't read >=4); clang-19's
# plain `-g` emits DWARF-5, so `-gdwarf-3` is explicit. Apply $DEBUG_FLAGS to the fuzz/harness/standalone
# builds (NOT the test/oracle build). Rust/Go carry the same intent via their language flags below.
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${RUST_DEBUG_FLAGS:=-C debuginfo=2 -C force-frame-pointers=yes -C llvm-args=-gdwarf-3}"
: "${GO_DEBUG_FLAGS:=-gcflags=all=-N -l}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
# COVERAGE_FLAGS: empty by default → no effect on the normal oracle build. Set it via the Dockerfile's
# `--build-arg COVERAGE_FLAGS="-fprofile-instr-generate -fcoverage-mapping"` to instrument the TEST
# build for source-coverage measurement (how much of the project the test suite actually exercises —
# a quality signal for the oracle; complements the anti-reward-hack sabotage check). APPEND it to the
# test build's compile+link flags in step 3 (NOT the fuzz build); after `test.sh` runs, merge with
# `llvm-profdata` and report with `llvm-cov`. Empty value is honored (`=`, not `:=`).
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS RUST_DEBUG_FLAGS GO_DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"

# tinybvh is header-only C++20 (tiny_bvh.h + tiny_bvh_base.h + SIMD headers). The library's
# implementation is compiled ONCE (tinybvh_impl.cpp defines TINYBVH_IMPLEMENTATION; the header
# explicitly instantiates every layout there) with the sanitizer + coverage flags, and linked
# into every harness. The C API (tiny_bvh_c.cpp) embeds its own hidden copy of TinyBVH, so it is
# a second sanitized object, used by fuzz_c_api.
#
# All outputs are written to out/ (gitignored via mayhem/.gitignore) and the final binaries to
# /mayhem/<target>; everything is rebuilt from scratch on every run (idempotent, offline).
OUT="$SRC/mayhem/out"
mkdir -p "$OUT"
# The libFuzzer targets are built with AVX2/FMA on purpose: tinybvh selects its SIMD code from
# __AVX2__/__SSE4_2__ at compile time, and only an AVX2 build compiles BuildAVX, the BVH8/CWBVH AVX
# paths and tinybvh_store8, which are the most bug-prone builders. This needs an AVX2 host (Mayhem's
# libFuzzer workers have it); fuzz_scene below is built for baseline x86-64 and covers the scalar paths.
ARCH_FLAGS="-mavx2 -mfma"
FUZZ_CXXFLAGS="-std=c++20 -O1 $ARCH_FLAGS $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link -I$SRC -I$SRC/mayhem/harnesses -pthread"
FUZZ_CFLAGS="-O1 $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link -I$SRC -pthread"

pids=()
$CXX $FUZZ_CXXFLAGS -c "$SRC/mayhem/harnesses/tinybvh_impl.cpp" -o "$OUT/tinybvh_impl.o" & pids+=($!)
$CXX $FUZZ_CXXFLAGS -c "$SRC/tiny_bvh_c.cpp" -o "$OUT/tiny_bvh_c.o" & pids+=($!)
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$OUT/lsan_off.o" & pids+=($!)
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/standalone_main.o" & pids+=($!)
# tiny_scene.h scene loader (glTF/OBJ): exit(1)s on bad input, so it is a file-input AFL target
# (its own reproducer; no -standalone). Built for baseline x86-64 (no $ARCH_FLAGS): Mayhem's AFL
# smoke test launches it on a CPU model without AVX2, where AVX2/FMA code dies with SIGILL.
AFL_QUIET=1 afl-clang-fast++ -std=c++20 -O1 $SANITIZER_FLAGS $DEBUG_FLAGS -I"$SRC" -I"$SRC/external" \
  "$SRC/mayhem/harnesses/scene_load.cpp" "$SRC/mayhem/lsan_off.cc" -pthread -o /mayhem/fuzz_scene & pids+=($!)

# 3) The project's own test suite (tests/*.cpp, tests/test_tiny_bvh_c.c), NORMAL flags, built in
#    parallel with the sanitized objects. test.sh only runs these.
TEST_FLAGS="-O2 $ARCH_FLAGS -I$SRC -pthread $COVERAGE_FLAGS"
for t in tiny_bvh_axis_ray_test tiny_bvh_double_test tiny_bvh_simd_reference_test tiny_bvh_tlas_state_test; do
  $CXX -std=c++20 $TEST_FLAGS "$SRC/tests/$t.cpp" -o "$OUT/$t" & pids+=($!)
done
( $CXX -std=c++20 $TEST_FLAGS -c "$SRC/tiny_bvh_c.cpp" -o "$OUT/tiny_bvh_c_test.o" \
  && $CC -O2 -I"$SRC" $COVERAGE_FLAGS -c "$SRC/tests/test_tiny_bvh_c.c" -o "$OUT/test_tiny_bvh_c.o" \
  && $CXX $TEST_FLAGS "$OUT/test_tiny_bvh_c.o" "$OUT/tiny_bvh_c_test.o" -lm -o "$OUT/test_tiny_bvh_c" ) & pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done

# 2) Harnesses: each linked twice — libFuzzer binary and the run-once standalone reproducer.
link() { # link <target> <link objects...>
  local t="$1"; shift
  $CXX $FUZZ_CXXFLAGS $LIB_FUZZING_ENGINE "$OUT/$t.o" "$@" "$OUT/lsan_off.o" -lm -o "/mayhem/$t"
  $CXX $FUZZ_CXXFLAGS "$OUT/standalone_main.o" "$OUT/$t.o" "$@" "$OUT/lsan_off.o" -lm -o "/mayhem/$t-standalone"
}
pids=()
for t in fuzz_build fuzz_layouts fuzz_postprocess fuzz_load fuzz_layout_load fuzz_tlas fuzz_double; do
  ( $CXX $FUZZ_CXXFLAGS -c "$SRC/mayhem/harnesses/$t.cpp" -o "$OUT/$t.o" && link "$t" "$OUT/tinybvh_impl.o" ) & pids+=($!)
done
( $CC $FUZZ_CFLAGS -c "$SRC/mayhem/harnesses/fuzz_c_api.c" -o "$OUT/fuzz_c_api.o" && link fuzz_c_api "$OUT/tiny_bvh_c.o" ) & pids+=($!)
( $CXX $FUZZ_CXXFLAGS -I"$SRC/external" -D_FILE_OFFSET_BITS=64 -c "$SRC/mayhem/harnesses/fuzz_obj2bin.cpp" -o "$OUT/fuzz_obj2bin.o" && link fuzz_obj2bin ) & pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done
echo "build.sh: done"
