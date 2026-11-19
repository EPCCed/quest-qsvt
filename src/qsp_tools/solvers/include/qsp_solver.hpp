//
// Numerical QSP synthesis, optional scoped analysis, and generalized controls.
//
#pragma once

#include "detail/qsp_pipeline_graph.hpp"
#include "qsp_control_sequence.hpp"
#include "qsp_executor.hpp"

/**
 * @file qsp_solver.hpp
 * @brief Unified, evidence-bearing QSP synthesis pipeline.
 *
 * Requests own their target and policy, callers supply the executor, and one
 * statically assembled task graph returns a route-specific numerical endpoint.
 * Contractivity admission and completion stopping are mandatory. Additional
 * response analysis is explicitly selected and has its own outcome; certified
 * acceptance evaluates completed analysis without repeating numerical work.
 */
