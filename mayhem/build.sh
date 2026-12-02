#!/usr/bin/env bash
# mayhem/build.sh — builds the concrete protocol deserializer fuzz targets (+ standalone
# reproducers) and the upstream CRT unit test. Runs as `mayhem` in /mayhem; re-runnable and
# offline (every dependency is a Debian package installed by mayhem/Dockerfile).
#
# Scope: the fuzzed code is compilers/concrete-compiler/compiler/lib/Common/{Values,Protocol}.cpp
# plus the header-only Message<T> (de)serialisers in include/concretelang/Common/Protocol.h and the
# C++ code capnp generates from tools/concrete-protocol/src/concrete-protocol.capnp. This is the
# same compile upstream's ConcretelangCommon does (-fexceptions -fsized-deallocation -fno-rtti),
# without the LLVM/MLIR + Rust (concrete-cpu) build the rest of the compiler needs.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"

cd "$SRC"
COMP="$SRC/compilers/concrete-compiler/compiler"
PROTO_DIR="$SRC/tools/concrete-protocol/src"
OUT="$SRC/mayhem/build"          # gitignored (mayhem/.gitignore)
GEN="$OUT/gen"
OBJ="$OUT/obj"
mkdir -p "$GEN" "$OBJ"

# 0) The Rust side the C++ client/keyset code calls into (concrete-cpu, noise model, optimizer):
#    upstream's rust_deps_bundle staticlib, built exactly as compiler/CMakeLists.txt +
#    Makefile do (cargo --release, Makefile's RUSTFLAGS), uninstrumented like any dependency.
#    Crates come from $CARGO_HOME, pre-fetched by mayhem/Dockerfile (`cargo fetch --locked`).
#    The bundle's std objects carry DWARF 4, so the copy we link has its debug info stripped
#    (DWARF <= 3 rule for the harness binaries); the Rust code is not the fuzzed code.
RUST_TARGET="$OUT/cargo-target"
RUSTFLAGS="-Ctarget-feature=+aes,+sse2,+avx,+avx2" CARGO_TARGET_DIR="$RUST_TARGET" \
  cargo build --release --locked --manifest-path "$SRC/tools/rust_deps_bundle/Cargo.toml"
llvm-objcopy-19 --strip-debug "$RUST_TARGET/release/librust_deps_bundle.a" "$OUT/librust_deps_bundle.a"

# 1) Generate the protocol C++ code, as tools/concrete-protocol/CMakeLists.txt does.
capnp compile -oc++:"$GEN" --src-prefix="$PROTO_DIR" "$PROTO_DIR/concrete-protocol.capnp"

# 2) Sanitized, coverage-instrumented project objects.
COMMON_CXXFLAGS=(-std=c++17 -fexceptions -fsized-deallocation -fno-rtti
  -I"$COMP/include" -I"$GEN" -I/usr/lib/llvm-19/include
  -I"$SRC/backends/concrete-cpu/implementation/include"
  -I"$SRC/backends/concrete-cpu/noise-model/include"
  -I"$SRC/compilers/concrete-optimizer/concrete-optimizer-cpp/src/cpp"
  -I"$SRC/tools/parameter-curves/concrete-security-curves-cpp/include"
  -DLLVM_DISABLE_ABI_BREAKING_CHECKS_ENFORCING=1)  # header-only LLVM use: no libLLVMSupport
FUZZ_CXXFLAGS=(${SANITIZER_FLAGS} ${DEBUG_FLAGS} -O1 -fsanitize=fuzzer-no-link "${COMMON_CXXFLAGS[@]}")
srcs=("$GEN/concrete-protocol.capnp.c++")
for f in Protocol Values CRT Csprng Keys Keysets Transformers Security; do srcs+=("$COMP/lib/Common/$f.cpp"); done
srcs+=("$COMP/lib/ClientLib/ClientLib.cpp")
objs=()
pids=()
for s in "${srcs[@]}"; do
  o="$OBJ/$(basename "$s").o"
  objs+=("$o")
  $CXX "${FUZZ_CXXFLAGS[@]}" -x c++ -c "$s" -o "$o" & pids+=($!)
done
$CXX ${SANITIZER_FLAGS} ${DEBUG_FLAGS} -c "$SRC/mayhem/lsan_off.cc" -o "$OBJ/lsan_off.o" & pids+=($!)
$CC ${SANITIZER_FLAGS} ${DEBUG_FLAGS} -c "$STANDALONE_FUZZ_MAIN" -o "$OBJ/standalone_main.o" & pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done

# Static LLVMSupport (llvm-19-dev) for the llvm::sys / raw_ostream calls in Keysets.cpp/Csprng.cpp.
LIBS=("$OUT/librust_deps_bundle.a" -lcapnp-json -lcapnp -lkj
  -L/usr/lib/llvm-19/lib -lLLVMSupport -lLLVMDemangle -lz -lzstd -ltinfo -ldl -lm -pthread)

# 3) Harnesses: libFuzzer binary + standalone reproducer each.
for h in transport_value_binary transport_value_json server_keyset client_keyset program_info_json; do
  $CXX "${FUZZ_CXXFLAGS[@]}" -c "$SRC/mayhem/harnesses/fuzz_$h.cpp" -o "$OBJ/fuzz_$h.o"
  $CXX ${SANITIZER_FLAGS} ${DEBUG_FLAGS} $LIB_FUZZING_ENGINE "$OBJ/fuzz_$h.o" "${objs[@]}" \
    "$OBJ/lsan_off.o" "${LIBS[@]}" -o "$OUT/fuzz_$h"
  $CXX ${SANITIZER_FLAGS} ${DEBUG_FLAGS} "$OBJ/standalone_main.o" "$OBJ/fuzz_$h.o" "${objs[@]}" \
    "$OBJ/lsan_off.o" "${LIBS[@]}" -o "$OUT/fuzz_$h-standalone"
done

# 4) Upstream's CRT unit test (tests/unit_tests/concretelang/ClientLib/CRT.cpp) with NORMAL flags.
#    mayhem/test_shim provides a gtest-only tests_tools/assert.h (see that file).
$CXX -std=c++17 -O1 $COVERAGE_FLAGS -I"$SRC/mayhem/test_shim" -I"$COMP/include" \
  "$COMP/tests/unit_tests/concretelang/ClientLib/CRT.cpp" "$COMP/lib/Common/CRT.cpp" \
  -lgtest -lgtest_main -pthread -o "$OUT/crt_unit_tests"

echo "build.sh: built $(ls "$OUT"/fuzz_* "$OUT"/crt_unit_tests | wc -l) binaries in $OUT"
