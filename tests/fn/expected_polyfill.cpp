// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

// Reuse the pfn tests for fn::expected. Tests specific to copack, graded
// operations and pack are in fn/expected.cpp.

#include <fn/expected.hpp>

#define PFN_TEST_SUBJECT fn
#define PFN_TEST_NESTED
#include "pfn/expected.cpp"
