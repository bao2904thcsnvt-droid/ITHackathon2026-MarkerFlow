#include "core/json_io.hpp"
#include "geometry/piece.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace nesting {

namespace {

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : s_(src), pos_(0) {
        // Gracefully skip UTF-8 BOM (0xEF 0xBB 0xBF) if present
        if (s_.size() >= 3 &&
            static_cast<unsigned char>(s_[0]) == 0xEF &&
            static_cast<unsigned char>(s_[1]) == 0xBB &&
            static_cast<unsigned char>(s_[2]) == 0xBF) {
            pos_ = 3;
        }
    }

    ProblemSpec parse_problem() {
        ProblemSpec spec;
        bool has_L = false, has_W = false, has_pieces = false;
        skip_ws();
        expect('{');
        skip_ws();
        if (peek() != '}') {
            while (true) {
                skip_ws();
                std::string key = parse_string();
                skip_ws();
                expect(':');
                skip_ws();
                if (key == "L") {
                    spec.L = parse_number();
                    has_L = true;
                } else if (key == "W") {
                    spec.W = parse_number();
                    has_W = true;
                } else if (key == "pieces") {
                    spec.pieces = parse_pieces_array();
                    has_pieces = true;
                } else {
                    skip_value();
                }
                skip_ws();
                if (peek() == ',') {
                    ++pos_;
                } else {
                    break;
                }
            }
        }
        expect('}');
        if (!has_L || !has_W || !has_pieces) {
            throw std::runtime_error("Input JSON missing required fields (L, W, pieces)");
        }
        return spec;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) {
            ++pos_;
        }
    }

    char peek() const {
        return pos_ < s_.size() ? s_[pos_] : '\0';
    }

    void expect(char c) {
        if (pos_ >= s_.size() || s_[pos_] != c) {
            std::ostringstream oss;
            oss << "JSON parse error at offset " << pos_ << ": expected '" << c << "'";
            throw std::runtime_error(oss.str());
        }
        ++pos_;
    }

    unsigned int parse_hex4() {
        if (pos_ + 4 > s_.size()) throw std::runtime_error("Invalid \\u escape");
        unsigned int code = 0;
        for (int k = 0; k < 4; ++k) {
            char h = s_[pos_++];
            code <<= 4;
            if (h >= '0' && h <= '9') code |= static_cast<unsigned int>(h - '0');
            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned int>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned int>(h - 'A' + 10);
            else throw std::runtime_error("Invalid hex in \\u escape");
        }
        return code;
    }

    static void append_utf8(std::string& out, unsigned int cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    std::string parse_string() {
        expect('"');
        std::string out;
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return out;
            if (c == '\\') {
                if (pos_ >= s_.size()) throw std::runtime_error("Unterminated JSON escape");
                char e = s_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        unsigned int code = parse_hex4();
                        // UTF-16 surrogate pair (\uD83D\uDE00) -> one code point
                        if (code >= 0xD800 && code <= 0xDBFF) {
                            if (pos_ + 6 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u') {
                                throw std::runtime_error("Unpaired high surrogate in \\u escape");
                            }
                            pos_ += 2;
                            unsigned int low = parse_hex4();
                            if (low < 0xDC00 || low > 0xDFFF) {
                                throw std::runtime_error("Invalid low surrogate in \\u escape");
                            }
                            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        } else if (code >= 0xDC00 && code <= 0xDFFF) {
                            throw std::runtime_error("Unpaired low surrogate in \\u escape");
                        }
                        append_utf8(out, code);
                        break;
                    }
                    default:
                        out.push_back(e);
                        break;
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("Unterminated JSON string");
    }

    double parse_number() {
        skip_ws();
        size_t start = pos_;
        if (pos_ < s_.size() && (s_[pos_] == '-' || s_[pos_] == '+')) ++pos_;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '-' || s_[pos_] == '+')) ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (pos_ == start) {
            throw std::runtime_error("Expected number at offset " + std::to_string(pos_));
        }
        char* endptr = nullptr;
        double val = std::strtod(s_.c_str() + start, &endptr);
        if (endptr != s_.c_str() + pos_) {
            throw std::runtime_error("Invalid number at offset " + std::to_string(start));
        }
        return val;
    }

    std::vector<Vec2> parse_vertices() {
        std::vector<Vec2> verts;
        expect('[');
        skip_ws();
        if (peek() != ']') {
            while (true) {
                skip_ws();
                expect('[');
                skip_ws();
                double x = parse_number();
                skip_ws();
                expect(',');
                skip_ws();
                double y = parse_number();
                skip_ws();
                expect(']');
                verts.emplace_back(x, y);
                skip_ws();
                if (peek() == ',') {
                    ++pos_;
                } else {
                    break;
                }
            }
        }
        expect(']');
        return verts;
    }

    RawPieceSpec parse_piece() {
        RawPieceSpec p;
        bool has_vertices = false;
        bool has_radius = false;
        expect('{');
        skip_ws();
        if (peek() != '}') {
            while (true) {
                skip_ws();
                std::string key = parse_string();
                skip_ws();
                expect(':');
                skip_ws();
                if (key == "id") {
                    p.id = parse_string();
                } else if (key == "quantity") {
                    p.quantity = static_cast<int>(std::llround(parse_number()));
                } else if (key == "vertices") {
                    p.vertices = parse_vertices();
                    p.kind = ShapeKind::Polygon;
                    has_vertices = true;
                } else if (key == "radius") {
                    p.radius = parse_number();
                    p.kind = ShapeKind::Circle;
                    has_radius = true;
                } else {
                    skip_value();
                }
                skip_ws();
                if (peek() == ',') {
                    ++pos_;
                } else {
                    break;
                }
            }
        }
        expect('}');
        if (!has_vertices && !has_radius) {
            throw std::runtime_error("Piece missing both vertices and radius: " + p.id);
        }
        return p;
    }

    std::vector<RawPieceSpec> parse_pieces_array() {
        std::vector<RawPieceSpec> pieces;
        expect('[');
        skip_ws();
        if (peek() != ']') {
            while (true) {
                skip_ws();
                pieces.push_back(parse_piece());
                skip_ws();
                if (peek() == ',') {
                    ++pos_;
                } else {
                    break;
                }
            }
        }
        expect(']');
        return pieces;
    }

    void skip_value() {
        skip_ws();
        char c = peek();
        if (c == '"') {
            (void)parse_string();
        } else if (c == '{') {
            ++pos_;
            skip_ws();
            if (peek() != '}') {
                while (true) {
                    skip_ws();
                    (void)parse_string();
                    skip_ws();
                    expect(':');
                    skip_value();
                    skip_ws();
                    if (peek() == ',') ++pos_;
                    else break;
                }
            }
            expect('}');
        } else if (c == '[') {
            ++pos_;
            skip_ws();
            if (peek() != ']') {
                while (true) {
                    skip_value();
                    skip_ws();
                    if (peek() == ',') ++pos_;
                    else break;
                }
            }
            expect(']');
        } else if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
        } else if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
        } else if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
        } else {
            (void)parse_number();
        }
    }
};

std::string escape_json_string(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 4);
    for (char c : in) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char tmp[8];
                    std::snprintf(tmp, sizeof(tmp), "\\u%04x", static_cast<unsigned int>(static_cast<unsigned char>(c)));
                    out += tmp;
                } else {
                    out.push_back(c);  // UTF-8 bytes pass through unchanged (valid JSON)
                }
                break;
        }
    }
    return out;
}

void append_coord10(std::string& buf, double v) {
    if (std::abs(v) < 0.5e-10) v = 0.0;
    char tmp[64];
    int n = std::snprintf(tmp, sizeof(tmp), "%.10f", v);
    if (n > 0) buf.append(tmp, static_cast<size_t>(n));
}

bool atomic_replace_file(const std::string& tmp_path, const std::string& dst_path, std::string* err) {
#ifdef _WIN32
    if (MoveFileExA(tmp_path.c_str(), dst_path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
        return true;
    }
    // Retry briefly in case antivirus / UI reader holds a transient read handle
    for (int attempt = 0; attempt < 5; ++attempt) {
        Sleep(10);
        if (MoveFileExA(tmp_path.c_str(), dst_path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
            return true;
        }
    }
    if (err) {
        *err = "MoveFileExA failed with error code " + std::to_string(GetLastError());
    }
    return false;
#else
    if (std::rename(tmp_path.c_str(), dst_path.c_str()) == 0) {
        return true;
    }
    if (err) {
        *err = std::string("rename() failed replacing ") + dst_path + ": " + std::strerror(errno);
    }
    return false;
#endif
}

} // namespace

ProblemSpec parse_problem_json_string(const std::string& content) {
    JsonParser parser(content);
    return parser.parse_problem();
}

ProblemSpec load_problem_json(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Cannot open input JSON file: " + path);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return parse_problem_json_string(oss.str());
}

bool write_solution_json_atomic(const std::string& output_path,
                                const ProblemSpec& spec,
                                const std::vector<PieceModel>& models,
                                const Solution& sol,
                                std::string* err_msg) {
    if (output_path.empty()) return true;

    std::error_code ec;
    std::filesystem::path out_p(output_path);
    if (out_p.has_parent_path()) {
        std::filesystem::create_directories(out_p.parent_path(), ec);
    }

    std::string json;
    json.reserve(64 + sol.items.size() * 256);
    json += "{\"placements\": [";

    if (sol.n_sets > 0 && !sol.items.empty()) {
        // Order placements cleanly by (set_id, piece_type) so set_id runs 1..n in order
        std::vector<size_t> order(sol.items.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            if (sol.items[a].set_id != sol.items[b].set_id) {
                return sol.items[a].set_id < sol.items[b].set_id;
            }
            return sol.items[a].piece_type < sol.items[b].piece_type;
        });

        json += "\n";
        for (size_t oi = 0; oi < order.size(); ++oi) {
            const auto& item = sol.items[order[oi]];
            const auto& model = models[item.piece_type];
            const auto& raw = spec.pieces[item.piece_type];

            json += "  {\"set_id\": ";
            json += std::to_string(item.set_id);
            json += ", \"piece_id\": \"";
            json += escape_json_string(raw.id);
            json += "\", ";

            if (model.kind == ShapeKind::Circle) {
                json += "\"center\": [";
                append_coord10(json, item.pose.x);
                json += ", ";
                append_coord10(json, item.pose.y);
                json += "]}";
            } else {
                auto verts = model.world_orig_vertices(item.pose);
                json += "\"vertices\": [";
                for (size_t vi = 0; vi < verts.size(); ++vi) {
                    if (vi > 0) json += ", ";
                    json += "[";
                    append_coord10(json, verts[vi].x);
                    json += ", ";
                    append_coord10(json, verts[vi].y);
                    json += "]";
                }
                json += "]}";
            }

            if (oi + 1 < order.size()) json += ",";
            json += "\n";
        }
    }
    json += "]}\n";

    std::string tmp_path = output_path + ".tmp";
    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            if (err_msg) *err_msg = "Cannot open temporary output file: " + tmp_path;
            return false;
        }
        ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
        ofs.flush();
        if (!ofs.good()) {
            if (err_msg) *err_msg = "Failed writing temporary output file: " + tmp_path;
            return false;
        }
    }

    return atomic_replace_file(tmp_path, output_path, err_msg);
}

ProgressLogger::ProgressLogger(const std::string& path, bool truncate) : path_(path) {
    if (!path_.empty() && truncate) {
        std::error_code ec;
        std::filesystem::path p(path_);
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        // Truncate existing progress log at run start
        std::ofstream ofs(path_, std::ios::binary | std::ios::trunc);
    }
}

void ProgressLogger::log(int64_t ts_ms, const std::string& stage, int n,
                         double waste_area, double utilization, bool is_final) {
    if (path_.empty()) return;
    std::lock_guard<std::mutex> lk(mu_);
    FILE* fp = std::fopen(path_.c_str(), "ab");
    if (!fp) return;
    std::string esc_stage = escape_json_string(stage);
    std::fprintf(fp,
                 "{\"ts_ms\": %lld, \"stage\": \"%s\", \"n\": %d, \"waste_area\": %.2f, "
                 "\"utilization\": %.4f, \"is_final\": %s}\n",
                 static_cast<long long>(ts_ms + ts_offset_ms_),
                 esc_stage.c_str(),
                 n,
                 waste_area,
                 utilization,
                 is_final ? "true" : "false");
    std::fflush(fp);
    std::fclose(fp);
}

} // namespace nesting
