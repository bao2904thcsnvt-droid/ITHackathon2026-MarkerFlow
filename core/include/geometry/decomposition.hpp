#pragma once

#include "core/types.hpp"

#include <vector>

namespace nesting::geom {

struct ConvexPart {
    std::vector<Vec2> verts; // CCW strictly convex (local coords relative to piece origin)
    Vec2 centroid;           // local centroid of this convex part
    double radius = 0.0;     // bounding radius around centroid
    AABB local_aabb;
};

struct BVHNode {
    AABB bounds;
    int left = -1;
    int right = -1;
    int part_index = -1; // >= 0 for leaf
};

// Decompose a simple CCW polygon into convex CCW parts via robust ear-clipping +
// Hertel-Mehlhorn convex polygon merging.
std::vector<ConvexPart> decompose_convex_ccw(const std::vector<Vec2>& clean_ccw);

// Build a compact flat-array BVH over convex parts (in piece local frame or world frame).
std::vector<BVHNode> build_part_bvh(const std::vector<ConvexPart>& parts);

} // namespace nesting::geom
