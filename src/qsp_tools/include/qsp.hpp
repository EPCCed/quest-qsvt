//
// Created by Erich Essmann on 06/03/2025.
//
#pragma once

#include "remez.hpp"

/**
 * @brief Namespace for Quantum Signal Processing (QSP) related tools and functionality
 * 
 * This namespace contains utilities for working with QSP algorithms,
 * including polynomial approximation tools and QSP-specific operations.
 */
namespace qsp_tools {

/**
 * @brief Simple greeting function to test QSP tools integration
 * @return void
 */
auto say_hello() -> void;

/**
 * @brief Type alias for the standard double-precision Remez approximation algorithm implementation
 * 
 * Used for finding minimax polynomial approximations of functions using double precision.
 */
using RemezApproximation = remez::RemezDouble;

/**
 * @brief Type alias for the result of a Remez polynomial approximation with double precision
 * 
 * Contains the approximation coefficients, error information, and utility methods.
 */
using RemezResult = remez::ResultDouble;

#if defined(HAVE_MPPP)
/**
 * @brief Type alias for arbitrary precision Remez approximation algorithm implementation
 * 
 * Available only when the MPPP library is included, allowing for higher precision calculations.
 */
using RemezApproximationMP = remez::RemezMP;

/**
 * @brief Type alias for the result of a Remez polynomial approximation with arbitrary precision
 * 
 * Contains the approximation coefficients, error information, and utility methods.
 * Available only when the MPPP library is included.
 */
using RemezResultMP = remez::ResultMP;
#endif

}  // namespace qsp_tools