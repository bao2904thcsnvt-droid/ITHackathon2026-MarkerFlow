#pragma once

#include "core/types.hpp"
#include "geometry/decomposition.hpp"
#include "geometry/polygon.hpp"

#include <vector>

namespace nesting {

struct PieceModel {
    int type_id = 0;
    std::string id;
    int quantity = 1;
    ShapeKind kind = ShapeKind::Polygon;

    // Exact original input geometry (NEVER modified; used for output & exact verifier)
    std::vector<Vec2> orig_verts;
    double radius = 0.0; // for Circle

    // Local origin in original coordinates:
    // - For Polygon: area centroid (so rotation happens smoothly around piece center)
    // - For Circle: (0, 0)
    Vec2 orig_origin;

    // Local vertices relative to orig_origin
    std::vector<Vec2> local_orig_verts;
    std::vector<Vec2> local_clean_ccw; // CCW, strictly collinear vertices removed (< 1e-11)
    std::vector<Vec2> local_hull_ccw;  // CCW convex hull

    // Convex decomposition for fast exact collision/distance & concave pocket handling
    std::vector<geom::ConvexPart> parts;
    std::vector<geom::BVHNode> local_bvh;
    std::vector<geom::ConcavePocket> pockets;

    // Geometric properties
    double area = 0.0;
    double perimeter = 0.0;
    double hull_area = 0.0;
    double solidity = 1.0;
    bool is_concave = false;
    double bound_radius = 0.0; // max distance from local origin to any point on piece
    geom::OBBInfo obb;

    // Smart prioritized orientation angles for constructive placement
    std::vector<double> fast_angles;   // 4-8 highest-value angles (OBB + longest edges + 180)
    std::vector<double> medium_angles; // 12-16 angles
    std::vector<double> fine_angles;   // 24-36 angles

    // Exact transformed world vertices of original vertices (preserves count & order 100%)
    std::vector<Vec2> world_orig_vertices(const Pose& pose) const;

    // Compute exact AABB of this piece at given pose (fast: uses convex hull for polygon!)
    AABB world_aabb(const Pose& pose) const;

    // Compute local AABB when rotated by theta (centered at pose=(0,0))
    AABB rotated_local_aabb(double theta) const;
};

// Cached transformed instance of a piece on the sheet for ultra-fast repeated collision queries.
struct TransformedPiece {
    int piece_type = 0;
    int set_id = 1;
    Pose pose;
    double cos_t = 1.0;
    double sin_t = 0.0;
    AABB aabb;

    // Cached transformed convex parts (for Polygon)
    struct WorldPart {
        std::vector<Vec2> verts;
        Vec2 centroid;
        double radius = 0.0;
        AABB aabb;
    };
    WorldPart hull; // Transformed convex hull (for 1-GJK reject on multi-part concave polygons)
    std::vector<WorldPart> parts;

    void update(const PieceModel& model, const Pose& new_pose);
    void copy_and_translate_from(const TransformedPiece& base_rot, double dx, double dy);
    void translate(double dx, double dy);
};

// Precomputed tight 2-piece self-interlocking super-piece (head-to-tail / mated pair).
struct MatedPairModel {
    bool beneficial = false;
    int source_type = -1;
    double single_fill = 0.0;
    double pair_fill = 0.0;
    Pose rel_pose_a;      // rigid pose of copy A in pair's local frame
    Pose rel_pose_b;      // rigid pose of copy B in pair's local frame
    PieceModel pair_piece; // virtual PieceModel representing the exact union A U B
};

// Build preprocessed PieceModel from RawPieceSpec.
PieceModel build_piece_model(int type_id, const RawPieceSpec& raw, bool ortho90 = false);

// Precompute tightest 2-piece mated pair for a piece model (returns beneficial=true if OBB fill improves >= 2.5%).
MatedPairModel build_mated_pair_model(const PieceModel& model, double g_safe, bool ortho90 = false);

// Check if a piece fits inside [margin, L - margin] x [margin, W - margin] at any allowed rotation.
bool piece_fits_in_sheet(const PieceModel& model, double L, double W, double margin, bool ortho90 = false);

} // namespace nesting
