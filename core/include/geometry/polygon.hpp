#pragma once

#include "core/types.hpp"

#include <vector>

namespace nesting::geom {

struct OBBInfo {
    double angle = 0.0;   // rotation angle that aligns OBB with axes
    double width = 0.0;   // extent along major axis
    double height = 0.0;  // extent along minor axis
    double area = 0.0;
};

struct ConcavePocket {
    Vec2 centroid;         // approximate interior point inside the concave cavity (local coords)
    double area = 0.0;     // area of the cavity
    double max_radius = 0.0; // max distance from centroid to polygon boundary inside cavity
    Vec2 opening_dir;      // outward direction of the pocket opening
};

// Signed area (positive for CCW, negative for CW).
double polygon_signed_area(const std::vector<Vec2>& poly);
double polygon_area(const std::vector<Vec2>& poly);
double polygon_perimeter(const std::vector<Vec2>& poly);

// Exact area-weighted centroid (falls back to vertex average if degenerate).
Vec2 polygon_centroid(const std::vector<Vec2>& poly);

// Lossless cleanup: removes ONLY strictly duplicate or strictly collinear vertices (< tol),
// preserving exact geometric boundary for convex decomposition and collision.
std::vector<Vec2> clean_collinear_vertices(const std::vector<Vec2>& poly, double tol = 1e-11);

// Conservative reflex-only outer simplification for fast convex decomposition:
// Removes ONLY shallow reflex vertices (<= max_dev inward depth from chord, checked against all
// absorbed original vertices & non-self-intersection).
// Guarantees: poly_orig <= poly_out <= ConvexHull(poly_orig), ZERO AABB growth at any rotation!
std::vector<Vec2> simplify_outer_reflex_ccw(const std::vector<Vec2>& clean_ccw, double max_dev = 0.35);

// Check if polygon is already convex (CCW).
bool is_convex_ccw(const std::vector<Vec2>& poly, double tol = 1e-10);

// Andrew's monotone chain CCW convex hull (strictly convex vertices, no collinear points).
std::vector<Vec2> convex_hull_ccw(const std::vector<Vec2>& pts);

// Minimum-area Oriented Bounding Box via rotating calipers on convex hull.
OBBInfo compute_min_area_obb(const std::vector<Vec2>& hull_ccw);

// Detect concave pockets (cavities between convex hull bridge edges and polygon chain).
std::vector<ConcavePocket> detect_concave_pockets(const std::vector<Vec2>& clean_ccw,
                                                  const std::vector<Vec2>& hull_ccw);

// Compute exact polygon-polygon distance directly from raw vertices (independent exact method).
// Returns 0.0 if intersecting/overlapping/touching; otherwise positive Euclidean distance.
double exact_polygon_polygon_distance(const std::vector<Vec2>& a, const std::vector<Vec2>& b);

// Compute exact polygon-circle signed clearance distance (0.0 if overlapping/touching).
double exact_polygon_circle_distance(const std::vector<Vec2>& poly, const Vec2& center, double radius);

} // namespace nesting::geom
