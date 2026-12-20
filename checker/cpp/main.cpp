#include "checker.hpp"
#include "json_min.hpp"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::string read_file_all(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Cannot open file: " + path);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

void print_usage() {
    std::cerr << "Usage: checker_bin --input <in.json> --output <out.json> [--rotation-mode free|ortho90] [--json]\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string input_path;
    std::string output_path;
    bool as_json = false;
    std::string rotation_mode = "free";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--input" && i + 1 < argc) {
            input_path = argv[++i];
        } else if (arg == "--output" && i + 1 < argc) {
            output_path = argv[++i];
        } else if (arg == "--rotation-mode" && i + 1 < argc) {
            rotation_mode = argv[++i];
            if (rotation_mode != "free" && rotation_mode != "ortho90") {
                std::cerr << "Unknown rotation mode: " << rotation_mode << " (use free|ortho90)\n";
                return 2;
            }
        } else if (arg == "--json") {
            as_json = true;
        } else if (arg == "-h" || arg == "--help") {
            print_usage();
            return 0;
        } else {
            std::cerr << "Unknown or incomplete argument: " << arg << "\n";
            print_usage();
            return 2;
        }
    }

    if (input_path.empty() || output_path.empty()) {
        print_usage();
        return 2;
    }

    try {
        jmin::Value input_val = jmin::parse(read_file_all(input_path));
        jmin::Value output_val = jmin::parse(read_file_all(output_path));
        checker::CheckResult res = checker::check_solution(input_val, output_val, rotation_mode);

        if (as_json) {
            std::cout << checker::to_json(res) << "\n";
        } else {
            std::cout << "Status       : " << (res.valid ? "VALID" : "INVALID") << "\n";
            std::cout << "Sets (n)     : " << res.n << " (raw=" << res.raw_set_count << ")\n";
            std::cout << std::fixed << std::setprecision(3);
            std::cout << "Waste Area   : " << res.waste_area << " mm^2\n";
            std::cout << std::setprecision(4);
            std::cout << "Utilization  : " << (res.utilization * 100.0) << "%\n";
            if (res.min_clearance_mm.has_value()) {
                std::cout << std::setprecision(6) << "Min Clearance: " << *res.min_clearance_mm << " mm\n";
            } else {
                std::cout << "Min Clearance: N/A\n";
            }
            std::cout << std::setprecision(9) << "Max Rigid Err: " << res.max_rigid_error_mm << " mm\n";
            if (!res.errors.empty()) {
                std::cout << "Errors (" << res.errors.size() << "):\n";
                const size_t limit = std::min<size_t>(20, res.errors.size());
                for (size_t k = 0; k < limit; ++k) {
                    const auto& e = res.errors[k];
                    std::cout << "  - [" << e.code << "] " << e.message << "\n";
                }
            }
        }
        return res.valid ? 0 : 1;
    } catch (const std::exception& ex) {
        std::cerr << "Checker runtime error: " << ex.what() << "\n";
        return 2;
    }
}
