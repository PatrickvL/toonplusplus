#ifndef TOON_PARSER_H
#define TOON_PARSER_H

/*
 * toonplusplus - header-only C++17 decoder and encoder for TOON
 * (Token-Oriented Object Notation), targeting TOON specification 4.4.
 *
 * Specification: https://github.com/toon-format/spec
 *
 * Usage:
 *   #include "toon_parser.h"
 *
 *   toon::Value doc = toon::decode("users[2]{id,name}:\n  1,Ada\n  2,Bob");
 *   std::string text = toon::encode(doc);
 *
 * decode() and encode() throw toon::Error. Parser::parse_string() and
 * Parser::parse_file() return a ParseResult instead of throwing.
 */

#include <charconv>
#include <clocale>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#define TOON_SPEC_VERSION "4.4"
#define TOONPLUSPLUS_VERSION_MAJOR 4
#define TOONPLUSPLUS_VERSION_MINOR 4
#define TOONPLUSPLUS_VERSION_PATCH 0

// Floating-point <charconv> is used when the standard library has it;
// otherwise strtod/snprintf are used, independent of the C locale's decimal point.
#if !defined(TOON_NO_FP_CHARCONV) && defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
#define TOON_HAS_FP_CHARCONV 1
#else
#define TOON_HAS_FP_CHARCONV 0
#endif

namespace toon {

class Value;
class Table;
class Array;

// Thrown by decode() and encode(). line() is the 1-based input line of a
// decode error, 0 when the error is not tied to a line.
class Error : public std::runtime_error {
public:
    Error(const std::string& message, size_t line = 0)
        : std::runtime_error(line ? "line " + std::to_string(line) + ": " + message : message),
          line_(line) {}
    size_t line() const { return line_; }

private:
    size_t line_;
};

// ============================================================================
// Value - any value of the JSON data model
//
// Numbers are held as int64_t or double. is_int()/is_float() report the
// storage; is_number() is true for both. Comparison is by mathematical value.
// ============================================================================
class Value {
public:
    Value() : data_(std::monostate{}) {}
    Value(std::nullptr_t) : data_(std::monostate{}) {}
    Value(bool v) : data_(v) {}
    template<typename T,
             typename = std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>>>
    Value(T v) : data_(static_cast<int64_t>(v)) {}
    Value(double v) : data_(v) {}
    Value(const std::string& v) : data_(v) {}
    Value(std::string&& v) : data_(std::move(v)) {}
    Value(std::string_view v) : data_(std::string(v)) {}
    Value(const char* v) : data_(std::string(v)) {}
    Value(std::shared_ptr<Table> v) {
        if (v) data_ = std::move(v);
    }
    Value(std::shared_ptr<Array> v) {
        if (v) data_ = std::move(v);
    }

    bool is_null() const { return std::holds_alternative<std::monostate>(data_); }
    bool is_bool() const { return std::holds_alternative<bool>(data_); }
    bool is_int() const { return std::holds_alternative<int64_t>(data_); }
    bool is_float() const { return std::holds_alternative<double>(data_); }
    bool is_number() const { return is_int() || is_float(); }
    bool is_string() const { return std::holds_alternative<std::string>(data_); }
    bool is_table() const { return std::holds_alternative<std::shared_ptr<Table>>(data_); }
    bool is_object() const { return is_table(); }
    bool is_array() const { return std::holds_alternative<std::shared_ptr<Array>>(data_); }
    bool is_primitive() const { return !is_table() && !is_array(); }

    // Value extraction (throws std::runtime_error on type mismatch)
    bool as_bool() const {
        if (auto* v = std::get_if<bool>(&data_)) return *v;
        throw std::runtime_error("Value is not a boolean");
    }

    // Also accepts a float that holds an integer in int64 range.
    int64_t as_int() const {
        if (auto* v = std::get_if<int64_t>(&data_)) return *v;
        if (auto* d = std::get_if<double>(&data_)) {
            if (*d >= -9223372036854775808.0 && *d < 9223372036854775808.0 &&
                static_cast<double>(static_cast<int64_t>(*d)) == *d) {
                return static_cast<int64_t>(*d);
            }
        }
        throw std::runtime_error("Value is not an integer");
    }

    double as_float() const {
        if (auto* v = std::get_if<double>(&data_)) return *v;
        if (auto* i = std::get_if<int64_t>(&data_)) return static_cast<double>(*i);
        throw std::runtime_error("Value is not a number");
    }

    const std::string& as_string() const {
        if (auto* v = std::get_if<std::string>(&data_)) return *v;
        throw std::runtime_error("Value is not a string");
    }

    std::shared_ptr<Table> as_table() const {
        if (auto* v = std::get_if<std::shared_ptr<Table>>(&data_)) return *v;
        throw std::runtime_error("Value is not a table");
    }
    std::shared_ptr<Table> as_object() const { return as_table(); }

    std::shared_ptr<Array> as_array() const {
        if (auto* v = std::get_if<std::shared_ptr<Array>>(&data_)) return *v;
        throw std::runtime_error("Value is not an array");
    }

    // Optional extraction (returns default if wrong type)
    template<typename T>
    T value_or(const T& default_value) const {
        if constexpr (std::is_same_v<T, bool>) {
            if (auto* v = std::get_if<bool>(&data_)) return *v;
        } else if constexpr (std::is_integral_v<T>) {
            if (auto* v = std::get_if<int64_t>(&data_)) return static_cast<T>(*v);
        } else if constexpr (std::is_floating_point_v<T>) {
            if (auto* v = std::get_if<double>(&data_)) return static_cast<T>(*v);
            if (auto* i = std::get_if<int64_t>(&data_)) return static_cast<T>(*i);
        } else if constexpr (std::is_same_v<T, std::string>) {
            if (auto* v = std::get_if<std::string>(&data_)) return *v;
        }
        return default_value;
    }

    // JSON-model equality (TOON specification section 2): deep, ordered for
    // object keys, numbers by mathematical value.
    bool equals(const Value& other) const;

private:
    std::variant<std::monostate, bool, int64_t, double, std::string,
                 std::shared_ptr<Table>, std::shared_ptr<Array>> data_;
};

inline bool operator==(const Value& a, const Value& b) { return a.equals(b); }
inline bool operator!=(const Value& a, const Value& b) { return !a.equals(b); }

// ============================================================================
// Array - ordered sequence of values
// ============================================================================
class Array {
public:
    Array() = default;

    void push_back(const Value& value) { elements_.push_back(value); }
    void push_back(Value&& value) { elements_.push_back(std::move(value)); }

    size_t size() const { return elements_.size(); }
    bool empty() const { return elements_.empty(); }

    Value& operator[](size_t index) { return elements_[index]; }
    const Value& operator[](size_t index) const { return elements_[index]; }

    Value& at(size_t index) {
        if (index >= elements_.size()) throw std::out_of_range("Array index out of range");
        return elements_[index];
    }
    const Value& at(size_t index) const {
        if (index >= elements_.size()) throw std::out_of_range("Array index out of range");
        return elements_[index];
    }

    auto begin() { return elements_.begin(); }
    auto end() { return elements_.end(); }
    auto begin() const { return elements_.begin(); }
    auto end() const { return elements_.end(); }

private:
    std::vector<Value> elements_;
};

// ============================================================================
// Table - an object: string keys to values, in insertion (document) order.
// Keys are unique. Any string is a valid key. Lookup is a linear scan.
// ============================================================================
class Table {
public:
    using Entry = std::pair<std::string, Value>;

    Table() = default;

    // Sets key to value; an existing key keeps its position.
    void insert(const std::string& key, const Value& value) {
        if (Value* existing = find(key)) {
            *existing = value;
        } else {
            entries_.emplace_back(key, value);
        }
    }

    bool contains(const std::string& key) const {
        return const_cast<Table*>(this)->find(key) != nullptr;
    }

    // The value at key; a null Value when the key is absent.
    const Value& get(const std::string& key) const {
        static const Value null_value;
        const Value* v = const_cast<Table*>(this)->find(key);
        return v ? *v : null_value;
    }

    Value& operator[](const std::string& key) {
        if (Value* existing = find(key)) return *existing;
        entries_.emplace_back(key, Value());
        return entries_.back().second;
    }

    bool erase(const std::string& key) {
        for (size_t i = 0; i < entries_.size(); i++) {
            if (entries_[i].first == key) {
                entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
                return true;
            }
        }
        return false;
    }

    size_t size() const { return entries_.size(); }
    bool empty() const { return entries_.empty(); }
    const std::vector<Entry>& entries() const { return entries_; }

    auto begin() { return entries_.begin(); }
    auto end() { return entries_.end(); }
    auto begin() const { return entries_.begin(); }
    auto end() const { return entries_.end(); }

private:
    Value* find(const std::string& key) {
        for (auto& e : entries_) {
            if (e.first == key) return &e.second;
        }
        return nullptr;
    }

    std::vector<Entry> entries_;
};

using Object = Table;

inline bool Value::equals(const Value& other) const {
    if (is_number() && other.is_number()) {
        if (is_int() && other.is_int()) return as_int() == other.as_int();
        if (is_float() && other.is_float()) return as_float() == other.as_float();
        // int against float: equal only when the float holds exactly that integer
        const Value& f = is_float() ? *this : other;
        const Value& i = is_float() ? other : *this;
        double d = f.as_float();
        if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0)) return false;
        return static_cast<double>(static_cast<int64_t>(d)) == d && static_cast<int64_t>(d) == i.as_int();
    }
    if (data_.index() != other.data_.index()) return false;
    if (is_table()) {
        const Table& a = *as_table();
        const Table& b = *other.as_table();
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++) {
            if (a.entries()[i].first != b.entries()[i].first ||
                !a.entries()[i].second.equals(b.entries()[i].second)) {
                return false;
            }
        }
        return true;
    }
    if (is_array()) {
        const Array& a = *as_array();
        const Array& b = *other.as_array();
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++) {
            if (!a[i].equals(b[i])) return false;
        }
        return true;
    }
    return data_ == other.data_;
}

// ============================================================================
// Options
// ============================================================================
struct DecodeOptions {
    unsigned indent_size = 2;   // spaces per indentation level
    bool strict = true;         // false: apply the five recoveries of spec section 14.4
    size_t max_depth = 256;     // nesting limit; deeper input is an error
};

struct EncodeOptions {
    unsigned indent_size = 2;   // spaces per indentation level
    char delimiter = ',';       // document delimiter: ',', '\t' or '|'
};

namespace detail {

constexpr size_t npos = std::string_view::npos;

inline bool is_digit(char c) { return c >= '0' && c <= '9'; }

inline bool valid_utf8(std::string_view s) {
    size_t i = 0;
    const size_t n = s.size();
    while (i < n) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { ++i; continue; }
        size_t len;
        uint32_t cp, min;
        if ((c & 0xE0) == 0xC0)      { len = 2; cp = c & 0x1Fu; min = 0x80; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0Fu; min = 0x800; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07u; min = 0x10000; }
        else return false;
        if (i + len > n) return false;
        for (size_t k = 1; k < len; k++) {
            unsigned char d = static_cast<unsigned char>(s[i + k]);
            if ((d & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (d & 0x3Fu);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        i += len;
    }
    return true;
}

inline void append_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// Only U+0020 is trimmed around tokens (spec section 12).
inline std::string_view trim(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return s;
}

// The JSON number grammar: -?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?
// is_integer is set when there is neither fraction nor exponent.
inline bool is_number_token(std::string_view s, bool* is_integer = nullptr) {
    size_t i = 0;
    if (i < s.size() && s[i] == '-') ++i;
    if (i >= s.size() || !is_digit(s[i])) return false;
    if (s[i] == '0') {
        ++i;
    } else {
        while (i < s.size() && is_digit(s[i])) ++i;
    }
    bool integer = true;
    if (i < s.size() && s[i] == '.') {
        ++i;
        size_t start = i;
        while (i < s.size() && is_digit(s[i])) ++i;
        if (i == start) return false;
        integer = false;
    }
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        size_t start = i;
        while (i < s.size() && is_digit(s[i])) ++i;
        if (i == start) return false;
        integer = false;
    }
    if (i != s.size()) return false;
    if (is_integer) *is_integer = integer;
    return true;
}

// /^[+-]?[0-9]+(?:\.[0-9]+)?(?:e[+-]?[0-9]+)?$/i  (spec section 7.2)
inline bool is_numeric_like(std::string_view s) {
    size_t i = 0;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
    size_t start = i;
    while (i < s.size() && is_digit(s[i])) ++i;
    if (i == start) return false;
    if (i < s.size() && s[i] == '.') {
        ++i;
        start = i;
        while (i < s.size() && is_digit(s[i])) ++i;
        if (i == start) return false;
    }
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        start = i;
        while (i < s.size() && is_digit(s[i])) ++i;
        if (i == start) return false;
    }
    return i == s.size();
}

#if !TOON_HAS_FP_CHARCONV
// strtod on a token of the number grammar, whatever the C locale's decimal point is.
inline double strtod_c(std::string_view s) {
    std::string text(s);
    const char* point = std::localeconv()->decimal_point;
    if (point && point[0] != '.' && point[0] != '\0') {
        size_t dot = text.find('.');
        if (dot != std::string::npos) text.replace(dot, 1, point);
    }
    return std::strtod(text.c_str(), nullptr);
}
#endif

// Converts a token matching the number grammar. Returns false when the
// magnitude is too large for a double. Underflow reads as 0 or a subnormal.
inline bool parse_double(std::string_view s, double& out) {
#if !TOON_HAS_FP_CHARCONV
    out = strtod_c(s);
    return out - out == 0;   // false for an overflow to infinity
#else
    auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    if (r.ec == std::errc()) return true;
    // Out of range: decide between underflow (reads as 0) and overflow from
    // the decimal exponent of the first significant digit.
    size_t i = s[0] == '-' ? 1 : 0;
    long long exponent = 0;
    size_t e = s.find_first_of("eE");
    std::string_view mantissa = s.substr(i, e == npos ? npos : e - i);
    if (e != npos) {
        std::string_view digits = s.substr(e + 1);
        bool negative = !digits.empty() && digits[0] == '-';
        if (!digits.empty() && (digits[0] == '+' || digits[0] == '-')) digits.remove_prefix(1);
        while (digits.size() > 1 && digits[0] == '0') digits.remove_prefix(1);
        if (digits.size() > 9) {
            exponent = negative ? -1000000000LL : 1000000000LL;
        } else {
            for (char c : digits) exponent = exponent * 10 + (c - '0');
            if (negative) exponent = -exponent;
        }
    }
    size_t dot = mantissa.find('.');
    long long int_digits = static_cast<long long>(dot == npos ? mantissa.size() : dot);
    long long first = -1;   // position of the first nonzero digit, counted without the dot
    long long position = 0;
    for (char c : mantissa) {
        if (c == '.') continue;
        if (c != '0') { first = position; break; }
        ++position;
    }
    if (first < 0) { out = 0; return true; }
    long long magnitude = int_digits - 1 - first + exponent;
    if (magnitude < 0) { out = 0; return true; }
    return false;
#endif
}

// Shortest decimal digits that read back as exactly d (d finite, nonzero,
// positive), as digits d1 d2 ... dn with value d1.d2...dn * 10^exp10.
inline void shortest_digits(double d, std::string& digits, int& exp10) {
    std::string text;
#if TOON_HAS_FP_CHARCONV
    char buf[64];
    auto r = std::to_chars(buf, buf + sizeof(buf), d, std::chars_format::scientific);
    text.assign(buf, r.ptr);
#else
    // snprintf and strtod share the C locale, so the text reads back as written.
    char buf[64];
    for (int precision = 0; precision <= 17; precision++) {
        std::snprintf(buf, sizeof(buf), "%.*e", precision, d);
        if (std::strtod(buf, nullptr) == d) break;
    }
    text = buf;
#endif
    size_t e = text.find('e');
    digits.clear();
    for (char c : text.substr(0, e)) {
        if (is_digit(c)) digits += c;
    }
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    exp10 = std::stoi(text.substr(e + 1));
}

// Canonical number text (spec section 2). d must be finite.
inline std::string format_double(double d) {
    if (d == 0) return "0";   // also -0
    std::string digits;
    int exp10 = 0;
    shortest_digits(d < 0 ? -d : d, digits, exp10);
    std::string out = d < 0 ? "-" : "";
    const int n = static_cast<int>(digits.size());
    if (exp10 >= -6 && exp10 <= 20) {
        if (exp10 < 0) {
            out += "0.";
            out.append(static_cast<size_t>(-exp10 - 1), '0');
            out += digits;
        } else if (n <= exp10 + 1) {
            out += digits;
            out.append(static_cast<size_t>(exp10 + 1 - n), '0');
        } else {
            out.append(digits, 0, static_cast<size_t>(exp10 + 1));
            out += '.';
            out.append(digits, static_cast<size_t>(exp10 + 1), std::string::npos);
        }
    } else {
        out += digits[0];
        if (n > 1) {
            out += '.';
            out.append(digits, 1, std::string::npos);
        }
        out += 'e';
        out += exp10 < 0 ? '-' : '+';
        out += std::to_string(exp10 < 0 ? -exp10 : exp10);
    }
    return out;
}

// ---- quoted spans (spec section 5.2) -----------------------------------------

// s[open] is '"'. Returns the index of the closing quote, npos if unterminated.
inline size_t closing_quote(std::string_view s, size_t open) {
    size_t i = open + 1;
    while (i < s.size()) {
        if (s[i] == '\\') { i += 2; continue; }
        if (s[i] == '"') return i;
        ++i;
    }
    return npos;
}

// First unquoted occurrence of c at or after from.
inline size_t find_unquoted(std::string_view s, char c, size_t from = 0) {
    size_t i = from;
    while (i < s.size()) {
        if (s[i] == '"') {
            size_t close = closing_quote(s, i);
            if (close == npos) return npos;
            i = close + 1;
            continue;
        }
        if (s[i] == c) return i;
        ++i;
    }
    return npos;
}

struct FieldNode {
    std::string name;
    std::vector<FieldNode> sub;   // non-empty for a nested field group
};

inline size_t leaf_count(const std::vector<FieldNode>& fields) {
    size_t n = 0;
    for (const auto& f : fields) n += f.sub.empty() ? 1 : leaf_count(f.sub);
    return n;
}

// ============================================================================
// Decoder
// ============================================================================
class Decoder {
public:
    Decoder(std::string_view input, const DecodeOptions& options) : options_(options) {
        if (options_.indent_size == 0) throw Error("indent_size must be positive");
        prepare(input);
    }

    Value run() {
        size_t first = next(0);
        if (first == lines_.size()) return Value(std::make_shared<Table>());
        const Line& line = lines_[first];
        if (line.depth != 0) fail(first, "the first line must not be indented");
        std::string_view text = line.text;

        if (text == "[]") {
            take(first);
            no_trailing_content();
            return Value(std::make_shared<Array>());
        }
        if (text[0] == '[' && is_header_line(text)) {
            Header header = parse_header(text, first);
            take(first);
            Value v = from_header(header, 0, first);
            no_trailing_content();
            return v;
        }
        if (next(first + 1) == lines_.size() && find_unquoted(text, ':') == npos) {
            take(first);
            return primitive(text, first);
        }
        auto root = std::make_shared<Table>();
        object_fields(0, *root);
        return Value(std::move(root));
    }

private:
    struct Line {
        size_t depth;
        std::string_view text;   // content after the indentation; empty for a blank line
        size_t number;           // 1-based line in the input
    };

    struct Header {
        bool has_key = false;
        std::string key;
        uint64_t length = 0;
        bool length_overflow = false;
        bool keyed = false;
        char delimiter = ',';
        bool has_fields = false;
        std::vector<FieldNode> fields;
        std::string_view rest;   // trimmed text after the colon
    };

    DecodeOptions options_;
    std::vector<Line> lines_;
    size_t pos_ = 0;      // next line to read
    size_t last_ = 0;     // last line consumed
    size_t depth_ = 0;    // current nesting of values

    [[noreturn]] void fail(size_t index, const std::string& message) const {
        throw Error(message, index < lines_.size() ? lines_[index].number : 0);
    }

    // ---- line preparation (spec section 12) --------------------------------

    void prepare(std::string_view input) {
        if (input.size() >= 3 && input.substr(0, 3) == "\xEF\xBB\xBF") input.remove_prefix(3);
        if (!valid_utf8(input)) throw Error("ill-formed UTF-8");

        size_t start = 0;
        size_t number = 0;
        while (start <= input.size()) {
            size_t nl = input.find('\n', start);
            std::string_view raw = input.substr(start, nl == npos ? npos : nl - start);
            start = nl == npos ? input.size() + 1 : nl + 1;
            ++number;

            if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
            while (!raw.empty() && raw.back() == ' ') raw.remove_suffix(1);

            size_t spaces = 0;
            while (spaces < raw.size() && raw[spaces] == ' ') ++spaces;
            if (spaces < raw.size() && raw[spaces] == '#') continue;   // comment line

            if (raw.empty()) {
                lines_.push_back(Line{0, raw, number});
                continue;
            }

            size_t indent = 0, tabs = 0;
            while (indent < raw.size() && (raw[indent] == ' ' || raw[indent] == '\t')) {
                if (raw[indent] == '\t') ++tabs;
                ++indent;
            }
            std::string_view text = raw.substr(indent);
            size_t depth;
            if (options_.strict) {
                if (tabs != 0) throw Error("tab in indentation", number);
                if (indent % options_.indent_size != 0) {
                    throw Error("indentation is not a multiple of " + std::to_string(options_.indent_size) +
                                " spaces", number);
                }
                depth = indent / options_.indent_size;
            } else {
                depth = tabs + (indent - tabs) / options_.indent_size;
            }
            lines_.push_back(Line{text.empty() ? 0 : depth, text, number});
        }
    }

    // Index of the first non-blank line at or after from; lines_.size() if none.
    size_t next(size_t from) const {
        while (from < lines_.size() && lines_[from].text.empty()) ++from;
        return from;
    }

    void take(size_t index) {
        pos_ = index + 1;
        last_ = index;
    }

    void no_trailing_content() {
        size_t i = next(pos_);
        if (i != lines_.size()) fail(i, "content after the end of the root value");
    }

    // A blank line inside a header span is an error in strict mode.
    void check_span(size_t first, size_t last) {
        if (!options_.strict) return;
        for (size_t i = first; i < last; i++) {
            if (lines_[i].text.empty()) fail(i, "blank line inside an array or keyed table");
        }
    }

    // Prepares a scope whose content depth is c. True when the next line
    // belongs to it. A deeper first line is a depth jump: an error in strict
    // mode, otherwise the scope is shifted up (section 14.4, recovery 5).
    bool open_scope(size_t c) {
        size_t i = next(pos_);
        if (i == lines_.size() || lines_[i].depth < c) return false;
        size_t m = lines_[i].depth;
        if (m == c) return true;
        if (options_.strict) fail(i, "line is indented too deeply");
        for (size_t j = i; j < lines_.size(); j++) {
            if (lines_[j].text.empty()) continue;
            if (lines_[j].depth < c) break;
            if (lines_[j].depth < m) fail(j, "inconsistent indentation");
            lines_[j].depth -= m - c;
        }
        return true;
    }

    struct DepthGuard {
        Decoder& d;
        DepthGuard(Decoder& decoder, size_t index) : d(decoder) {
            if (++d.depth_ > d.options_.max_depth) d.fail(index, "nesting is too deep");
        }
        ~DepthGuard() { --d.depth_; }
    };

    // ---- line classification -------------------------------------------------

    static bool is_header_line(std::string_view text) {
        size_t colon = find_unquoted(text, ':');
        if (colon == npos) return false;
        size_t bracket = find_unquoted(text, '[');
        return bracket != npos && bracket < colon;
    }

    static bool is_list_item(std::string_view text) {
        return text == "-" || (text.size() >= 2 && text[0] == '-' && text[1] == ' ');
    }

    // ---- tokens --------------------------------------------------------------

    static int hex_digit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    // tok starts with '"' and must be a complete quoted token.
    std::string unquote(std::string_view tok, size_t index) const {
        std::string out;
        size_t i = 1;
        while (true) {
            if (i >= tok.size()) fail(index, "unterminated string");
            char c = tok[i];
            if (c == '"') {
                if (i + 1 != tok.size()) fail(index, "unexpected characters after a closing quote");
                return out;
            }
            if (c != '\\') {
                out += c;
                ++i;
                continue;
            }
            if (i + 1 >= tok.size()) fail(index, "unterminated string");
            char e = tok[i + 1];
            if (e == '\\') out += '\\';
            else if (e == '"') out += '"';
            else if (e == 'n') out += '\n';
            else if (e == 'r') out += '\r';
            else if (e == 't') out += '\t';
            else if (e == 'u') {
                uint32_t cp = 0;
                for (size_t k = 0; k < 4; k++) {
                    int h = i + 2 + k < tok.size() ? hex_digit(tok[i + 2 + k]) : -1;
                    if (h < 0) fail(index, "\\u must be followed by four hexadecimal digits");
                    cp = (cp << 4) | static_cast<uint32_t>(h);
                }
                if (cp >= 0xD800 && cp <= 0xDFFF) fail(index, "\\u escape of a surrogate");
                append_utf8(out, cp);
                i += 4;
            } else {
                fail(index, std::string("invalid escape sequence \\") + e);
            }
            i += 2;
        }
    }

    std::string key_token(std::string_view tok, size_t index) const {
        if (!tok.empty() && tok[0] == '"') return unquote(tok, index);
        return std::string(tok);
    }

    Value primitive(std::string_view tok, size_t index) const {
        if (tok.empty()) return Value(std::string());
        if (tok[0] == '"') return Value(unquote(tok, index));
        if (tok == "true") return Value(true);
        if (tok == "false") return Value(false);
        if (tok == "null") return Value();
        bool integer = false;
        if (is_number_token(tok, &integer)) {
            if (integer) {
                int64_t v = 0;
                auto r = std::from_chars(tok.data(), tok.data() + tok.size(), v);
                if (r.ec == std::errc()) return Value(v);
            }
            double d = 0;
            if (!parse_double(tok, d)) fail(index, "number is out of range");
            return Value(d);
        }
        return Value(tok);
    }

    // Splits on unquoted delimiters; tokens are trimmed, empty ones kept.
    // Empty input has no tokens.
    static std::vector<std::string_view> split(std::string_view s, char delimiter) {
        std::vector<std::string_view> out;
        if (s.empty()) return out;
        size_t start = 0;
        while (true) {
            size_t d = find_unquoted(s, delimiter, start);
            out.push_back(trim(s.substr(start, d == npos ? npos : d - start)));
            if (d == npos) return out;
            start = d + 1;
        }
    }

    void put(Table& table, const std::string& key, Value value, size_t index) const {
        if (options_.strict && table.contains(key)) fail(index, "duplicate key '" + key + "'");
        table.insert(key, value);
    }

    // ---- headers (spec section 6) --------------------------------------------

    Header parse_header(std::string_view text, size_t index) const {
        Header h;
        size_t p;
        if (text[0] == '"') {
            size_t close = closing_quote(text, 0);
            if (close == npos) fail(index, "unterminated string");
            h.key = unquote(text.substr(0, close + 1), index);
            h.has_key = true;
            p = close + 1;
            if (p >= text.size() || text[p] != '[') fail(index, "unexpected characters after a closing quote");
        } else {
            p = find_unquoted(text, '[');
            std::string_view key = text.substr(0, p);
            if (!key.empty() && (key.back() == ' ' || key.back() == '\t')) {
                fail(index, "whitespace between a key and its bracket segment");
            }
            h.key = std::string(key);
            h.has_key = !key.empty();
        }

        ++p;   // past '['
        size_t digits = p;
        while (p < text.size() && is_digit(text[p])) ++p;
        if (p == digits) fail(index, "array header without a length");
        if (text[digits] == '0' && p - digits > 1) fail(index, "array length with a leading zero");
        for (size_t i = digits; i < p; i++) {
            uint64_t digit = static_cast<uint64_t>(text[i] - '0');
            if (h.length > (UINT64_MAX - digit) / 10) {
                h.length_overflow = true;
                break;
            }
            h.length = h.length * 10 + digit;
        }
        if (p < text.size() && text[p] == ':') {
            h.keyed = true;
            ++p;
        }
        if (p < text.size() && (text[p] == '\t' || text[p] == '|')) {
            h.delimiter = text[p];
            ++p;
        }
        if (p >= text.size() || text[p] != ']') fail(index, "malformed bracket segment in array header");
        ++p;

        if (p < text.size() && text[p] == '{') {
            h.has_fields = true;
            h.fields = parse_fields(text, p, h.delimiter, index);
        }
        if (p >= text.size() || text[p] != ':') fail(index, "expected ':' after the array header");
        h.rest = trim(text.substr(p + 1));

        if (h.keyed && !h.has_fields) fail(index, "a keyed header needs a field list");
        if (h.has_fields && !h.rest.empty()) fail(index, "content after a header with a field list");
        return h;
    }

    // text[p] is '{'; on return p is just past the matching '}'.
    std::vector<FieldNode> parse_fields(std::string_view text, size_t& p, char delimiter, size_t index) const {
        std::vector<FieldNode> fields;
        ++p;
        while (true) {
            while (p < text.size() && text[p] == ' ') ++p;
            FieldNode field;
            bool space_after = false;
            if (p < text.size() && text[p] == '"') {
                size_t close = closing_quote(text, p);
                if (close == npos) fail(index, "unterminated string");
                field.name = unquote(text.substr(p, close + 1 - p), index);
                p = close + 1;
                if (p < text.size() && text[p] != delimiter && text[p] != '{' && text[p] != '}' && text[p] != ' ') {
                    fail(index, "unexpected characters after a closing quote");
                }
            } else {
                size_t start = p;
                while (p < text.size() && text[p] != delimiter && text[p] != '{' && text[p] != '}') {
                    char c = text[p];
                    if (c == ',' || c == '\t' || c == '|') {
                        fail(index, "field list uses a delimiter other than the declared one");
                    }
                    if (c == '"') {
                        size_t close = closing_quote(text, p);
                        if (close == npos) fail(index, "unterminated string");
                        p = close;
                    }
                    ++p;
                }
                std::string_view raw = text.substr(start, p - start);
                space_after = !raw.empty() && raw.back() == ' ';
                raw = trim(raw);
                if (raw.empty()) fail(index, "empty field name in field list");
                field.name = std::string(raw);
            }
            while (p < text.size() && text[p] == ' ') {
                space_after = true;
                ++p;
            }
            if (p < text.size() && text[p] == '{') {
                if (space_after) fail(index, "whitespace between a field name and its nested field group");
                field.sub = parse_fields(text, p, delimiter, index);
                while (p < text.size() && text[p] == ' ') ++p;
            }
            if (options_.strict) {
                for (const auto& f : fields) {
                    if (f.name == field.name) fail(index, "duplicate field '" + field.name + "'");
                }
            }
            fields.push_back(std::move(field));
            if (p >= text.size()) fail(index, "unclosed field list");
            if (text[p] == delimiter) {
                ++p;
                continue;
            }
            if (text[p] == '}') {
                ++p;
                return fields;
            }
            fail(index, "malformed field list");
        }
    }

    // ---- structure -----------------------------------------------------------

    // Reads the fields of an object whose content depth is c.
    void object_fields(size_t c, Table& table) {
        while (true) {
            size_t i = next(pos_);
            if (i == lines_.size() || lines_[i].depth < c) return;
            if (lines_[i].depth > c) fail(i, "line is indented too deeply");
            take(i);
            field(lines_[i].text, c, table, i);
        }
    }

    // One field standing at depth c; the line itself is already consumed.
    void field(std::string_view text, size_t c, Table& table, size_t index) {
        DepthGuard guard(*this, index);
        size_t colon = find_unquoted(text, ':');
        if (colon == npos) fail(index, "expected 'key: value'");
        if (is_header_line(text)) {
            Header header = parse_header(text, index);
            if (!header.has_key) fail(index, "array header without a key");
            Value v = from_header(header, c, index);
            put(table, header.key, std::move(v), index);
            return;
        }
        std::string key = key_token(trim(text.substr(0, colon)), index);
        std::string_view rest = trim(text.substr(colon + 1));
        if (rest.empty()) {
            auto child = std::make_shared<Table>();
            if (open_scope(c + 1)) object_fields(c + 1, *child);
            put(table, key, Value(std::move(child)), index);
        } else if (rest == "[]") {
            put(table, key, Value(std::make_shared<Array>()), index);
        } else {
            put(table, key, primitive(rest, index), index);
        }
    }

    Value row(const std::vector<FieldNode>& fields, const std::vector<std::string_view>& cells, size_t& k,
              size_t index) const {
        auto table = std::make_shared<Table>();
        for (const auto& f : fields) {
            if (f.sub.empty()) {
                table->insert(f.name, primitive(cells[k++], index));
            } else {
                table->insert(f.name, row(f.sub, cells, k, index));
            }
        }
        return Value(std::move(table));
    }

    void check_count(const Header& header, size_t count, size_t index, const char* what) const {
        if (!options_.strict) return;
        if (header.length_overflow || header.length != count) {
            fail(index, std::string("declared ") + what + " count does not match: found " + std::to_string(count));
        }
    }

    // The value introduced by a header standing at depth d (line consumed).
    Value from_header(const Header& header, size_t d, size_t index) {
        DepthGuard guard(*this, index);
        const size_t leaves = leaf_count(header.fields);
        size_t first = npos;
        size_t count = 0;

        if (header.keyed) {
            auto table = std::make_shared<Table>();
            if (open_scope(d + 1)) {
                while (true) {
                    size_t i = next(pos_);
                    if (i == lines_.size() || lines_[i].depth != d + 1) break;
                    std::string_view text = lines_[i].text;
                    size_t colon = find_unquoted(text, ':');
                    if (colon == npos) fail(i, "entry row without a key");
                    take(i);
                    if (first == npos) first = i;
                    std::string key = key_token(trim(text.substr(0, colon)), i);
                    auto cells = split(trim(text.substr(colon + 1)), header.delimiter);
                    if (cells.size() != leaves) fail(i, "entry row has " + std::to_string(cells.size()) +
                                                            " cell(s), expected " + std::to_string(leaves));
                    size_t k = 0;
                    put(*table, key, row(header.fields, cells, k, i), i);
                    ++count;
                }
            }
            check_count(header, count, index, "entry");
            if (first != npos) check_span(first, last_);
            return Value(std::move(table));
        }

        auto array = std::make_shared<Array>();
        if (header.has_fields) {
            if (open_scope(d + 1)) {
                while (true) {
                    size_t i = next(pos_);
                    if (i == lines_.size() || lines_[i].depth != d + 1) break;
                    std::string_view text = lines_[i].text;
                    size_t colon = find_unquoted(text, ':');
                    if (colon != npos) {
                        size_t delimiter = find_unquoted(text, header.delimiter);
                        if (delimiter == npos || delimiter > colon) break;   // not a row
                    }
                    take(i);
                    if (first == npos) first = i;
                    auto cells = split(text, header.delimiter);
                    if (cells.size() != leaves) fail(i, "row has " + std::to_string(cells.size()) +
                                                            " cell(s), expected " + std::to_string(leaves));
                    size_t k = 0;
                    array->push_back(row(header.fields, cells, k, i));
                    ++count;
                }
            }
            check_count(header, count, index, "row");
        } else if (!header.rest.empty()) {
            for (std::string_view cell : split(header.rest, header.delimiter)) {
                array->push_back(primitive(cell, index));
                ++count;
            }
            check_count(header, count, index, "value");
        } else {
            if (open_scope(d + 1)) {
                while (true) {
                    size_t i = next(pos_);
                    if (i == lines_.size() || lines_[i].depth != d + 1 || !is_list_item(lines_[i].text)) break;
                    take(i);
                    if (first == npos) first = i;
                    array->push_back(item(lines_[i].text, d + 1, i));
                    ++count;
                }
            }
            check_count(header, count, index, "item");
        }
        if (first != npos) check_span(first, last_);
        return Value(std::move(array));
    }

    // A list item whose hyphen line stands at depth h (line consumed).
    Value item(std::string_view text, size_t h, size_t index) {
        DepthGuard guard(*this, index);
        std::string_view rest = text.substr(1);
        while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
        if (rest.empty()) return Value(std::make_shared<Table>());
        if (rest == "[]") return Value(std::make_shared<Array>());

        size_t colon = find_unquoted(rest, ':');
        if (colon == npos) return primitive(rest, index);

        auto table = std::make_shared<Table>();
        if (is_header_line(rest)) {
            Header header = parse_header(rest, index);
            if (!header.has_key) {
                if (header.has_fields) fail(index, "a keyless header with a field list is valid only at the root");
                return from_header(header, h, index);
            }
            Value v = from_header(header, h + 1, index);
            put(*table, header.key, std::move(v), index);
        } else {
            field(rest, h + 1, *table, index);
        }
        object_fields(h + 1, *table);
        return Value(std::move(table));
    }
};

// ============================================================================
// Encoder
// ============================================================================
class Encoder {
public:
    explicit Encoder(const EncodeOptions& options) : options_(options) {
        if (options_.delimiter != ',' && options_.delimiter != '\t' && options_.delimiter != '|') {
            throw Error("delimiter must be ',', '\\t' or '|'");
        }
        if (options_.indent_size == 0) throw Error("indent_size must be positive");
        if (options_.delimiter != ',') symbol_ = std::string(1, options_.delimiter);
    }

    std::string run(const Value& root) {
        if (root.is_table()) {
            const Table& table = *root.as_table();
            std::vector<FieldNode> fields;
            if (keyed_shape(table, fields)) {
                keyed("", table, fields, 0, "");
            } else {
                object_fields(table, 0);
            }
        } else if (root.is_array()) {
            array("", *root.as_array(), 0, "", true, Empty::Root);
        } else {
            line(primitive(root, true));
        }
        return std::move(out_);
    }

private:
    enum class Empty { Field, Item, Root };

    EncodeOptions options_;
    std::string symbol_;   // delimiter symbol inside brackets: empty for comma
    std::string out_;
    bool first_line_ = true;
    size_t depth_ = 0;

    struct DepthGuard {
        Encoder& e;
        explicit DepthGuard(Encoder& encoder) : e(encoder) {
            if (++e.depth_ > 1000) throw Error("value is nested too deeply to encode (cyclic data?)");
        }
        ~DepthGuard() { --e.depth_; }
    };

    void line(const std::string& text) {
        if (!first_line_) out_ += '\n';
        first_line_ = false;
        out_ += text;
    }

    std::string indent(size_t depth) const { return std::string(depth * options_.indent_size, ' '); }

    // ---- primitives ------------------------------------------------------------

    static std::string quoted(const std::string& s) {
        static const char* hex = "0123456789abcdef";
        std::string out = "\"";
        for (char c : s) {
            unsigned char u = static_cast<unsigned char>(c);
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else if (u < 0x20) {
                out += "\\u00";
                out += hex[u >> 4];
                out += hex[u & 0xF];
            } else out += c;
        }
        out += '"';
        return out;
    }

    bool needs_quotes(const std::string& s, bool root) const {
        if (s.empty()) return true;
        if (s.front() == ' ' || s.front() == '\t' || s.back() == ' ' || s.back() == '\t') return true;
        if (s == "true" || s == "false" || s == "null") return true;
        if (is_numeric_like(s)) return true;
        if (s.front() == '-' || s.front() == '#') return true;
        if (root && s.size() >= 3 && s.compare(0, 3, "\xEF\xBB\xBF") == 0) return true;
        for (char c : s) {
            if (c == ':' || c == '"' || c == '\\' || c == '[' || c == ']' || c == '{' || c == '}' ||
                static_cast<unsigned char>(c) < 0x20 || c == options_.delimiter) {
                return true;
            }
        }
        return false;
    }

    std::string primitive(const Value& v, bool root = false) const {
        if (v.is_null()) return "null";
        if (v.is_bool()) return v.as_bool() ? "true" : "false";
        if (v.is_int()) return std::to_string(v.as_int());
        if (v.is_float()) {
            double d = v.as_float();
            if (!(d - d == 0)) return "null";   // NaN and infinities
            return format_double(d);
        }
        const std::string& s = v.as_string();
        if (!valid_utf8(s)) throw Error("cannot encode a string that is not valid UTF-8");
        return needs_quotes(s, root) ? quoted(s) : s;
    }

    static std::string key(const std::string& k) {
        bool plain = !k.empty() && !is_digit(k[0]) && k[0] != '.';
        for (char c : k) {
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || is_digit(c) || c == '_' || c == '.';
            if (!ok) plain = false;
        }
        if (plain) return k;
        if (!valid_utf8(k)) throw Error("cannot encode a key that is not valid UTF-8");
        return quoted(k);
    }

    // ---- shape detection (spec sections 9.3 and 9.5) ---------------------------

    // True when the objects share one uniform shape; fills the field tree.
    static bool uniform(const std::vector<const Table*>& objects, std::vector<FieldNode>& fields) {
        const Table& first = *objects[0];
        if (first.empty()) return false;
        for (const Table* o : objects) {
            if (o->size() != first.size()) return false;
        }
        for (const auto& entry : first) {
            FieldNode node;
            node.name = entry.first;
            bool all_primitive = true, all_objects = true;
            std::vector<const Table*> children;
            for (const Table* o : objects) {
                if (!o->contains(entry.first)) return false;
                const Value& v = o->get(entry.first);
                if (v.is_table()) {
                    all_primitive = false;
                    children.push_back(v.as_table().get());
                } else if (v.is_primitive()) {
                    all_objects = false;
                } else {
                    return false;
                }
            }
            if (!all_primitive) {
                if (!all_objects || !uniform(children, node.sub)) return false;
            }
            fields.push_back(std::move(node));
        }
        return true;
    }

    static bool tabular_shape(const Array& array, std::vector<FieldNode>& fields) {
        std::vector<const Table*> objects;
        for (const Value& v : array) {
            if (!v.is_table()) return false;
            objects.push_back(v.as_table().get());
        }
        return !objects.empty() && uniform(objects, fields);
    }

    static bool keyed_shape(const Table& table, std::vector<FieldNode>& fields) {
        if (table.size() < 2) return false;
        std::vector<const Table*> objects;
        for (const auto& entry : table) {
            if (!entry.second.is_table()) return false;
            objects.push_back(entry.second.as_table().get());
        }
        return uniform(objects, fields);
    }

    std::string field_list(const std::vector<FieldNode>& fields) const {
        std::string out = "{";
        for (size_t i = 0; i < fields.size(); i++) {
            if (i) out += options_.delimiter;
            out += key(fields[i].name);
            if (!fields[i].sub.empty()) out += field_list(fields[i].sub);
        }
        return out + "}";
    }

    void cells(const std::vector<FieldNode>& fields, const Table& table, std::string& out, bool& first) const {
        for (const auto& f : fields) {
            const Value& v = table.get(f.name);
            if (f.sub.empty()) {
                if (!first) out += options_.delimiter;
                first = false;
                out += primitive(v);
            } else {
                cells(f.sub, *v.as_table(), out, first);
            }
        }
    }

    std::string row(const std::vector<FieldNode>& fields, const Table& table) const {
        std::string out;
        bool first = true;
        cells(fields, table, out, first);
        return out;
    }

    // ---- structure ---------------------------------------------------------------

    void object_fields(const Table& table, size_t depth) {
        for (const auto& entry : table) {
            field(entry.first, entry.second, depth, indent(depth));
        }
    }

    // A field standing at `depth`; `prefix` starts its line (indentation, or
    // indentation plus "- " for the first field of a list-item object).
    void field(const std::string& name, const Value& v, size_t depth, const std::string& prefix) {
        DepthGuard guard(*this);
        const std::string k = key(name);
        if (v.is_array()) {
            array(k, *v.as_array(), depth, prefix, true, Empty::Field);
        } else if (v.is_table()) {
            const Table& table = *v.as_table();
            std::vector<FieldNode> fields;
            if (keyed_shape(table, fields)) {
                keyed(k, table, fields, depth, prefix);
            } else {
                line(prefix + k + ":");
                object_fields(table, depth + 1);
            }
        } else {
            line(prefix + k + ": " + primitive(v));
        }
    }

    void keyed(const std::string& head, const Table& table, const std::vector<FieldNode>& fields, size_t depth,
               const std::string& prefix) {
        line(prefix + head + "[" + std::to_string(table.size()) + ":" + symbol_ + "]" + field_list(fields) + ":");
        for (const auto& entry : table) {
            line(indent(depth + 1) + key(entry.first) + ": " + row(fields, *entry.second.as_table()));
        }
    }

    // An array whose header stands at `depth` and starts with prefix + head.
    void array(const std::string& head, const Array& a, size_t depth, const std::string& prefix, bool tabular_ok,
               Empty empty) {
        DepthGuard guard(*this);
        if (a.empty()) {
            if (empty == Empty::Field) line(prefix + head + ": []");
            else if (empty == Empty::Item) line(prefix + "[0" + symbol_ + "]:");
            else line("[]");
            return;
        }
        const std::string open = prefix + head + "[" + std::to_string(a.size()) + symbol_ + "]";

        bool primitives = true;
        for (const Value& v : a) primitives = primitives && v.is_primitive();
        if (primitives) {
            std::string text = open + ": ";
            for (size_t i = 0; i < a.size(); i++) {
                if (i) text += options_.delimiter;
                text += primitive(a[i]);
            }
            line(text);
            return;
        }

        std::vector<FieldNode> fields;
        if (tabular_ok && tabular_shape(a, fields)) {
            line(open + field_list(fields) + ":");
            for (const Value& v : a) line(indent(depth + 1) + row(fields, *v.as_table()));
            return;
        }

        line(open + ":");
        for (const Value& v : a) item(v, depth + 1);
    }

    // A list item whose hyphen line stands at depth h.
    void item(const Value& v, size_t h) {
        DepthGuard guard(*this);
        if (v.is_array()) {
            array("", *v.as_array(), h, indent(h) + "- ", false, Empty::Item);
        } else if (v.is_table()) {
            const Table& table = *v.as_table();
            if (table.empty()) {
                line(indent(h) + "-");
                return;
            }
            bool first = true;
            for (const auto& entry : table) {
                field(entry.first, entry.second, h + 1, first ? indent(h) + "- " : indent(h + 1));
                first = false;
            }
        } else {
            line(indent(h) + "- " + primitive(v));
        }
    }
};

} // namespace detail

// ============================================================================
// decode / encode
// ============================================================================

// Decodes a TOON document (UTF-8). Throws toon::Error on invalid input.
inline Value decode(std::string_view text, const DecodeOptions& options = {}) {
    return detail::Decoder(text, options).run();
}

// Encodes a value as TOON. Throws toon::Error for strings that are not valid
// UTF-8 and for invalid options. NaN and infinities are written as null.
inline std::string encode(const Value& value, const EncodeOptions& options = {}) {
    return detail::Encoder(options).run(value);
}

// ============================================================================
// Non-throwing wrappers
// ============================================================================
struct ParseResult {
    Value value;                     // the decoded root: object, array or primitive
    std::shared_ptr<Table> table;    // the root object; null when the root is not an object
    std::string error;
    size_t line = 0;                 // 1-based line of the error, 0 if not line-related
    bool success = false;

    explicit operator bool() const { return success; }
};

class Parser {
public:
    static ParseResult parse_string(std::string_view content, const DecodeOptions& options = {}) {
        ParseResult result;
        try {
            result.value = decode(content, options);
            if (result.value.is_table()) result.table = result.value.as_table();
            result.success = true;
        } catch (const Error& e) {
            result.error = e.what();
            result.line = e.line();
        } catch (const std::exception& e) {
            result.error = e.what();
        }
        return result;
    }

    static ParseResult parse_file(const std::string& filename, const DecodeOptions& options = {}) {
        std::ifstream file(filename, std::ios::binary);
        if (!file.is_open()) {
            ParseResult result;
            result.error = "Failed to open file: " + filename;
            return result;
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        return parse_string(buffer.str(), options);
    }
};

} // namespace toon

#endif // TOON_PARSER_H
