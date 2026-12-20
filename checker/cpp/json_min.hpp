#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace jmin {

struct Value {
    enum class Type { Null, Bool, Int, Double, String, Array, Object };

    Type type = Type::Null;
    bool b = false;
    int64_t i = 0;
    double d = 0.0;
    std::string s;
    std::vector<Value> arr;
    std::map<std::string, Value> obj;

    bool is_null() const { return type == Type::Null; }
    bool is_bool() const { return type == Type::Bool; }
    bool is_int() const { return type == Type::Int; }
    bool is_number() const {
        if (type == Type::Int) return true;
        if (type == Type::Double) return std::isfinite(d);
        return false;
    }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
    bool is_object() const { return type == Type::Object; }

    double as_double() const {
        if (type == Type::Int) return static_cast<double>(i);
        if (type == Type::Double) return d;
        throw std::runtime_error("JSON value is not numeric");
    }

    const Value* get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

class Parser {
public:
    explicit Parser(const std::string& src) : src_(src), pos_(0) {}

    Value parse() {
        skip_ws();
        Value v = parse_value();
        skip_ws();
        if (pos_ != src_.size()) {
            throw std::runtime_error("Trailing characters after JSON document");
        }
        return v;
    }

private:
    const std::string& src_;
    size_t pos_;

    void skip_ws() {
        while (pos_ < src_.size()) {
            unsigned char c = static_cast<unsigned char>(src_[pos_]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    char peek() const {
        if (pos_ >= src_.size()) throw std::runtime_error("Unexpected end of JSON");
        return src_[pos_];
    }

    Value parse_value() {
        skip_ws();
        char c = peek();
        if (c == '{') return parse_object();
        if (c == '[') return parse_array();
        if (c == '"') return parse_string_val();
        if (c == 't') return parse_true();
        if (c == 'f') return parse_false();
        if (c == 'n') return parse_null();
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        throw std::runtime_error(std::string("Unexpected JSON token: ") + c);
    }

    Value parse_null() {
        if (src_.compare(pos_, 4, "null") != 0) throw std::runtime_error("Invalid literal");
        pos_ += 4;
        return Value{};
    }

    Value parse_true() {
        if (src_.compare(pos_, 4, "true") != 0) throw std::runtime_error("Invalid literal");
        pos_ += 4;
        Value v;
        v.type = Value::Type::Bool;
        v.b = true;
        return v;
    }

    Value parse_false() {
        if (src_.compare(pos_, 5, "false") != 0) throw std::runtime_error("Invalid literal");
        pos_ += 5;
        Value v;
        v.type = Value::Type::Bool;
        v.b = false;
        return v;
    }

    static void append_utf8(std::string& out, uint32_t cp) {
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

    uint32_t parse_hex4() {
        if (pos_ + 4 > src_.size()) throw std::runtime_error("Truncated unicode escape");
        uint32_t val = 0;
        for (int k = 0; k < 4; ++k) {
            char h = src_[pos_++];
            val <<= 4;
            if (h >= '0' && h <= '9') val |= static_cast<uint32_t>(h - '0');
            else if (h >= 'a' && h <= 'f') val |= static_cast<uint32_t>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') val |= static_cast<uint32_t>(h - 'A' + 10);
            else throw std::runtime_error("Invalid hex digit in unicode escape");
        }
        return val;
    }

    std::string parse_string() {
        if (peek() != '"') throw std::runtime_error("Expected '\"'");
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return out;
            if (c == '\\') {
                if (pos_ >= src_.size()) throw std::runtime_error("Truncated escape");
                char e = src_[pos_++];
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
                        uint32_t cp = parse_hex4();
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 6 <= src_.size() &&
                            src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t lo = parse_hex4();
                            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                            }
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default: throw std::runtime_error("Invalid escape sequence");
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("Unterminated string");
    }

    Value parse_string_val() {
        Value v;
        v.type = Value::Type::String;
        v.s = parse_string();
        return v;
    }

    Value parse_number() {
        size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) throw std::runtime_error("Invalid number");
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        } else {
            throw std::runtime_error("Invalid number");
        }
        bool is_float = false;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                throw std::runtime_error("Invalid fraction in number");
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                throw std::runtime_error("Invalid exponent in number");
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }

        std::string token = src_.substr(start, pos_ - start);
        Value v;
        if (!is_float) {
            try {
                size_t idx = 0;
                int64_t iv = std::stoll(token, &idx);
                if (idx == token.size()) {
                    v.type = Value::Type::Int;
                    v.i = iv;
                    v.d = static_cast<double>(iv);
                    return v;
                }
            } catch (...) {
                // Fall back to double for huge integers
            }
        }
        char* endp = nullptr;
        double dv = std::strtod(token.c_str(), &endp);
        v.type = Value::Type::Double;
        v.d = dv;
        return v;
    }

    Value parse_array() {
        ++pos_;  // '['
        Value v;
        v.type = Value::Type::Array;
        skip_ws();
        if (peek() == ']') {
            ++pos_;
            return v;
        }
        while (true) {
            v.arr.push_back(parse_value());
            skip_ws();
            char c = peek();
            if (c == ']') {
                ++pos_;
                return v;
            }
            if (c != ',') throw std::runtime_error("Expected ',' or ']' in array");
            ++pos_;
        }
    }

    Value parse_object() {
        ++pos_;  // '{'
        Value v;
        v.type = Value::Type::Object;
        skip_ws();
        if (peek() == '}') {
            ++pos_;
            return v;
        }
        while (true) {
            skip_ws();
            std::string key = parse_string();
            skip_ws();
            if (peek() != ':') throw std::runtime_error("Expected ':' in object");
            ++pos_;
            v.obj[std::move(key)] = parse_value();
            skip_ws();
            char c = peek();
            if (c == '}') {
                ++pos_;
                return v;
            }
            if (c != ',') throw std::runtime_error("Expected ',' or '}' in object");
            ++pos_;
        }
    }
};

inline Value parse(const std::string& src) {
    // Strip optional UTF-8 BOM
    if (src.size() >= 3 &&
        static_cast<unsigned char>(src[0]) == 0xEF &&
        static_cast<unsigned char>(src[1]) == 0xBB &&
        static_cast<unsigned char>(src[2]) == 0xBF) {
        return Parser(src.substr(3)).parse();
    }
    return Parser(src).parse();
}

inline std::string escape_string(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    std::ostringstream oss;
                    oss << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c);
                    out += oss.str();
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
    return out;
}

inline std::string format_double(double v) {
    if (!std::isfinite(v)) return "null";
    if (v == 0.0) return "0.0";
    std::ostringstream oss;
    oss << std::setprecision(17) << v;  // 17 digits round-trip a double exactly (parity with Python)
    std::string s = oss.str();
    if (s.find('.') == std::string::npos && s.find('e') == std::string::npos && s.find('E') == std::string::npos) {
        s += ".0";
    }
    return s;
}

}  // namespace jmin
