#ifndef TOON_PARSER_H
#define TOON_PARSER_H

/*
 * TOON Parser v3.0 - Header-Only Standalone Implementation
 * Token-Oriented Object Notation Parser
 * 
 * A minimal, dependency-free parser for the TOON format.
 * Specification: https://github.com/toon-format/toon
 * 
 * Usage:
 *   #include "toon_parser.h"
 *   auto result = toon::Parser::parse_file("config.toon");
 *   if (result.table) {
 *       auto value = result.table->get("key");
 *   }
 */

#include <string>
#include <vector>
#include <map>
#include <memory>
#include <variant>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <cctype>
#include <cstdint>

namespace toon {

// Forward declarations
class Value;
class Table;
class Array;

// Type alias for the variant holding all possible value types
using ValueVariant = std::variant<
    std::monostate,           // null/empty
    bool,                     // boolean
    int64_t,                  // integer
    double,                   // float
    std::string,              // string
    std::shared_ptr<Table>,   // table/object
    std::shared_ptr<Array>    // array
>;

// ============================================================================
// Value Class - Represents any TOON value
// ============================================================================
class Value {
public:
    Value() : data_(std::monostate{}) {}
    Value(bool v) : data_(v) {}
    Value(int64_t v) : data_(v) {}
    Value(int v) : data_(static_cast<int64_t>(v)) {}
    Value(double v) : data_(v) {}
    Value(const std::string& v) : data_(v) {}
    Value(const char* v) : data_(std::string(v)) {}
    Value(std::shared_ptr<Table> v) : data_(v) {}
    Value(std::shared_ptr<Array> v) : data_(v) {}

    // Type checking
    bool is_null() const { return std::holds_alternative<std::monostate>(data_); }
    bool is_bool() const { return std::holds_alternative<bool>(data_); }
    bool is_int() const { return std::holds_alternative<int64_t>(data_); }
    bool is_float() const { return std::holds_alternative<double>(data_); }
    bool is_string() const { return std::holds_alternative<std::string>(data_); }
    bool is_table() const { return std::holds_alternative<std::shared_ptr<Table>>(data_); }
    bool is_array() const { return std::holds_alternative<std::shared_ptr<Array>>(data_); }

    // Value extraction
    bool as_bool() const {
        if (auto* v = std::get_if<bool>(&data_)) return *v;
        throw std::runtime_error("Value is not a boolean");
    }

    int64_t as_int() const {
        if (auto* v = std::get_if<int64_t>(&data_)) return *v;
        throw std::runtime_error("Value is not an integer");
    }

    double as_float() const {
        if (auto* v = std::get_if<double>(&data_)) return *v;
        if (auto* i = std::get_if<int64_t>(&data_)) return static_cast<double>(*i);
        throw std::runtime_error("Value is not a number");
    }

    std::string as_string() const {
        if (auto* v = std::get_if<std::string>(&data_)) return *v;
        throw std::runtime_error("Value is not a string");
    }

    std::shared_ptr<Table> as_table() const {
        if (auto* v = std::get_if<std::shared_ptr<Table>>(&data_)) return *v;
        throw std::runtime_error("Value is not a table");
    }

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

private:
    ValueVariant data_;
};

// ============================================================================
// Array Class - Represents a TOON array
// ============================================================================
class Array {
public:
    Array() = default;

    void push_back(const Value& value) {
        elements_.push_back(value);
    }

    size_t size() const {
        return elements_.size();
    }

    bool empty() const {
        return elements_.empty();
    }

    Value& operator[](size_t index) {
        return elements_[index];
    }

    const Value& operator[](size_t index) const {
        return elements_[index];
    }

    Value& at(size_t index) {
        if (index >= elements_.size()) {
            throw std::out_of_range("Array index out of range");
        }
        return elements_[index];
    }

    const Value& at(size_t index) const {
        if (index >= elements_.size()) {
            throw std::out_of_range("Array index out of range");
        }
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
// Table Class - Represents a TOON table/object
// ============================================================================
class Table {
public:
    Table() = default;

    void insert(const std::string& key, const Value& value) {
        data_[key] = value;
    }

    bool contains(const std::string& key) const {
        return data_.find(key) != data_.end();
    }

    Value get(const std::string& key) const {
        auto it = data_.find(key);
        if (it != data_.end()) {
            return it->second;
        }
        return Value(); // Return null value
    }

    Value& operator[](const std::string& key) {
        return data_[key];
    }

    const std::map<std::string, Value>& get_map() const {
        return data_;
    }

    auto begin() { return data_.begin(); }
    auto end() { return data_.end(); }
    auto begin() const { return data_.begin(); }
    auto end() const { return data_.end(); }

private:
    std::map<std::string, Value> data_;
};

// ============================================================================
// Parse Result - Contains parsed table or error
// ============================================================================
struct ParseResult {
    std::shared_ptr<Table> table;
    std::string error;
    bool success = false;

    operator bool() const { return success; }
};

// ============================================================================
// TOON Lexer - Tokenizes TOON input
// ============================================================================
class Lexer {
public:
    enum class TokenType {
        END_OF_FILE,
        NEWLINE,
        IDENTIFIER,
        STRING,
        NUMBER,
        BOOLEAN,
        COLON,
        COMMA,
        TAB,
        PIPE,
        LEFT_BRACKET,
        RIGHT_BRACKET,
        LEFT_BRACE,
        RIGHT_BRACE,
        WHITESPACE
    };

    struct Token {
        TokenType type;
        std::string value;
        int line;
        int column;
    };

    Lexer(const std::string& input) 
        : input_(input), pos_(0), line_(1), column_(1) {}

    Token next_token() {
        skip_whitespace_inline();

        if (pos_ >= input_.size()) {
            return make_token(TokenType::END_OF_FILE, "");
        }

        char ch = input_[pos_];

        // Newline
        if (ch == '\n') {
            pos_++;
            column_ = 1;
            line_++;
            return make_token(TokenType::NEWLINE, "\n");
        }

        // Comment
        if (ch == '#') {
            skip_until_newline();
            return next_token();
        }

        // String (quoted)
        if (ch == '"') {
            return read_string();
        }

        // Single character tokens
        if (ch == ':') {
            pos_++;
            column_++;
            return make_token(TokenType::COLON, ":");
        }
        if (ch == ',') {
            pos_++;
            column_++;
            return make_token(TokenType::COMMA, ",");
        }
        if (ch == '\t') {
            pos_++;
            column_++;
            return make_token(TokenType::TAB, "\t");
        }
        if (ch == '|') {
            pos_++;
            column_++;
            return make_token(TokenType::PIPE, "|");
        }
        if (ch == '[') {
            pos_++;
            column_++;
            return make_token(TokenType::LEFT_BRACKET, "[");
        }
        if (ch == ']') {
            pos_++;
            column_++;
            return make_token(TokenType::RIGHT_BRACKET, "]");
        }
        if (ch == '{') {
            pos_++;
            column_++;
            return make_token(TokenType::LEFT_BRACE, "{");
        }
        if (ch == '}') {
            pos_++;
            column_++;
            return make_token(TokenType::RIGHT_BRACE, "}");
        }

        // Number
        if (std::isdigit(ch) || (ch == '-' && pos_ + 1 < input_.size() && std::isdigit(input_[pos_ + 1]))) {
            return read_number();
        }

        // Boolean or identifier
        if (std::isalpha(ch) || ch == '_') {
            return read_identifier();
        }

        // Unknown character - treat as part of unquoted string
        return read_unquoted_string();
    }

    int get_indentation() {
        int indent = 0;
        size_t saved_pos = pos_;
        while (pos_ < input_.size() && input_[pos_] == ' ') {
            indent++;
            pos_++;
        }
        // Don't consume the indentation yet
        pos_ = saved_pos;
        return indent;
    }

    void consume_indentation(int expected) {
        for (int i = 0; i < expected && pos_ < input_.size() && input_[pos_] == ' '; i++) {
            pos_++;
            column_++;
        }
    }

    // Skip newlines without consuming indentation spaces
    void skip_newlines_only() {
        while (pos_ < input_.size() && input_[pos_] == '\n') {
            pos_++;
            column_ = 1;
            line_++;
        }
    }

private:
    std::string input_;
    size_t pos_;
    int line_;
    int column_;
    
    Token make_token(TokenType type, const std::string& value) {
        return Token{type, value, line_, column_};
    }

    void skip_whitespace_inline() {
        while (pos_ < input_.size() && (input_[pos_] == ' ' || input_[pos_] == '\r')) {
            if (input_[pos_] == ' ') {
                column_++;
            }
            pos_++;
        }
    }

    void skip_until_newline() {
        while (pos_ < input_.size() && input_[pos_] != '\n') {
            pos_++;
        }
    }

    Token read_string() {
        std::string result;
        pos_++; // Skip opening quote
        column_++;

        while (pos_ < input_.size()) {
            char ch = input_[pos_];
            
            if (ch == '"') {
                pos_++;
                column_++;
                return make_token(TokenType::STRING, result);
            }
            
            if (ch == '\\' && pos_ + 1 < input_.size()) {
                pos_++;
                column_++;
                char next = input_[pos_];
                switch (next) {
                    case 'n': result += '\n'; break;
                    case 'r': result += '\r'; break;
                    case 't': result += '\t'; break;
                    case '\\': result += '\\'; break;
                    case '"': result += '"'; break;
                    default: result += next; break;
                }
                pos_++;
                column_++;
            } else {
                result += ch;
                pos_++;
                column_++;
            }
        }

        throw std::runtime_error("Unterminated string at line " + std::to_string(line_));
    }

    Token read_number() {
        std::string result;
        bool is_float = false;

        if (input_[pos_] == '-') {
            result += '-';
            pos_++;
            column_++;
        }

        while (pos_ < input_.size()) {
            char ch = input_[pos_];
            if (std::isdigit(ch)) {
                result += ch;
                pos_++;
                column_++;
            } else if (ch == '.' && !is_float) {
                is_float = true;
                result += ch;
                pos_++;
                column_++;
            } else if (ch == 'e' || ch == 'E') {
                is_float = true;
                result += ch;
                pos_++;
                column_++;
                if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) {
                    result += input_[pos_];
                    pos_++;
                    column_++;
                }
            } else {
                break;
            }
        }

        return make_token(TokenType::NUMBER, result);
    }

    Token read_identifier() {
        std::string result;
        while (pos_ < input_.size()) {
            char ch = input_[pos_];
            if (std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.') {
                result += ch;
                pos_++;
                column_++;
            } else {
                break;
            }
        }

        // Check for boolean keywords
        if (result == "true" || result == "false") {
            return make_token(TokenType::BOOLEAN, result);
        }

        return make_token(TokenType::IDENTIFIER, result);
    }

    Token read_unquoted_string() {
        std::string result;
        while (pos_ < input_.size()) {
            char ch = input_[pos_];
            if (ch == '\n' || ch == ',' || ch == '\t' || ch == '|' || 
                ch == ':' || ch == '[' || ch == ']' || ch == '{' || ch == '}' || ch == '#') {
                break;
            }
            result += ch;
            pos_++;
            column_++;
        }

        // Trim trailing whitespace
        while (!result.empty() && (result.back() == ' ' || result.back() == '\r')) {
            result.pop_back();
        }

        return make_token(TokenType::STRING, result);
    }
};

// ============================================================================
// TOON Parser - Parses tokenized TOON input
// ============================================================================
class Parser {
public:
    static ParseResult parse_file(const std::string& filename) {
        std::ifstream file(filename);
        if (!file.is_open()) {
            ParseResult result;
            result.error = "Failed to open file: " + filename;
            result.success = false;
            return result;
        }

        std::stringstream buffer;
        buffer << file.rdbuf();
        return parse_string(buffer.str());
    }

    static ParseResult parse_string(const std::string& content) {
        ParseResult result;
        try {
            Lexer lexer(content);
            result.table = parse_table(lexer, 0);
            result.success = true;
        } catch (const std::exception& e) {
            result.error = e.what();
            result.success = false;
        }
        return result;
    }

private:
    static std::shared_ptr<Table> parse_table(Lexer& lexer, int base_indent) {
        auto table = std::make_shared<Table>();
        Lexer::Token token;

        while (true) {
            // Check indentation before getting next token
            int current_indent = lexer.get_indentation();
            
            // If we're at a lesser indentation, we've exited this block
            if (current_indent < base_indent) {
                break;
            }
            
            // Consume the expected indentation
            lexer.consume_indentation(base_indent);
            
            token = lexer.next_token();

            // Skip empty lines
            if (token.type == Lexer::TokenType::NEWLINE) {
                continue;
            }

            // End of file
            if (token.type == Lexer::TokenType::END_OF_FILE) {
                break;
            }

            // Parse key (we already have the first token)
            if (token.type != Lexer::TokenType::IDENTIFIER &&
                token.type != Lexer::TokenType::STRING) {
                continue;
            }

            std::string key = token.value;
            token = lexer.next_token();

            // Handle array declaration: key[size]
            int array_size = -1;
            std::vector<std::string> columns;
            
            if (token.type == Lexer::TokenType::LEFT_BRACKET) {
                token = lexer.next_token();
                if (token.type == Lexer::TokenType::NUMBER) {
                    array_size = std::stoi(token.value);
                    token = lexer.next_token();
                }
                if (token.type != Lexer::TokenType::RIGHT_BRACKET) {
                    throw std::runtime_error("Expected ] at line " + std::to_string(token.line));
                }
                token = lexer.next_token();

                // Check for column headers: {col1,col2,col3}
                if (token.type == Lexer::TokenType::LEFT_BRACE) {
                    columns = parse_column_headers(lexer);
                    token = lexer.next_token();
                }
            }

            // Expect colon
            if (token.type != Lexer::TokenType::COLON) {
                throw std::runtime_error("Expected : after key at line " + std::to_string(token.line));
            }

            // Parse value
            token = lexer.next_token();

            if (token.type == Lexer::TokenType::NEWLINE) {
                // Multi-line value (nested table or array data)
                if (array_size >= 0) {
                    // Parse tabular array data
                    auto arr = parse_tabular_array(lexer, base_indent + 2, array_size, columns);
                    table->insert(key, Value(arr));
                } else {
                    // Parse nested table
                    auto nested = parse_table(lexer, base_indent + 2);
                    table->insert(key, Value(nested));
                }
            } else {
                // Inline value
                Value value = parse_inline_value(token, lexer);
                table->insert(key, value);
                
                // Consume newline
                token = lexer.next_token();
                if (token.type != Lexer::TokenType::NEWLINE && 
                    token.type != Lexer::TokenType::END_OF_FILE) {
                    // Continue parsing if more on the line
                }
            }
        }

        return table;
    }

    static std::vector<std::string> parse_column_headers(Lexer& lexer) {
        std::vector<std::string> columns;
        Lexer::Token token;

        while (true) {
            token = lexer.next_token();
            if (token.type == Lexer::TokenType::RIGHT_BRACE) {
                break;
            }
            if (token.type == Lexer::TokenType::IDENTIFIER ||
                token.type == Lexer::TokenType::STRING) {
                columns.push_back(token.value);
            }
            token = lexer.next_token();
            if (token.type == Lexer::TokenType::RIGHT_BRACE) {
                break;
            }
            if (token.type != Lexer::TokenType::COMMA) {
                throw std::runtime_error("Expected , or } in column headers");
            }
        }

        return columns;
    }

    static Value parse_inline_value(const Lexer::Token& token, Lexer& lexer) {
        switch (token.type) {
            case Lexer::TokenType::STRING:
                return Value(token.value);
            
            case Lexer::TokenType::NUMBER: {
                if (token.value.find('.') != std::string::npos ||
                    token.value.find('e') != std::string::npos ||
                    token.value.find('E') != std::string::npos) {
                    return Value(std::stod(token.value));
                } else {
                    return Value(static_cast<int64_t>(std::stoll(token.value)));
                }
            }
            
            case Lexer::TokenType::BOOLEAN:
                return Value(token.value == "true");
            
            case Lexer::TokenType::LEFT_BRACKET: {
                // Inline array: [val1, val2, val3]
                auto arr = std::make_shared<Array>();
                while (true) {
                    Lexer::Token next = lexer.next_token();
                    if (next.type == Lexer::TokenType::RIGHT_BRACKET) {
                        break;
                    }
                    if (next.type == Lexer::TokenType::COMMA) {
                        continue;
                    }
                    arr->push_back(parse_inline_value(next, lexer));
                }
                return Value(arr);
            }
            
            case Lexer::TokenType::IDENTIFIER:
                // Unquoted string
                return Value(token.value);
            
            default:
                return Value(); // null
        }
    }

    static std::shared_ptr<Array> parse_tabular_array(Lexer& lexer, int base_indent,
                                                       int expected_size,
                                                       const std::vector<std::string>& columns) {
        auto arr = std::make_shared<Array>();

        for (int i = 0; i < expected_size; i++) {
            // Skip newlines WITHOUT consuming indentation
            lexer.skip_newlines_only();

            // Check indentation - if less than expected, we're done
            // Note: We need to be at the same indentation level to parse array elements
            int current_indent = lexer.get_indentation();
            if (current_indent < base_indent) {
                break;
            }
            
            // Consume expected indentation
            lexer.consume_indentation(base_indent);
            
            // Now get the first value token
            Lexer::Token token = lexer.next_token();

            // We've consumed one token already - if it's EOF, we're done
            if (token.type == Lexer::TokenType::END_OF_FILE) {
                break;
            }

            // For simple arrays (no columns), the token is the value itself
            if (columns.empty()) {
                // Parse single value (we already have the first token)
                Value val = parse_inline_value(token, lexer);
                arr->push_back(val);
                
                // Consume until end of line
                token = lexer.next_token();
                while (token.type != Lexer::TokenType::NEWLINE &&
                       token.type != Lexer::TokenType::END_OF_FILE) {
                    token = lexer.next_token();
                }
            } else {
                // Tabular data - create object with column names
                auto row = std::make_shared<Table>();
                
                // Parse all values on this line (we already have the first token)
                std::vector<Value> values;
                values.push_back(parse_inline_value(token, lexer));
                
                // Parse remaining values on the line
                while (true) {
                    token = lexer.next_token();
                    if (token.type == Lexer::TokenType::NEWLINE ||
                        token.type == Lexer::TokenType::END_OF_FILE) {
                        break;
                    }
                    if (token.type == Lexer::TokenType::COMMA ||
                        token.type == Lexer::TokenType::TAB ||
                        token.type == Lexer::TokenType::PIPE) {
                        continue; // Skip delimiters
                    }
                    values.push_back(parse_inline_value(token, lexer));
                }
                
                for (size_t j = 0; j < columns.size() && j < values.size(); j++) {
                    row->insert(columns[j], values[j]);
                }
                arr->push_back(Value(row));
            }
        }

        return arr;
    }
};

} // namespace toon

#endif // TOON_PARSER_H
