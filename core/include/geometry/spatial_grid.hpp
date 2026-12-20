#pragma once

#include "core/types.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace nesting::geom {

// Fast uniform 2D spatial grid supporting incremental insert/remove/update and
// zero-allocation deduplicated AABB range queries (via query stamp counter).
class SpatialGrid {
public:
    SpatialGrid() = default;

    void init(double max_x, double max_y, double cell_size, int max_items = 0) {
        cell_size_ = std::max(10.0, cell_size);
        inv_cell_ = 1.0 / cell_size_;
        cols_ = std::max(1, static_cast<int>(std::ceil(max_x * inv_cell_)) + 2);
        rows_ = std::max(1, static_cast<int>(std::ceil(max_y * inv_cell_)) + 2);
        // Cap grid memory for extreme sheet sizes
        while (static_cast<int64_t>(cols_) * rows_ > 250000) {
            cell_size_ *= 2.0;
            inv_cell_ = 1.0 / cell_size_;
            cols_ = std::max(1, static_cast<int>(std::ceil(max_x * inv_cell_)) + 2);
            rows_ = std::max(1, static_cast<int>(std::ceil(max_y * inv_cell_)) + 2);
        }
        cells_.assign(static_cast<size_t>(cols_) * rows_, {});
        item_bounds_.clear();
        if (max_items > 0) {
            item_bounds_.resize(max_items);
            stamps_.assign(max_items, 0);
        } else {
            stamps_.clear();
        }
        cur_stamp_ = 1;
    }

    void clear() {
        for (auto& c : cells_) c.clear();
        for (auto& b : item_bounds_) b.active = false;
    }

    void insert(int id, const AABB& box) {
        ensure_id(id);
        CellRect r = to_rect(box);
        item_bounds_[id] = {r.c0, r.r0, r.c1, r.r1, true};
        for (int row = r.r0; row <= r.r1; ++row) {
            int base = row * cols_;
            for (int col = r.c0; col <= r.c1; ++col) {
                cells_[base + col].push_back(id);
            }
        }
    }

    void remove(int id) {
        if (id < 0 || static_cast<size_t>(id) >= item_bounds_.size()) return;
        const auto& b = item_bounds_[id];
        if (!b.active) return;
        for (int row = b.r0; row <= b.r1; ++row) {
            int base = row * cols_;
            for (int col = b.c0; col <= b.c1; ++col) {
                auto& vec = cells_[base + col];
                for (size_t k = 0; k < vec.size(); ++k) {
                    if (vec[k] == id) {
                        vec[k] = vec.back();
                        vec.pop_back();
                        break;
                    }
                }
            }
        }
        item_bounds_[id].active = false;
    }

    void update(int id, const AABB& new_box) {
        ensure_id(id);
        CellRect nr = to_rect(new_box);
        const auto& old = item_bounds_[id];
        if (old.active && old.c0 == nr.c0 && old.r0 == nr.r0 && old.c1 == nr.c1 && old.r1 == nr.r1) {
            return; // Same cells, zero work!
        }
        if (old.active) remove(id);
        insert(id, new_box);
    }

    // Query all item IDs whose cells overlap `box` expanded by `pad`.
    // Results are deduplicated and appended to `out` (after clearing `out`).
    void query(const AABB& box, double pad, std::vector<int>& out, int exclude_id = -1) const {
        out.clear();
        if (cells_.empty()) return;
        AABB padded{box.min_x - pad, box.min_y - pad, box.max_x + pad, box.max_y + pad};
        CellRect r = to_rect(padded);

        uint32_t stamp = ++cur_stamp_;
        if (stamp == 0) {
            std::fill(stamps_.begin(), stamps_.end(), 0);
            stamp = ++cur_stamp_;
        }
        for (int row = r.r0; row <= r.r1; ++row) {
            int base = row * cols_;
            for (int col = r.c0; col <= r.c1; ++col) {
                const auto& vec = cells_[base + col];
                for (int id : vec) {
                    if (id == exclude_id) continue;
                    if (stamps_[id] != stamp) {
                        stamps_[id] = stamp;
                        out.push_back(id);
                    }
                }
            }
        }
    }

    // Query all items in a horizontal band [min_y - pad, max_y + pad] across all x.
    void query_y_band(double min_y, double max_y, double pad, std::vector<int>& out) const {
        out.clear();
        if (cells_.empty()) return;
        int r0 = clamp_row(static_cast<int>(std::floor((min_y - pad) * inv_cell_)));
        int r1 = clamp_row(static_cast<int>(std::floor((max_y + pad) * inv_cell_)));
        uint32_t stamp = ++cur_stamp_;
        if (stamp == 0) {
            std::fill(stamps_.begin(), stamps_.end(), 0);
            stamp = ++cur_stamp_;
        }
        for (int row = r0; row <= r1; ++row) {
            int base = row * cols_;
            for (int col = 0; col < cols_; ++col) {
                const auto& vec = cells_[base + col];
                for (int id : vec) {
                    if (stamps_[id] != stamp) {
                        stamps_[id] = stamp;
                        out.push_back(id);
                    }
                }
            }
        }
    }

    int cols() const { return cols_; }
    int rows() const { return rows_; }
    double cell_size() const { return cell_size_; }

    int cell_count(int col, int row) const {
        if (col < 0 || col >= cols_ || row < 0 || row >= rows_) return 0;
        return static_cast<int>(cells_[row * cols_ + col].size());
    }

private:
    struct CellRect {
        int c0 = 0, r0 = 0, c1 = 0, r1 = 0;
        bool active = false;
    };

    int clamp_col(int c) const { return std::clamp(c, 0, cols_ - 1); }
    int clamp_row(int r) const { return std::clamp(r, 0, rows_ - 1); }

    CellRect to_rect(const AABB& b) const {
        return {
            clamp_col(static_cast<int>(std::floor(b.min_x * inv_cell_))),
            clamp_row(static_cast<int>(std::floor(b.min_y * inv_cell_))),
            clamp_col(static_cast<int>(std::floor(b.max_x * inv_cell_))),
            clamp_row(static_cast<int>(std::floor(b.max_y * inv_cell_))),
            true
        };
    }

    void ensure_id(int id) {
        if (static_cast<size_t>(id) >= item_bounds_.size()) {
            size_t ns = std::max(item_bounds_.size() * 2 + 16, static_cast<size_t>(id + 1));
            item_bounds_.resize(ns);
            stamps_.resize(ns, 0);
        }
    }

    double cell_size_ = 100.0;
    double inv_cell_ = 0.01;
    int cols_ = 1;
    int rows_ = 1;
    std::vector<std::vector<int>> cells_;
    std::vector<CellRect> item_bounds_;
    mutable std::vector<uint32_t> stamps_;
    mutable uint32_t cur_stamp_ = 1;
};

} // namespace nesting::geom
