#pragma once

#include "constraints/constraints.hpp"
#include "core/timer.hpp"
#include "core/types.hpp"
#include "geometry/piece.hpp"
#include "geometry/spatial_grid.hpp"

#include <cstdint>
#include <vector>

namespace nesting::strategies {

enum class PieceOrderMode {
    AreaDesc = 0,
    MaxDimDesc = 1,
    BBoxAreaDesc = 2,
    PerimeterDesc = 3,
    ConcaveLargeFirst = 4,
    RandomizedArea = 5
};

enum class PlacementScoreMode {
    MinMaxXBottom = 0,     // minimize piece.max_x + y_weight * min_y (tight vertical columns!)
    MinMaxXTop = 1,        // minimize piece.max_x + y_weight * (W - max_y)
    MinMaxXAlternating = 2,// alternate bottom/top wall bias
    MinCenterX = 3,        // minimize (min_x + max_x)/2 + y_weight * min_y (hole filling)
    MinMinXBottom = 4,     // classic Bottom-Left: min_x + y_weight * min_y + 0.15 * max_x (allows horizontal!)
    WallHugMinMaxX = 5     // minimize max_x + y_weight * min(min_y, W - max_y) (hugs both walls!)
};

struct ConstructiveOptions {
    PieceOrderMode order_mode = PieceOrderMode::AreaDesc;
    PlacementScoreMode score_mode = PlacementScoreMode::MinMaxXBottom;
    double y_weight = 0.12;    // strong gravity prevents floating mid-sheet & column splitting!
    int angle_level = 1;       // 0 = fast, 1 = medium, 2 = fine
    int y_tracks = 24;         // uniform tracks (+ exact critical flush-contact Ys!)
    bool prefer_horizontal = false; // restrict/prioritize horizontal OBB orientations
    bool use_mated_pairs = false;   // place precomputed 2-piece mated super-pairs when beneficial!
    bool transpose_sheet = false;   // pack horizontal rows along L (mapped back via exact 90-deg rotation!)
    bool enable_pockets = true;
    bool enable_angle_nestle = true;
    bool pair_mate_180 = true; // try 180-deg mate preference for identical consecutive pieces
    uint64_t seed = 42;
};

struct ActivePocket {
    Vec2 world_pos;
    double radius = 0.0;
};

// Reusable exact constructive sheet supporting fast part-level BLF sliding,
// concave pocket insertion, and gravity-contact refinement.
class NestingSheet {
public:
    NestingSheet(const std::vector<PieceModel>& models,
                 const ConstraintContext& ctx,
                 double custom_L_limit = -1.0); // <= 0 => unbounded strip

    void clear();
    void rollback_to(size_t saved_placed_count, size_t saved_pockets_count);
    void add_placed_unchecked(int piece_type, int set_id, const Pose& pose);
    bool add_placed_checked(int piece_type, int set_id, const Pose& pose);

    bool collides_any(const TransformedPiece& cand,
                      int* out_hit = nullptr,
                      int* out_pa = nullptr,
                      int* out_pb = nullptr) const;

    // Find best feasible pose for `piece_type` inside [margin, L_limit - margin] x [margin, W - margin].
    bool find_best_pose(int piece_type,
                        int copy_ordinal,
                        const ConstructiveOptions& opts,
                        Pose& out_pose,
                        const SolveTimer* timer = nullptr) const;

    // Find best feasible pose for an arbitrary virtual PieceModel (e.g. a 2-piece MatedPairModel).
    bool find_best_pose_custom(const PieceModel& custom_model,
                               int cache_slot,
                               int copy_ordinal,
                               const ConstructiveOptions& opts,
                               Pose& out_pose,
                               const SolveTimer* timer = nullptr) const;

    // Exact left-down-left (or left-up-left) gravity contact refinement + micro-angle nestle.
    void refine_contact_pose(const PieceModel& model, Pose& pose, bool prefer_top, bool angle_nestle) const;

    bool collides_any_with_model(const TransformedPiece& cand,
                                 const PieceModel& cand_model,
                                 int* out_hit = nullptr,
                                 int* out_pa = nullptr,
                                 int* out_pb = nullptr) const;

    double used_length() const { return max_used_x_; }
    double sheet_width() const { return W_; }
    double sheet_length_limit() const { return L_limit_; }
    const std::vector<TransformedPiece>& placed() const { return placed_; }
    const std::vector<ActivePocket>& pockets() const { return pockets_; }

    // Convert current placed items to Solution (caller supplies valid n_sets)
    std::vector<PlacedItem> to_placed_items() const;

private:
    double find_min_x_on_track(const PieceModel& model,
                               const TransformedPiece& base_rot,
                               TransformedPiece& cand_buf,
                               double y,
                               double x_lo,
                               double x_hi,
                               double slide_tol) const;

    const std::vector<PieceModel>* models_ = nullptr;
    const ConstraintContext* ctx_ = nullptr;
    double W_ = 0.0;
    double L_limit_ = -1.0; // <= 0 means unbounded strip
    double g_safe_ = kSafeClearance;
    double margin_ = kSafeBoundaryMargin;

    geom::SpatialGrid grid_;
    std::vector<TransformedPiece> placed_;
    std::vector<ActivePocket> pockets_;
    std::vector<double> row_horizon_;          // coarse y-skyline for track ordering
    mutable std::vector<double> type_min_x_;   // monotonic lower bound on feasible aabb.min_x per piece type
    double max_used_x_ = 0.0;
};

// Pack complete sets incrementally one by one inside [0, L] x [0, W].
Solution run_incremental_constructive(const ProblemSpec& spec,
                                      const std::vector<PieceModel>& models,
                                      const ConstraintContext& ctx,
                                      const ConstructiveOptions& opts,
                                      const SolveTimer& timer);

// Pack exact `n_sets` globally (all n_sets * qty pieces sorted together!) into strip [0, L_limit] x [0, W].
// If L_limit > 0, fails early if any piece cannot fit inside L_limit.
// If L_limit <= 0 (unbounded strip), always succeeds (assuming single pieces fit in W) and sets `out_used_length`.
bool run_global_multiset_constructive(const ProblemSpec& spec,
                                      const std::vector<PieceModel>& models,
                                      const ConstraintContext& ctx,
                                      int n_sets,
                                      double L_limit,
                                      const ConstructiveOptions& opts,
                                      const SolveTimer& timer,
                                      Solution& out_sol,
                                      double& out_used_length,
                                      const std::vector<MatedPairModel>* mated_pairs = nullptr);

// Helper: assign set_ids 1..n cleanly to a flat list of placed items that has exact n*qty per piece type.
void assign_valid_set_ids(const ProblemSpec& spec, int n_sets, std::vector<PlacedItem>& items);

} // namespace nesting::strategies
