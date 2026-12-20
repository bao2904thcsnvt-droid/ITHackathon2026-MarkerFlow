#pragma once

#include "constraints/constraints.hpp"
#include "core/types.hpp"
#include "geometry/piece.hpp"

#include <string>
#include <vector>

namespace nesting {

struct VerificationReport {
    bool valid = false;
    int n_sets = 0;
    double min_pair_distance = 1e9;
    double max_rigid_error = 0.0;
    double max_boundary_violation = 0.0;
    std::string error_message;
};

// Completely independent Internal Exact Verifier:
// - Rounds all output coordinates to %.10f precision before checking (identical to output JSON).
// - Verifies complete sets (every set_id has exact quantity, vertex count & input order).
// - Verifies rigid transform accuracy via centroid + complex best-fit rotation (no flip, eps=1e-6).
// - Optionally enforces RotationPolicy (e.g. discrete {0, 90, 180, 270} deg in ortho90 mode).
// - Verifies all vertices / circles lie inside [0, L] x [0, W].
// - Verifies pairwise exact Euclidean distance >= required_clearance (default 1.0 mm) using
//   raw original vertices (segment-segment intersection + exact point-in-polygon + min vertex-edge dist).
VerificationReport verify_solution_exact(const ProblemSpec& spec,
                                         const std::vector<PieceModel>& models,
                                         const Solution& sol,
                                         double required_clearance = kDefaultClearance,
                                         bool simulate_round_10 = true,
                                         const RotationPolicy* rotation_policy = nullptr);

} // namespace nesting
