// Example usage of toonplusplus
// Demonstrates decoding, value access, construction and encoding

#include "toon_parser.h"
#include <iostream>
#include <iomanip>

// Example 1: Basic file parsing
void example_basic_parsing() {
    std::cout << "\n=== Example 1: Basic File Parsing ===\n";
    
    try {
        auto result = toon::Parser::parse_file("example.toon");
        
        if (!result) {
            std::cerr << "Parse error: " << result.error << "\n";
            return;
        }
        
        auto config = result.table;
        
        // Access simple values
        if (config->contains("title")) {
            std::cout << "Title: " << config->get("title").as_string() << "\n";
        }
        
        // Access nested table
        if (config->contains("database")) {
            auto db = config->get("database").as_table();
            std::cout << "Database:\n";
            std::cout << "  Server: " << db->get("server").as_string() << "\n";
            std::cout << "  Port: " << db->get("port").as_int() << "\n";
            std::cout << "  Enabled: " << std::boolalpha << db->get("enabled").as_bool() << "\n";
        }
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
    }
}

// Example 2: Safe value access with defaults
void example_safe_access() {
    std::cout << "\n=== Example 2: Safe Value Access ===\n";
    
    try {
        auto result = toon::Parser::parse_file("example.toon");
        if (!result) {
            std::cerr << "Parse error: " << result.error << "\n";
            return;
        }
        
        auto config = result.table;
        
        // Using value_or for safe access with defaults
        std::string title = config->get("title").value_or<std::string>("Untitled");
        int64_t port = config->get("database").as_table()->get("port").value_or<int64_t>(8080);
        
        std::cout << "Title: " << title << "\n";
        std::cout << "Port: " << port << "\n";
        
        // Access non-existent key safely
        std::string missing = config->get("nonexistent").value_or<std::string>("default_value");
        std::cout << "Missing key: " << missing << "\n";
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
    }
}

// Example 3: Working with arrays
void example_arrays() {
    std::cout << "\n=== Example 3: Array Processing ===\n";
    
    try {
        auto result = toon::Parser::parse_file("example.toon");
        if (!result) {
            std::cerr << "Parse error: " << result.error << "\n";
            return;
        }
        
        auto config = result.table;
        
        // Access array
        if (config->contains("servers")) {
            auto servers = config->get("servers").as_array();
            std::cout << "Number of servers: " << servers->size() << "\n";
            
            for (size_t i = 0; i < servers->size(); i++) {
                auto server = servers->at(i).as_table();
                std::cout << "Server " << (i + 1) << ":\n";
                std::cout << "  IP: " << server->get("ip").as_string() << "\n";
                std::cout << "  Role: " << server->get("role").as_string() << "\n";
            }
        }
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
    }
}

// Example 4: Programmatic construction
void example_construction() {
    std::cout << "\n=== Example 4: Programmatic Construction ===\n";
    
    // Create a new table
    auto config = std::make_shared<toon::Table>();
    
    // Add simple values
    config->insert("app_name", toon::Value("MyApp"));
    config->insert("version", toon::Value(2));
    config->insert("debug", toon::Value(true));
    
    // Create nested table
    auto database = std::make_shared<toon::Table>();
    database->insert("server", toon::Value("localhost"));
    database->insert("port", toon::Value(5432));
    database->insert("username", toon::Value("admin"));
    config->insert("database", toon::Value(database));
    
    // Create array of servers
    auto servers = std::make_shared<toon::Array>();
    
    auto server1 = std::make_shared<toon::Table>();
    server1->insert("ip", toon::Value("192.168.1.10"));
    server1->insert("role", toon::Value("primary"));
    servers->push_back(toon::Value(server1));
    
    auto server2 = std::make_shared<toon::Table>();
    server2->insert("ip", toon::Value("192.168.1.11"));
    server2->insert("role", toon::Value("backup"));
    servers->push_back(toon::Value(server2));
    
    config->insert("servers", toon::Value(servers));
    
    // Display constructed data
    std::cout << "App: " << config->get("app_name").as_string() << "\n";
    std::cout << "Version: " << config->get("version").as_int() << "\n";
    std::cout << "Debug: " << std::boolalpha << config->get("debug").as_bool() << "\n";
    std::cout << "Database server: " << config->get("database").as_table()->get("server").as_string() << "\n";
    std::cout << "Servers configured: " << config->get("servers").as_array()->size() << "\n";
}

// Example 5: Parsing from string
void example_parse_string() {
    std::cout << "\n=== Example 5: Parse from String ===\n";
    
    std::string toon_content = R"(
title: Simple Config
version: 1

database:
  host: localhost
  port: 3306

features[3]: fast,secure,scalable
)";
    
    auto result = toon::Parser::parse_string(toon_content);
    
    if (!result) {
        std::cerr << "Parse error: " << result.error << "\n";
        return;
    }
    
    auto config = result.table;
    std::cout << "Title: " << config->get("title").as_string() << "\n";
    std::cout << "Version: " << config->get("version").as_int() << "\n";
    
    auto db = config->get("database").as_table();
    std::cout << "Database host: " << db->get("host").as_string() << "\n";
    std::cout << "Database port: " << db->get("port").as_int() << "\n";
    
    auto features = config->get("features").as_array();
    std::cout << "Features (" << features->size() << "):\n";
    for (size_t i = 0; i < features->size(); i++) {
        std::cout << "  - " << features->at(i).as_string() << "\n";
    }
}

// Example 6: Encoding, and the throwing decode() API
void example_encode() {
    std::cout << "\n=== Example 6: Encoding ===\n";

    auto users = std::make_shared<toon::Array>();
    for (auto [id, name] : {std::pair<int, const char*>{1, "Ada"}, {2, "Smith, John"}}) {
        auto user = std::make_shared<toon::Table>();
        user->insert("id", toon::Value(id));
        user->insert("name", toon::Value(name));
        users->push_back(toon::Value(user));
    }
    auto root = std::make_shared<toon::Table>();
    root->insert("users", toon::Value(users));
    root->insert("tags", toon::Value(std::make_shared<toon::Array>()));

    try {
        std::string text = toon::encode(toon::Value(root));
        std::cout << text << "\n";

        toon::EncodeOptions tabs;
        tabs.delimiter = '|';
        std::cout << "--- with '|' as the delimiter ---\n" << toon::encode(toon::Value(root), tabs) << "\n";

        // decode() throws toon::Error; a root may also be an array or a primitive
        toon::Value back = toon::decode(text);
        std::cout << "Round trip equal: " << std::boolalpha << (back == toon::Value(root)) << "\n";
        toon::decode("items[3]: 1,2");
    } catch (const toon::Error& e) {
        std::cout << "Decode error (expected): " << e.what() << "\n";
    }
}

int main() {
    std::cout << "TOON Parser Examples\n";
    std::cout << "====================\n";
    
    example_basic_parsing();
    example_safe_access();
    example_arrays();
    example_construction();
    example_parse_string();
    example_encode();
    
    return 0;
}
