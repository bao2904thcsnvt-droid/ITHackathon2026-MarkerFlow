#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace nesting {

struct PieceModel;

// Zero-dependency strict JSON reader for problem instances.
ProblemSpec load_problem_json(const std::string& path);
ProblemSpec parse_problem_json_string(const std::string& content);

// Round a coordinate identically to %.10f output formatting.
inline double round_10(double v) {
    if (std::abs(v) < 0.5e-10) return 0.0;
    return std::round(v * 1e10) * 1e-10;
}

// Atomically write solution JSON (write to <output>.tmp then atomic rename/replace).
bool write_solution_json_atomic(const std::string& output_path,
                                const ProblemSpec& spec,
                                const std::vector<PieceModel>& models,
                                const Solution& sol,
                                std::string* err_msg = nullptr);

// Thread-safe append-and-flush progress logger for --progress-jsonl.
class ProgressLogger {
public:
    explicit ProgressLogger(const std::string& path, bool truncate = true);

    // Multi-phase solves keep one monotonic timeline in the JSONL file.
    void set_ts_offset_ms(int64_t offset_ms) { ts_offset_ms_ = offset_ms; }

    void log(int64_t ts_ms, const std::string& stage, int n,
             double waste_area, double utilization, bool is_final);

    bool enabled() const { return !path_.empty(); }

private:
    std::string path_;
    std::mutex mu_;
    int64_t ts_offset_ms_ = 0;
};

} // namespace nesting
