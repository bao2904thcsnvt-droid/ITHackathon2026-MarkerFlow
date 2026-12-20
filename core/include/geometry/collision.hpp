#pragma once

#include "core/types.hpp"
#include "geometry/piece.hpp"

namespace nesting::geom {

struct CollisionResult {
    bool collides = false;
    double violation = 0.0;   // > 0 iff exact Euclidean distance < g_safe; continuous across d=0
    Vec2 sep_dir{1.0, 0.0};   // unit vector pushing piece A away from piece B
    int part_a = -1;          // deepest colliding convex part index in A (or -1 for circle)
    int part_b = -1;          // deepest colliding convex part index in B (or -1 for circle)
};

// Exact convex-convex violation & separation direction for clearance g_safe.
// Uses 2D GJK (with 1-iteration exact separation certificate) + SAT for exact penetration depth.
CollisionResult convex_convex_collision(const TransformedPiece::WorldPart& a,
                                        const TransformedPiece::WorldPart& b,
                                        double g_safe);

// Exact convex-circle violation & separation direction (pushes convex A away from circle B).
CollisionResult convex_circle_collision(const TransformedPiece::WorldPart& poly_part,
                                        const Vec2& circle_center,
                                        double circle_radius,
                                        double g_safe);

// Exact circle-circle violation & separation direction (pushes circle A away from circle B).
CollisionResult circle_circle_collision(const Vec2& c1, double r1,
                                        const Vec2& c2, double r2,
                                        double g_safe);

// Exact full piece-piece collision check (handles Polygon-Polygon, Polygon-Circle, Circle-Circle,
// including pieces nested inside concave pockets!).
CollisionResult piece_piece_collision(const TransformedPiece& a, const PieceModel& ma,
                                      const TransformedPiece& b, const PieceModel& mb,
                                      double g_safe);

// Ultra-fast boolean check: returns true iff exact distance(a, b) < g_safe.
// Optionally writes first colliding part indices (pa, pb) for exact part-level sliding!
bool pieces_collide_fast(const TransformedPiece& a, const PieceModel& ma,
                         const TransformedPiece& b, const PieceModel& mb,
                         double g_safe,
                         int* out_part_a = nullptr,
                         int* out_part_b = nullptr);

// Exact horizontal slide: assuming piece A currently collides with piece B via parts (part_a, part_b),
// returns minimum positive dx > 0 such that translating part_a by (+dx, 0) clears part_b by g_safe!
// Because convex parts have a single convex forbidden x-interval, binary search is 100% exact.
double exact_part_slide_right_dx(const TransformedPiece& a, const PieceModel& ma, int part_a,
                                 const TransformedPiece& b, const PieceModel& mb, int part_b,
                                 double g_safe, double tol = 1e-3);

} // namespace nesting::geom
