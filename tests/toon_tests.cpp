// toonplusplus test suite.
//
// Usage: toon_tests <fixtures-dir> [example.toon]
//
// Runs the TOON specification's conformance fixtures (see fixtures/README.md)
// and the library's own tests for what the fixtures cannot express.

#include "json.h"
#include "toon_parser.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using toon::Value;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)

static std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

static bool throws_error(const std::string& text, const toon::DecodeOptions& options = {}) {
    try {
        toon::decode(text, options);
    } catch (const toon::Error&) {
        return true;
    }
    return false;
}

// ---- conformance fixtures --------------------------------------------------

struct FixtureStats {
    int files = 0;
    int cases = 0;
    int failed = 0;
};

static void run_fixture_file(const std::filesystem::path& path, FixtureStats& stats,
                             std::vector<Value>& documents) {
    Value file = testjson::parse(read_file(path));
    const std::string category = file.as_table()->get("category").as_string();
    const toon::Array& tests = *file.as_table()->get("tests").as_array();
    ++stats.files;

    for (size_t i = 0; i < tests.size(); i++) {
        const toon::Table& test = *tests[i].as_table();
        const Value& input = test.get("input");
        const Value& expected = test.get("expected");
        const bool should_error = test.get("shouldError").value_or<bool>(false);
        const Value& options = test.get("options");
        ++stats.cases;
        ++g_checks;

        std::string problem;
        try {
            if (category == "decode") {
                toon::DecodeOptions o;
                if (options.is_table()) {
                    o.strict = options.as_table()->get("strict").value_or<bool>(true);
                    o.indent_size = options.as_table()->get("indentSize").value_or<unsigned>(2);
                }
                Value actual = toon::decode(input.as_string(), o);
                if (should_error) {
                    problem = "expected an error, got " + testjson::dump(actual);
                } else if (actual != expected) {
                    problem = "expected " + testjson::dump(expected) + ", got " + testjson::dump(actual);
                } else {
                    documents.push_back(actual);
                }
            } else {
                toon::EncodeOptions o;
                if (options.is_table()) {
                    o.indent_size = options.as_table()->get("indentSize").value_or<unsigned>(2);
                    const Value& delimiter = options.as_table()->get("delimiter");
                    if (delimiter.is_string()) o.delimiter = delimiter.as_string().at(0);
                }
                std::string actual = toon::encode(input, o);
                if (should_error) {
                    problem = "expected an error, got " + testjson::dump(Value(actual));
                } else if (actual != expected.as_string()) {
                    problem = "expected " + testjson::dump(expected) + ", got " + testjson::dump(Value(actual));
                } else {
                    documents.push_back(input);
                }
            }
        } catch (const toon::Error& e) {
            if (!should_error) problem = std::string("unexpected error: ") + e.what();
        } catch (const std::exception& e) {
            problem = std::string("unexpected exception: ") + e.what();
        }

        if (!problem.empty()) {
            ++stats.failed;
            ++g_failures;
            std::printf("FAIL %s/%s #%zu (%s): %s\n", category.c_str(), path.filename().string().c_str(), i,
                        test.get("name").value_or<std::string>("").c_str(), problem.c_str());
        }
    }
}

// Every value the fixtures produced or consumed must survive encode -> decode
// with every delimiter, and encoding must be deterministic.
static void test_roundtrips(const std::vector<Value>& documents) {
    for (const Value& doc : documents) {
        for (char delimiter : {',', '\t', '|'}) {
            toon::EncodeOptions o;
            o.delimiter = delimiter;
            try {
                std::string text = toon::encode(doc, o);
                Value back = toon::decode(text);
                ++g_checks;
                // Tabular forms reorder keys to the header's field order, so
                // compare on the re-encoded text, which is canonical.
                if (toon::encode(back, o) != text) {
                    ++g_failures;
                    std::printf("FAIL round trip of %s\n", testjson::dump(doc).c_str());
                }
            } catch (const std::exception& e) {
                ++g_checks;
                ++g_failures;
                std::printf("FAIL round trip of %s threw: %s\n", testjson::dump(doc).c_str(), e.what());
            }
        }
    }
}

// ---- library tests -----------------------------------------------------------

static void test_api() {
    Value doc = toon::decode("title: My App\nport: 8080\nratio: 0.5\nok: true\nnothing: null\n"
                             "tags[2]: a,b\nusers[2]{id,name}:\n  1,Ada\n  2,Bob\nnested:\n  deep: x");
    const toon::Table& root = *doc.as_table();
    CHECK(root.get("title").as_string() == "My App");
    CHECK(root.get("port").is_int() && root.get("port").as_int() == 8080);
    CHECK(root.get("ratio").is_float() && root.get("ratio").as_float() == 0.5);
    CHECK(root.get("ok").as_bool());
    CHECK(root.get("nothing").is_null() && root.contains("nothing"));
    CHECK(root.get("missing").is_null() && !root.contains("missing"));
    CHECK(root.get("missing").value_or<std::string>("dflt") == "dflt");
    CHECK(root.get("port").value_or<int>(1) == 8080);
    CHECK(root.get("tags").as_array()->size() == 2);
    CHECK(root.get("users").as_array()->at(1).as_table()->get("name").as_string() == "Bob");
    CHECK(root.get("nested").as_object()->get("deep").as_string() == "x");
    CHECK(root.entries()[0].first == "title" && root.entries()[7].first == "nested");

    // Numbers: storage and mathematical equality.
    CHECK(toon::decode("1e3").is_float() && toon::decode("1e3").as_int() == 1000);
    CHECK(toon::decode("1e3") == Value(1000));
    CHECK(Value(1) == Value(1.0) && Value(1) != Value(1.5));
    CHECK(toon::decode("9223372036854775807").as_int() == std::numeric_limits<int64_t>::max());
    CHECK(toon::decode("-9223372036854775808").as_int() == std::numeric_limits<int64_t>::min());
    // Out-of-range policy: a larger integer reads as the nearest double,
    // underflow reads as 0, a magnitude beyond double range is an error.
    CHECK(toon::decode("9223372036854775808").is_float());
    CHECK(toon::decode("9223372036854775808").as_float() == 9223372036854775808.0);
    CHECK(toon::decode("1e-999") == Value(0));
    CHECK(toon::decode("0.0e999") == Value(0));
    CHECK(throws_error("1e999"));
    CHECK(throws_error("x: -1e999"));
    toon::DecodeOptions lenient;
    lenient.strict = false;
    CHECK(throws_error("1e999", lenient));

    // Non-throwing wrappers.
    auto ok = toon::Parser::parse_string("a: 1");
    CHECK(static_cast<bool>(ok) && ok.table && ok.table->get("a").as_int() == 1);
    auto arr = toon::Parser::parse_string("[2]: 1,2");
    CHECK(static_cast<bool>(arr) && !arr.table && arr.value.as_array()->size() == 2);
    auto bad = toon::Parser::parse_string("a: 1\nb[3]: 1,2");
    CHECK(!bad && bad.line == 2 && !bad.error.empty());
    auto missing = toon::Parser::parse_file("definitely/not/a/file.toon");
    CHECK(!missing && missing.error.find("Failed to open") != std::string::npos);

    // Table keeps order and unique keys.
    toon::Table t;
    t.insert("b", Value(1));
    t.insert("a", Value(2));
    t.insert("b", Value(3));
    CHECK(t.size() == 2 && t.entries()[0].first == "b" && t.get("b").as_int() == 3);
    t["c"] = Value("x");
    CHECK(t.size() == 3 && t.erase("a") && !t.erase("a") && t.size() == 2);
}

// What the JSON fixtures cannot express (see the fixtures' coverage note).
static void test_beyond_fixtures() {
    // Ill-formed UTF-8 is an error in both modes.
    toon::DecodeOptions lenient;
    lenient.strict = false;
    for (const char* bad : {"a: \xFF", "a: \xC0\x80", "a: \xED\xA0\x80", "a: \xF4\x90\x80\x80", "a: \xE2\x82",
                            "# \xFF\na: 1"}) {
        CHECK(throws_error(bad));
        CHECK(throws_error(bad, lenient));
    }
    CHECK(toon::decode("a: \xF0\x9F\x98\x80").as_table()->get("a").as_string() == "\xF0\x9F\x98\x80");

    // Host normalization: NaN and infinities encode as null, -0 as 0.
    auto numbers = std::make_shared<toon::Array>();
    numbers->push_back(Value(std::numeric_limits<double>::quiet_NaN()));
    numbers->push_back(Value(std::numeric_limits<double>::infinity()));
    numbers->push_back(Value(-std::numeric_limits<double>::infinity()));
    numbers->push_back(Value(-0.0));
    CHECK(toon::encode(Value(numbers)) == "[4]: null,null,null,0");

    // Strings and keys that are not valid UTF-8 cannot be encoded.
    auto encode_throws = [](const Value& v, const toon::EncodeOptions& o = {}) {
        try {
            toon::encode(v, o);
        } catch (const toon::Error&) {
            return true;
        }
        return false;
    };
    CHECK(encode_throws(Value("\xFF")));
    auto t = std::make_shared<toon::Table>();
    t->insert("\xFF", Value(1));
    CHECK(encode_throws(Value(t)));
    toon::EncodeOptions bad_delimiter;
    bad_delimiter.delimiter = ';';
    CHECK(encode_throws(Value(1), bad_delimiter));

    // Number formatting across the canonical range boundaries.
    CHECK(toon::encode(Value(1e21)) == "1e+21");
    CHECK(toon::encode(Value(1e-7)) == "1e-7");
    CHECK(toon::encode(Value(1.5e-7)) == "1.5e-7");
    CHECK(toon::encode(Value(-1.25e22)) == "-1.25e+22");
    CHECK(toon::encode(Value(999999999999999900000.0)) == "999999999999999900000");
    CHECK(toon::encode(Value(0.000001)) == "0.000001");
    CHECK(toon::encode(Value(123.456)) == "123.456");
    CHECK(toon::encode(Value(5e-324)) == "5e-324");
    CHECK(toon::encode(Value(1.7976931348623157e308)) == "1.7976931348623157e+308");
    CHECK(toon::encode(Value(std::numeric_limits<int64_t>::min())) == "-9223372036854775808");
    for (double d : {0.1, 1.0 / 3.0, 2.5e-5, 6.02214076e23, 1e21, 123456789.125, 4.9e-324, 1e-6, 99999.99999}) {
        CHECK(toon::decode(toon::encode(Value(d))) == Value(d));
    }

    // Nesting limit: deep input is an error, not a stack overflow.
    std::string deep;
    for (int i = 0; i < 5000; i++) deep += std::string(static_cast<size_t>(i) * 2, ' ') + "k:\n";
    CHECK(throws_error(deep));
    toon::DecodeOptions shallow;
    shallow.max_depth = 2;
    CHECK(!throws_error("a:\n  b: 1", shallow));
    CHECK(throws_error("a:\n  b:\n    c: 1", shallow));

    // A huge declared length is not trusted.
    CHECK(throws_error("a[99999999999999999999999]: 1"));
    CHECK(toon::decode("a[99999999999999999999999]: 1", lenient).as_table()->get("a").as_array()->size() == 1);

    // Cyclic host data is reported instead of recursing forever.
    auto cycle = std::make_shared<toon::Table>();
    cycle->insert("self", Value(cycle));
    CHECK(encode_throws(Value(cycle)));
    cycle->erase("self");
}

// Deterministic pseudo-random mutations: decoding must never crash, and
// whatever it accepts must encode and decode again to the same text.
static void test_mutations(const std::vector<std::string>& seeds) {
    uint64_t state = 0x9E3779B97F4A7C15ull;
    auto next = [&]() {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return state;
    };
    const std::string alphabet = ":,|\t[]{}\"\\-# \n\r0123456789.eE+truefalsnl\xC3\xA9\xFF";
    int accepted = 0;
    for (int iter = 0; iter < 40000; iter++) {
        std::string text = seeds[static_cast<size_t>(next() % seeds.size())];
        if (text.empty()) continue;
        int edits = 1 + static_cast<int>(next() % 4);
        for (int e = 0; e < edits && !text.empty(); e++) {
            size_t at = static_cast<size_t>(next() % text.size());
            switch (next() % 3) {
                case 0: text[at] = alphabet[static_cast<size_t>(next() % alphabet.size())]; break;
                case 1: text.erase(at, 1 + static_cast<size_t>(next() % 3)); break;
                default: text.insert(at, 1, alphabet[static_cast<size_t>(next() % alphabet.size())]); break;
            }
        }
        for (bool strict : {true, false}) {
            toon::DecodeOptions o;
            o.strict = strict;
            Value v;
            try {
                v = toon::decode(text, o);
            } catch (const toon::Error&) {
                continue;
            }
            ++accepted;
            try {
                std::string encoded = toon::encode(v);
                Value back = toon::decode(encoded);
                ++g_checks;
                if (toon::encode(back) != encoded) {
                    ++g_failures;
                    std::printf("FAIL mutation round trip: %s\n", testjson::dump(Value(text)).c_str());
                }
            } catch (const std::exception& e) {
                ++g_checks;
                ++g_failures;
                std::printf("FAIL mutation %s: %s\n", testjson::dump(Value(text)).c_str(), e.what());
            }
        }
    }
    CHECK(accepted > 0);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: toon_tests <fixtures-dir> [example.toon]\n");
        return 2;
    }

    FixtureStats stats;
    std::vector<Value> documents;
    std::vector<std::string> seeds;
    std::vector<std::filesystem::path> files;
    for (const char* category : {"decode", "encode"}) {
        for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(argv[1]) / category)) {
            if (entry.path().extension() == ".json") files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        try {
            run_fixture_file(file, stats, documents);
        } catch (const std::exception& e) {
            ++g_failures;
            std::printf("FAIL %s: %s\n", file.string().c_str(), e.what());
        }
    }
    std::printf("fixtures: %d files, %d cases, %d failed (TOON spec %s)\n", stats.files, stats.cases,
                stats.failed, TOON_SPEC_VERSION);
    CHECK(stats.files == 23 && stats.cases > 500);

    try {
        test_roundtrips(documents);
        test_api();
        test_beyond_fixtures();
        for (const Value& doc : documents) seeds.push_back(toon::encode(doc));
        test_mutations(seeds);
        if (argc > 2) {
            auto example = toon::Parser::parse_file(argv[2]);
            CHECK(static_cast<bool>(example));
            if (!example) std::printf("example: %s\n", example.error.c_str());
        }
    } catch (const std::exception& e) {
        ++g_failures;
        std::printf("FAIL unexpected exception: %s\n", e.what());
    }

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
