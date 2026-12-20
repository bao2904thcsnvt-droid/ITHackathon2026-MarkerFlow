#pragma once

#include "constraints/constraints.hpp"
#include "core/timer.hpp"
#include "core/types.hpp"
#include "geometry/piece.hpp"

#include <functional>
#include <vector>

namespace nesting::strategies {

struct OverflowSeed {
    int n_sets = 0;
    double used_length = 0.0;
    std::vector<PlacedItem> items;
};

struct BlockTilingResult {
    Solution best_solution;
    std::vector<OverflowSeed> overflow_seeds; // Feasible layouts of n > best_n slightly exceeding L for Tier 3!
};

using SolutionCallback = std::function<void(const Solution&, const std::string& stage)>;

// Instant (< 15 ms) exact interlocking tiling of a single k-set block (direct & 180-deg alternating)
// used right after Tier 1A strip-probe to guarantee an immediate ~75%+ anytime solution in < 0.15s!
Solution quick_interlock_tile_block(const ProblemSpec& spec,
                                    const std::vector<PieceModel>& models,
                                    const ConstraintContext& ctx,
                                    int k_sets,
                                    const std::vector<PlacedItem>& block_items,
                                    int n_max,
                                    const SolveTimer& timer);

// Tier 2: Periodic Interlocking Block Nesting.
// Packs compact k-set blocks (k=1..4+), compresses blocks via fast strip GLS,
// tiles them with exact interlocking (both direct and 180-deg complementary pairs),
// backfills extra complete sets into tail & internal cavities, and emits overflow seeds for Tier 3.
BlockTilingResult run_periodic_block_tiling(const ProblemSpec& spec,
                                            const std::vector<PieceModel>& models,
                                            const ConstraintContext& ctx,
                                            int current_best_n,
                                            int n_max,
                                            uint64_t seed,
                                            int num_threads,
                                            const SolveTimer& timer,
                                            double tier_time_budget_sec,
                                            const SolutionCallback& on_better,
                                            const std::vector<MatedPairModel>* mated_pairs = nullptr);

} // namespace nesting::strategies
