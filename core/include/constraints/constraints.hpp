#pragma once

#include "core/types.hpp"

#include <cmath>
#include <optional>
#include <vector>

namespace nesting {

// Extensible constraint interfaces designed to plug in Finals rules
// (grain direction / restricted angles, fabric defect zones, multi-width sheets).

struct DefectZone {
    // Axis-aligned or polygonal defect zone on the sheet (Finals extension hook).
    AABB bounds;
    std::vector<Vec2> polygon; // optional exact concave/convex zone
};

class FabricSheet {
public:
    FabricSheet() = default;
    FabricSheet(double L, double W, double margin = kSafeBoundaryMargin)
        : L_(L), W_(W), margin_(margin) {}

    double length() const { return L_; }
    double width() const { return W_; }
    double area() const { return L_ * W_; }
    double margin() const { return margin_; }

    double min_x() const { return margin_; }
    double max_x() const { return L_ - margin_; }
    double min_y() const { return margin_; }
    double max_y() const { return W_ - margin_; }

    bool contains_aabb(const AABB& box, double custom_L = -1.0) const {
        const double maxX = (custom_L > 0.0 ? custom_L : L_) - margin_;
        return box.min_x >= margin_ && box.max_x <= maxX &&
               box.min_y >= margin_ && box.max_y <= W_ - margin_;
    }

    const std::vector<DefectZone>& defects() const { return defects_; }
    void add_defect(DefectZone dz) { defects_.push_back(std::move(dz)); }

private:
    double L_ = 0.0;
    double W_ = 0.0;
    double margin_ = kSafeBoundaryMargin;
    std::vector<DefectZone> defects_;
};

class ClearanceRule {
public:
    ClearanceRule() = default;
    explicit ClearanceRule(double g_safe, double g_required = kDefaultClearance)
        : g_safe_(g_safe), g_required_(g_required) {}

    double safe_clearance() const { return g_safe_; }
    double required_clearance() const { return g_required_; }

    // Extension hook: piece-pair-specific clearance (e.g., different knife widths).
    double pair_clearance(int /*type_a*/, int /*type_b*/) const { return g_safe_; }

private:
    double g_safe_ = kSafeClearance;
    double g_required_ = kDefaultClearance;
};

struct AngleInterval {
    double lo = 0.0;
    double hi = kTwoPi;
};

class RotationPolicy {
public:
    RotationPolicy() = default;

    // Default qualifying round: continuous [0, 2*pi), no flipping.
    bool is_continuous() const { return discrete_angles_.empty() && intervals_.empty(); }
    bool allow_flip() const { return false; }

    bool is_allowed(double theta) const {
        if (is_continuous()) return true;
        double a = normalize_angle(theta);
        for (double d : discrete_angles_) {
            double diff = std::abs(normalize_angle(a - d));
            if (diff < 1e-6 || std::abs(diff - kTwoPi) < 1e-6) return true;
        }
        for (const auto& iv : intervals_) {
            if (a >= iv.lo - 1e-9 && a <= iv.hi + 1e-9) return true;
        }
        return false;
    }

    double clamp_angle(double theta) const {
        double a = normalize_angle(theta);
        if (is_continuous()) return a;
        double best = a;
        double best_dist = 1e9;
        for (double d : discrete_angles_) {
            double diff = std::abs(normalize_angle(a - d));
            diff = std::min(diff, kTwoPi - diff);
            if (diff < best_dist) {
                best_dist = diff;
                best = normalize_angle(d);
            }
        }
        for (const auto& iv : intervals_) {
            if (a >= iv.lo && a <= iv.hi) return a;
            double d1 = std::min(std::abs(a - iv.lo), kTwoPi - std::abs(a - iv.lo));
            double d2 = std::min(std::abs(a - iv.hi), kTwoPi - std::abs(a - iv.hi));
            if (d1 < best_dist) { best_dist = d1; best = normalize_angle(iv.lo); }
            if (d2 < best_dist) { best_dist = d2; best = normalize_angle(iv.hi); }
        }
        return best;
    }

    // Extension hooks for Finals (grain direction / restricted angles)
    void set_discrete_angles(std::vector<double> angles) { discrete_angles_ = std::move(angles); }
    void set_angle_intervals(std::vector<AngleInterval> ivs) { intervals_ = std::move(ivs); }

private:
    std::vector<double> discrete_angles_;
    std::vector<AngleInterval> intervals_;
};

struct ConstraintContext {
    FabricSheet sheet;
    ClearanceRule clearance;
    RotationPolicy rotation;

    ConstraintContext() = default;
    ConstraintContext(double L, double W, double g_safe = kSafeClearance,
                      double margin = kSafeBoundaryMargin)
        : sheet(L, W, margin), clearance(g_safe, kDefaultClearance), rotation() {}
};

} // namespace nesting
