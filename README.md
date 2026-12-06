# toonplusplus

A header-only C++17 decoder and encoder for **TOON** (Token-Oriented Object Notation), targeting **TOON specification 4.4**.

TOON is a compact, line-oriented text encoding of the JSON data model, designed for LLM prompts. The format is defined by the [TOON specification](https://github.com/toon-format/spec); this repository is an independent implementation of it and is not affiliated with the specification's authors.

```
users[2]{id,name,role}:
  1,Ada,admin
  2,Bob,user
```

## Conformance

`toon-spec: 4.4`

- Passes all 564 cases of the specification's conformance fixtures at tag `v4.4.0` (decode and encode). They are vendored in [`tests/fixtures`](tests/fixtures) and run by `ctest`.
- Covers the areas the fixtures cannot express with its own tests: ill-formed UTF-8, NaN and infinity normalization, number formatting at the range boundaries, nesting limits.
- Implements both decoder modes: strict (default) and non-strict with exactly the five recoveries of specification §14.4.

Conformance to the specification itself is defined by its normative text, not by the fixtures; anything not exercised by these tests is untested.

## Quick start

Copy [`toon_parser.h`](toon_parser.h) into your project, or use CMake (below). There are no dependencies beyond the C++17 standard library.

```cpp
#include "toon_parser.h"

// Decode: the root may be an object, an array or a primitive
toon::Value doc = toon::decode("users[2]{id,name}:\n  1,Ada\n  2,Bob");
const toon::Table& root = *doc.as_table();
for (const toon::Value& user : *root.get("users").as_array()) {
    std::cout << user.as_table()->get("name").as_string() << "\n";
}

// Encode
auto tags = std::make_shared<toon::Array>();
tags->push_back(toon::Value("a"));
tags->push_back(toon::Value("b"));
auto out = std::make_shared<toon::Table>();
out->insert("tags", toon::Value(tags));
std::string text = toon::encode(toon::Value(out));   // "tags[2]: a,b"
```

`decode()` and `encode()` throw `toon::Error`; a decode error carries the 1-based input line in `line()`. If you prefer not to use exceptions:

```cpp
auto result = toon::Parser::parse_file("config.toon");   // or parse_string(text)
if (!result) {
    std::cerr << result.error << "\n";   // e.g. "line 1: declared row count does not match: found 2"
    return 1;
}
toon::Value root = result.value;          // result.table is set when the root is an object
```

See [`toon_example.cpp`](toon_example.cpp) and [`example.toon`](example.toon) for more.

## Options

```cpp
struct DecodeOptions {
    unsigned indent_size = 2;   // spaces per indentation level
    bool strict = true;         // false: apply the five recoveries of spec §14.4
    size_t max_depth = 256;     // nesting limit; deeper input is an error
};

struct EncodeOptions {
    unsigned indent_size = 2;   // spaces per indentation level
    char delimiter = ',';       // document delimiter: ',', '\t' or '|'
};
```

## API

```cpp
toon::Value  toon::decode(std::string_view text, const DecodeOptions& = {});
std::string  toon::encode(const Value& value, const EncodeOptions& = {});

class Value {
    // null, bool, number, string, Table (object) or Array
    bool is_null(), is_bool(), is_int(), is_float(), is_number(), is_string(),
         is_table(), is_array(), is_primitive() const;

    // Throw std::runtime_error on a type mismatch
    bool as_bool() const;
    int64_t as_int() const;                     // also a float holding an integer
    double as_float() const;                    // also an int
    const std::string& as_string() const;
    std::shared_ptr<Table> as_table() const;    // as_object() is the same
    std::shared_ptr<Array> as_array() const;

    template<typename T> T value_or(const T& default_value) const;
    bool equals(const Value&) const;            // JSON-model equality; also == and !=
};

class Table {                                   // toon::Object is the same type
    bool contains(const std::string& key) const;
    const Value& get(const std::string& key) const;       // null Value if absent
    void insert(const std::string& key, const Value&);    // an existing key keeps its position
    Value& operator[](const std::string& key);
    bool erase(const std::string& key);
    size_t size() const;  bool empty() const;
    const std::vector<std::pair<std::string, Value>>& entries() const;   // also begin()/end()
};

class Array {
    size_t size() const;  bool empty() const;
    Value& at(size_t);  Value& operator[](size_t);        // also begin()/end()
    void push_back(const Value&);
};
```

## Documented behaviour

The specification asks implementations to document these choices.

**Numbers (§2, §4).** Numbers are held as `int64_t` or `double`.

- A token without fraction or exponent that fits `int64_t` decodes as an integer; every other number decodes as a `double`.
- An integer beyond the `int64_t` range decodes as the nearest `double` (precision is lost).
- A magnitude too small for a `double` decodes as `0`; a magnitude too large is an error, in both modes.
- The encoder writes the shortest digits that read back to the same value, without an exponent for `1e-6 ≤ |n| < 1e21` and as `1e+21` / `1e-7` style outside it. Lossless stringification of out-of-domain numbers is not offered, since the host types cannot hold such numbers.
- Equality is by mathematical value: `1` equals `1.0`.

**Host-type normalization (§3).** `NaN` and the infinities encode as `null`, `-0` as `0`. There are no serialization hooks; build a `toon::Value` tree yourself.

**Strings.** Input is decoded as UTF-8 bytes and ill-formed UTF-8 is an error in both modes. `std::string` values and keys must hold valid UTF-8; the encoder throws otherwise.

**Objects (§2, §15).** `Table` keeps document order and treats every key, including `__proto__`, as an ordinary entry. Lookup by key is a linear scan.

**Limits.** Nesting deeper than `max_depth` is a decode error. A declared length is never used to reserve memory. The decoder holds the whole document in memory; there is no streaming interface.

## Building and testing

```bash
cmake -S . -B build -DTOONPLUSPLUS_BUILD_EXAMPLES=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Tests are built by default when this is the top-level project (`-DTOONPLUSPLUS_BUILD_TESTS=OFF` to skip).

Use it from another CMake project after `cmake --install build`:

```cmake
find_package(toonplusplus 4.4 REQUIRED)
target_link_libraries(your_target PRIVATE toonplusplus::toonplusplus)
```

The library version is `<spec major>.<spec minor>.<library patch>`.

## License

MIT - see [LICENSE](LICENSE). The conformance fixtures in `tests/fixtures` are from the TOON specification repository and carry their own MIT license file.
