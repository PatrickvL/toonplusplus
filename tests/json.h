#ifndef TOON_TESTS_JSON_H
#define TOON_TESTS_JSON_H

// Minimal JSON reader and writer for the test suite only. It reads the
// conformance fixtures into toon::Value trees; it is not part of the library.

#include "toon_parser.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace testjson {

class Reader {
public:
    explicit Reader(std::string_view text) : s_(text) {}

    toon::Value read() {
        toon::Value v = value();
        ws();
        if (p_ != s_.size()) throw std::runtime_error("JSON: trailing characters");
        return v;
    }

private:
    std::string_view s_;
    size_t p_ = 0;

    void ws() {
        while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\n' || s_[p_] == '\r' || s_[p_] == '\t')) ++p_;
    }

    char peek() {
        ws();
        if (p_ >= s_.size()) throw std::runtime_error("JSON: unexpected end");
        return s_[p_];
    }

    void expect(char c) {
        if (peek() != c) throw std::runtime_error(std::string("JSON: expected ") + c);
        ++p_;
    }

    bool literal(std::string_view word) {
        if (s_.substr(p_, word.size()) != word) return false;
        p_ += word.size();
        return true;
    }

    static void utf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    uint32_t hex4() {
        if (p_ + 4 > s_.size()) throw std::runtime_error("JSON: bad \\u escape");
        uint32_t cp = 0;
        for (int i = 0; i < 4; i++) {
            char c = s_[p_++];
            uint32_t d;
            if (c >= '0' && c <= '9') d = static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') d = static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = static_cast<uint32_t>(c - 'A' + 10);
            else throw std::runtime_error("JSON: bad \\u escape");
            cp = (cp << 4) | d;
        }
        return cp;
    }

    std::string string() {
        expect('"');
        std::string out;
        while (true) {
            if (p_ >= s_.size()) throw std::runtime_error("JSON: unterminated string");
            char c = s_[p_++];
            if (c == '"') return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (p_ >= s_.size()) throw std::runtime_error("JSON: unterminated string");
            char e = s_[p_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    uint32_t cp = hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF && s_.substr(p_, 2) == "\\u") {
                        p_ += 2;
                        uint32_t low = hex4();
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    }
                    utf8(out, cp);
                    break;
                }
                default: throw std::runtime_error("JSON: bad escape");
            }
        }
    }

    toon::Value number() {
        size_t start = p_;
        while (p_ < s_.size() && (s_[p_] == '-' || s_[p_] == '+' || s_[p_] == '.' || s_[p_] == 'e' ||
                                  s_[p_] == 'E' || (s_[p_] >= '0' && s_[p_] <= '9'))) {
            ++p_;
        }
        std::string_view tok = s_.substr(start, p_ - start);
        bool integer = false;
        if (!toon::detail::is_number_token(tok, &integer)) throw std::runtime_error("JSON: bad number");
        if (integer) {
            int64_t v = 0;
            auto r = std::from_chars(tok.data(), tok.data() + tok.size(), v);
            if (r.ec == std::errc()) return toon::Value(v);
        }
        double d = 0;
        if (!toon::detail::parse_double(tok, d)) throw std::runtime_error("JSON: number out of range");
        return toon::Value(d);
    }

    toon::Value value() {
        char c = peek();
        if (c == '{') {
            ++p_;
            auto table = std::make_shared<toon::Table>();
            if (peek() == '}') {
                ++p_;
                return toon::Value(table);
            }
            while (true) {
                ws();
                std::string key = string();
                expect(':');
                table->insert(key, value());
                if (peek() == ',') {
                    ++p_;
                    continue;
                }
                expect('}');
                return toon::Value(table);
            }
        }
        if (c == '[') {
            ++p_;
            auto array = std::make_shared<toon::Array>();
            if (peek() == ']') {
                ++p_;
                return toon::Value(array);
            }
            while (true) {
                array->push_back(value());
                if (peek() == ',') {
                    ++p_;
                    continue;
                }
                expect(']');
                return toon::Value(array);
            }
        }
        if (c == '"') return toon::Value(string());
        if (literal("true")) return toon::Value(true);
        if (literal("false")) return toon::Value(false);
        if (literal("null")) return toon::Value();
        return number();
    }
};

inline toon::Value parse(std::string_view text) { return Reader(text).read(); }

// Compact JSON text, for failure messages.
inline std::string dump(const toon::Value& v) {
    if (v.is_null()) return "null";
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    if (v.is_int()) return std::to_string(v.as_int());
    if (v.is_float()) return toon::detail::format_double(v.as_float());
    if (v.is_string()) {
        std::string out = "\"";
        for (char c : v.as_string()) {
            if (c == '"' || c == '\\') { out += '\\'; out += c; }
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else out += c;
        }
        return out + "\"";
    }
    std::string out;
    if (v.is_array()) {
        out = "[";
        bool first = true;
        for (const auto& e : *v.as_array()) {
            if (!first) out += ",";
            first = false;
            out += dump(e);
        }
        return out + "]";
    }
    out = "{";
    bool first = true;
    for (const auto& e : *v.as_table()) {
        if (!first) out += ",";
        first = false;
        out += dump(toon::Value(e.first)) + ":" + dump(e.second);
    }
    return out + "}";
}

} // namespace testjson

#endif // TOON_TESTS_JSON_H
