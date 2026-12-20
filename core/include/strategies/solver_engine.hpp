#pragma once

#include "core/types.hpp"
#include "geometry/piece.hpp"

#include <vector>

namespace nesting {

struct SolveSummary {
    Solution best_solution;
    int n_max = 0;
    double elapsed_sec = 0.0;
    double set_area = 0.0;
    bool verified = false;
    double min_pair_distance = 0.0;
    double max_rigid_error = 0.0;
};

// Top-level 4-tier anytime solver orchestrator.
SolveSummary solve_problem(const ProblemSpec& spec, const SolverConfig& cfg);

} // namespace nesting
