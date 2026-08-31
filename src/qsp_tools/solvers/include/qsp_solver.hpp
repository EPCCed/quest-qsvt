//
// Unified certified QSP pipeline and exact generalized controls.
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
 * statically assembled task graph returns the selected certified endpoint.
 */
