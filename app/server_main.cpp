#include "minisearch/api.hpp"
#include "minisearch/sqlite_storage.hpp"

#include <httplib.h>

#include <charconv>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#ifndef MINISEARCH_FRONTEND_DIR
#define MINISEARCH_FRONTEND_DIR "frontend"
#endif

namespace {

struct ServerConfig {
    std::string database_path{"minisearch.sqlite"};
    std::string host{"127.0.0.1"};
    std::uint16_t port{8080};
    std::string frontend_directory{MINISEARCH_FRONTEND_DIR};
};

bool parse_port(std::string_view value, std::uint16_t& port) {
    unsigned int parsed = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (value.empty() || result.ec != std::errc{} ||
        result.ptr != value.data() + value.size() || parsed == 0 || parsed > 65535)
        return false;
    port = static_cast<std::uint16_t>(parsed);
    return true;
}

void print_usage(std::ostream& output) {
    output << "Usage: minisearch-server [--db PATH] [--host ADDRESS] "
              "[--port PORT] [--web-root DIRECTORY]\n";
}

bool parse_arguments(int argc, char** argv, ServerConfig& config) {
    for (int i = 1; i < argc; ++i) {
        const std::string argument(argv[i]);
        if (argument == "--help") {
            print_usage(std::cout);
            return false;
        }
        if (i + 1 >= argc) {
            print_usage(std::cerr);
            return false;
        }
        const std::string value(argv[++i]);
        if (argument == "--db") config.database_path = value;
        else if (argument == "--host") config.host = value;
        else if (argument == "--web-root") config.frontend_directory = value;
        else if (argument == "--port") {
            if (!parse_port(value, config.port)) {
                std::cerr << "Port must be an integer from 1 to 65535.\n";
                return false;
            }
        } else {
            print_usage(std::cerr);
            return false;
        }
    }
    if (config.database_path.empty() || config.host.empty() ||
        config.frontend_directory.empty()) {
        std::cerr << "Database path, host, and web root must not be empty.\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    ServerConfig config;
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        print_usage(std::cout);
        return 0;
    }
    if (!parse_arguments(argc, argv, config)) return 2;

    try {
        minisearch::SQLiteStorage storage(config.database_path);
        const minisearch::SearchEngine search_engine(storage);
        minisearch::ApiServer api(storage, search_engine);
        httplib::Server server;
        api.register_routes(server);
        if (!server.set_mount_point("/", config.frontend_directory))
            throw std::runtime_error("could not mount frontend directory: " +
                                     config.frontend_directory);

        std::cout << "MiniSearch listening at http://" << config.host << ':'
                  << config.port << " using database " << config.database_path << '\n';
        if (!server.listen(config.host, config.port))
            throw std::runtime_error("could not bind HTTP server");
    } catch (const std::exception& error) {
        std::cerr << "MiniSearch server error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
