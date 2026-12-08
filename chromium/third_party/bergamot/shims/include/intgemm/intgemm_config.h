// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Stands in for the file that intgemm generates with cmake. clang supports
// all of these, and intgemm picks a kernel based on the cpu at runtime.

#pragma once

#define INTGEMM_COMPILER_SUPPORTS_AVX2
#define INTGEMM_COMPILER_SUPPORTS_AVX512BW
#define INTGEMM_COMPILER_SUPPORTS_AVX512VNNI
