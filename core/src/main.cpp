#include "core/json_io.hpp"
#include "core/timer.hpp"
#include "core/types.hpp"
#include "strategies/solver_engine.hpp"

#include <cmath>
#include <csignal>
#include <stdexcept>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>

namespace {

void handle_interrupt_signal(int /*sig*/) {
    nesting::global_interrupt_flag().store(true, std::memory_order_relaxed);
}

void print_usage(const char* prog) {
    std::cerr << "Usage:\n"
              << "  " << prog
              << " --input <in.json> --output <out.json>"
              << " [--time-limit <sec, default 110>]"
              << " [--threads <int, default 0=auto>]"
              << " [--seed <int, default 42>]"
              << " [--strategy <auto|fast|block|gls, default auto>]"
              << " [--rotation-mode <free|ortho90, default free>]"
              << " [--progress-jsonl <path>]"
              << " [--quiet]\n";
}

bool parse_strategy(const std::string& s, nesting::StrategyMode& out) {
    if (s == "auto") { out = nesting::StrategyMode::Auto; return true; }
    if (s == "fast") { out = nesting::StrategyMode::Fast; return true; }
    if (s == "block") { out = nesting::StrategyMode::Block; return true; }
    if (s == "gls") { out = nesting::StrategyMode::Gls; return true; }
    return false;
}

bool parse_rotation_mode(const std::string& s, nesting::RotationMode& out) {
    if (s == "free" || s == "continuous" || s == "360") {
        out = nesting::RotationMode::Free;
        return true;
    }
    if (s == "ortho90" || s == "90" || s == "orthogonal") {
        out = nesting::RotationMode::Ortho90;
        return true;
    }
    return false;
}

// std::sto* stop at the first bad character: "3abc" must be an error, not 3.
void require_whole_number(const std::string& value, std::size_t used) {
    if (used != value.size()) throw std::invalid_argument("not a number: '" + value + "'");
}

} // namespace

int main(int argc, char** argv) {
    nesting::SolverConfig cfg;

    try {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto need_val = [&](const std::string& flag) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing value for " << flag << "\n";
                std::exit(2);
            }
            return argv[++i];
        };

        if (arg == "--input" || arg == "-i") {
            cfg.input_path = need_val(arg);
        } else if (arg == "--output" || arg == "-o") {
            cfg.output_path = need_val(arg);
        } else if (arg == "--time-limit" || arg == "-t") {
            std::string v = need_val(arg);
            std::size_t used = 0;
            cfg.time_limit_sec = std::stod(v, &used);
            require_whole_number(v, used);
        } else if (arg == "--threads" || arg == "-j") {
            std::string v = need_val(arg);
            std::size_t used = 0;
            cfg.threads = std::stoi(v, &used);
            require_whole_number(v, used);
        } else if (arg == "--seed") {
            std::string sv = need_val(arg);
            if (!sv.empty() && sv[0] == '-') throw std::invalid_argument("seed must be >= 0");
            std::size_t used = 0;
            cfg.seed = std::stoull(sv, &used);
            require_whole_number(sv, used);
        } else if (arg == "--strategy") {
            std::string s = need_val(arg);
            if (!parse_strategy(s, cfg.strategy)) {
                std::cerr << "Error: unknown strategy '" << s << "' (use auto|fast|block|gls)\n";
                return 2;
            }
        } else if (arg == "--rotation-mode") {
            std::string r = need_val(arg);
            if (!parse_rotation_mode(r, cfg.rotation_mode)) {
                std::cerr << "Error: unknown rotation mode '" << r << "' (use free|ortho90)\n";
                return 2;
            }
        } else if (arg == "--progress-jsonl") {
            cfg.progress_jsonl_path = need_val(arg);
        } else if (arg == "--quiet" || arg == "-q") {
            cfg.quiet = true;
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            print_usage(argv[0]);
            return 2;
        }
    }
    } catch (const std::exception& ex) {
        // Bad numeric value (e.g. --time-limit abc): clean usage error instead of std::terminate
        std::cerr << "Error: invalid option value (" << ex.what() << ")\n";
        print_usage(argv[0]);
        return 2;
    }
    if (!(cfg.time_limit_sec > 0.0) || !std::isfinite(cfg.time_limit_sec) || cfg.threads < 0) {
        std::cerr << "Error: --time-limit must be > 0 and --threads must be >= 0.\n";
        return 2;
    }

    if (cfg.input_path.empty() || cfg.output_path.empty()) {
        std::cerr << "Error: --input and --output are required.\n";
        print_usage(argv[0]);
        return 2;
    }

    try {
        std::signal(SIGINT, handle_interrupt_signal);
        std::signal(SIGTERM, handle_interrupt_signal);
        nesting::global_interrupt_flag().store(false, std::memory_order_relaxed);

        nesting::ProblemSpec spec = nesting::load_problem_json(cfg.input_path);
        nesting::SolveSummary res = nesting::solve_problem(spec, cfg);

        if (!res.verified) {
            std::cerr << "[ERROR] Internal Exact Verifier failed!\n";
            return 3;
        }

        if (!cfg.quiet) {
            std::cout << std::fixed << std::setprecision(4)
                      << "n=" << res.best_solution.n_sets
                      << " n_max=" << res.n_max
                      << " util=" << (res.best_solution.utilization * 100.0) << "%"
                      << " waste=" << std::setprecision(2) << res.best_solution.waste_area
                      << " min_dist=" << std::setprecision(6) << res.min_pair_distance
                      << " time=" << std::setprecision(3) << res.elapsed_sec << "s"
                      << " stage=" << res.best_solution.stage
                      << "\n";
        }
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Fatal error: " << ex.what() << "\n";
        return 1;
    }
}
