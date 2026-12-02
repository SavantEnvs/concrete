// mayhem/ test shim: upstream's tests/tests_tools/assert.h pulls in the
// LLVM + DFRuntime headers for its ASSERT_LLVM_ERROR/ASSERT_EXPECTED helpers.
// The CRT unit test (tests/unit_tests/concretelang/ClientLib/CRT.cpp) uses
// none of them, only gtest, so build.sh puts this directory first on the
// include path to build that upstream test without an LLVM/MLIR build.
#pragma once
#include <gtest/gtest.h>
