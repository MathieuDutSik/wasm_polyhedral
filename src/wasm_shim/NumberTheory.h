// Copyright (C) 2026 Mathieu Dutour Sikiric <mathieu.dutour@gmail.com>
//
// WASM replacement of basic_common_cpp's NumberTheory.h, which includes the
// GMP arithmetic (gmpxx.h is not in the Emscripten sysroot). This directory
// comes first in the include path of build_nonlinear.sh, so the headers of
// Nonlinear_matrix_computation that include "NumberTheory.h" get the
// header-only boost arithmetic instead.
#ifndef SRC_NUMBER_NUMBERTHEORY_H_
#define SRC_NUMBER_NUMBERTHEORY_H_

#include "NumberTheoryBoostCppInt.h"
#include "NumberTheoryCommon.h"

// L1Spec_Basic.h names mpq_class as the exact field of its floating point
// linear programs; the boost rational plays that role here.
using mpq_class = boost::multiprecision::cpp_rational;

#endif  // SRC_NUMBER_NUMBERTHEORY_H_
