//
// Created by Erich Essmann on 06/03/2025.
//
#pragma once

#include "remez.hpp"

namespace qsp_tools {
// Declaration of the API.
auto say_hello() -> void;

// Convenient type aliases for the Remez approximation
using RemezApproximation = remez::RemezDouble;
using RemezResult = remez::ResultDouble;

#if defined(HAVE_MPPP)
// Alias for arbitrary precision Remez approximation
using RemezApproximationMP = remez::RemezMP;
using RemezResultMP = remez::ResultMP;
#endif

}  // namespace qsp_tools