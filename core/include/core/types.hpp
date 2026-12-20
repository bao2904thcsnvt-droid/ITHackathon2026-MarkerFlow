#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace nesting {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTwoPi = 6.28318530717958647692;
inline constexpr double kDefaultClearance = 1.0;
inline constexpr double kSafeClearance = 1.0002;
inline constexpr double kSafeBoundaryMargin = 0.0001;
inline constexpr double kEps = 1e-9;

struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    constexpr Vec2() = default;
    constexpr Vec2(double x_, double y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }
    constexpr Vec2 operator*(double s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(double s) const { return {x / s, y / s}; }

    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(double s) { x *= s; y *= s; return *this; }

    constexpr double dot(const Vec2& o) const { return x * o.x + y * o.y; }
    constexpr double cross(const Vec2& o) const { return x * o.y - y * o.x; }
    constexpr double norm2() const { return x * x + y * y; }
    double norm() const { return std::sqrt(x * x + y * y); }
};

inline constexpr Vec2 operator*(double s, const Vec2& v) { return {v.x * s, v.y * s}; }

struct AABB {
    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();

    void expand(const Vec2& p) {
        if (p.x < min_x) min_x = p.x;
        if (p.y < min_y) min_y = p.y;
        if (p.x > max_x) max_x = p.x;
        if (p.y > max_y) max_y = p.y;
    }

    void expand(const AABB& o) {
        if (o.min_x < min_x) min_x = o.min_x;
        if (o.min_y < min_y) min_y = o.min_y;
        if (o.max_x > max_x) max_x = o.max_x;
        if (o.max_y > max_y) max_y = o.max_y;
    }

    double width() const { return max_x - min_x; }
    double height() const { return max_y - min_y; }
    bool valid() const { return min_x <= max_x && min_y <= max_y; }

    bool overlaps(const AABB& o, double pad = 0.0) const {
        return !(max_x + pad <= o.min_x || o.max_x + pad <= min_x ||
                 max_y + pad <= o.min_y || o.max_y + pad <= min_y);
    }

    // Strict inclusive check (for exact clearance >= pad)
    bool overlaps_inclusive(const AABB& o, double pad = 0.0) const {
        return !(max_x + pad < o.min_x || o.max_x + pad < min_x ||
                 max_y + pad < o.min_y || o.max_y + pad < min_y);
    }
};

enum class ShapeKind {
    Polygon,
    Circle
};

struct RawPieceSpec {
    std::string id;
    int quantity = 1;
    ShapeKind kind = ShapeKind::Polygon;
    std::vector<Vec2> vertices; // CCW, 3..256 for Polygon
    double radius = 0.0;        // integer >= 1 for Circle
};

struct ProblemSpec {
    double L = 0.0;
    double W = 0.0;
    std::vector<RawPieceSpec> pieces;
};

struct Pose {
    double x = 0.0;     // world x of piece local origin (centroid for polygon, center for circle)
    double y = 0.0;     // world y of piece local origin
    double theta = 0.0; // CCW rotation in radians [0, 2*pi)
};

inline double normalize_angle(double a) {
    a = std::fmod(a, kTwoPi);
    if (a < 0.0) a += kTwoPi;
    if (a >= kTwoPi) a -= kTwoPi;
    return a;
}

struct PlacedItem {
    int piece_type = 0; // index into ProblemSpec::pieces
    int set_id = 1;     // 1..n
    Pose pose;
};

struct Solution {
    int n_sets = 0;
    std::vector<PlacedItem> items;
    double waste_area = 0.0;
    double utilization = 0.0;
    std::string stage;
};

enum class StrategyMode {
    Auto,
    Fast,
    Block,
    Gls
};

enum class RotationMode {
    Free,
    Ortho90
};

struct SolverConfig {
    std::string input_path;
    std::string output_path;
    std::string progress_jsonl_path;
    double time_limit_sec = 110.0;
    int threads = 0; // 0 = auto
    uint64_t seed = 42;
    StrategyMode strategy = StrategyMode::Auto;
    RotationMode rotation_mode = RotationMode::Free;
    double clearance_safe = kSafeClearance;
    double boundary_margin = kSafeBoundaryMargin;
    bool quiet = false;
};

} // namespace nesting
