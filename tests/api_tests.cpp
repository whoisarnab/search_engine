#include "minisearch/api.hpp"

#include <httplib.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

class TemporaryDatabase {
public:
    TemporaryDatabase() {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("minisearch-api-" + std::to_string(unique) + ".sqlite");
    }

    ~TemporaryDatabase() {
        std::error_code error;
        std::filesystem::remove(path_, error);
        std::filesystem::remove(path_.string() + "-journal", error);
        std::filesystem::remove(path_.string() + "-wal", error);
        std::filesystem::remove(path_.string() + "-shm", error);
    }

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

void test_api_endpoints_validation_and_cors() {
    const TemporaryDatabase database_file;
    minisearch::SQLiteStorage storage(database_file.path().string());
    storage.upsert_document(
        {"doc-a", "Title \"one\"\nline", "A first page", "alpha beta"});
    storage.upsert_document({"doc-b", "Second title", "A second page", "alpha gamma"});
    const minisearch::SearchEngine search_engine(storage);
    minisearch::ApiServer api(storage, search_engine);

    httplib::Server server;
    api.register_routes(server);
    const int port = server.bind_to_any_port("127.0.0.1");
    expect(port > 0, "bind API server to an available local port");
    std::thread server_thread([&server] { server.listen_after_bind(); });
    httplib::Client client("127.0.0.1", port);
    client.set_connection_timeout(1, 0);
    client.set_read_timeout(2, 0);

    httplib::Result health;
    for (int attempt = 0; attempt < 100 && !health; ++attempt) {
        health = client.Get("/health");
        if (!health) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    expect(health && health->status == 200 &&
               health->body.find("\"status\":\"ok\"") != std::string::npos,
           "health endpoint confirms the database is ready");
    expect(health->get_header_value("Access-Control-Allow-Origin") == "*",
           "apply CORS headers to API responses");

    const auto stats = client.Get("/stats");
    expect(stats && stats->status == 200 &&
               stats->body.find("\"indexedDocuments\":2") != std::string::npos,
           "stats endpoint reports indexed documents");

    const auto search =
        client.Get("/search?q=alpha%20beta&mode=AND&ranking=BM25&limit=1&k1=1.5&b=0.7");
    expect(search && search->status == 200 &&
               search->body.find("\"resultCount\":1") != std::string::npos &&
               search->body.find("\"totalPages\":1") != std::string::npos &&
               search->body.find("\"score\":") != std::string::npos,
           "search endpoint returns structured, ranked JSON");
    const auto second_page =
        client.Get("/search?q=alpha&ranking=TFIDF&limit=1&page=2");
    expect(second_page && second_page->status == 200 &&
               second_page->body.find("\"resultCount\":2") != std::string::npos &&
               second_page->body.find("\"page\":2") != std::string::npos &&
               second_page->body.find("\"totalPages\":2") != std::string::npos,
           "search endpoint returns correct total counts and pagination");

    const auto page = client.Get("/page?id=doc-a");
    expect(page && page->status == 200 &&
               page->body.find("Title \\\"one\\\"\\nline") != std::string::npos &&
               page->body.find("\"content\":\"alpha beta\"") != std::string::npos,
           "page endpoint returns JSON-escaped stored document data");
    const auto missing_page = client.Get("/page?id=missing");
    expect(missing_page && missing_page->status == 404,
           "report missing document IDs as 404");
    const auto missing_id = client.Get("/page");
    expect(missing_id && missing_id->status == 400,
           "require a document ID on the page endpoint");

    const auto invalid_mode = client.Get("/search?q=alpha&mode=XOR");
    expect(invalid_mode && invalid_mode->status == 400 &&
               invalid_mode->body.find("\"error\"") != std::string::npos,
           "return a structured validation error for unsupported query modes");
    const auto invalid_limit = client.Get("/search?q=alpha&limit=0");
    expect(invalid_limit && invalid_limit->status == 400,
           "reject invalid result limits");
    const auto invalid_bm25 = client.Get("/search?q=alpha&b=1.5");
    expect(invalid_bm25 && invalid_bm25->status == 400,
           "reject invalid BM25 parameters");
    const auto empty_bm25 = client.Get("/search?q=alpha&k1=");
    expect(empty_bm25 && empty_bm25->status == 400,
           "reject empty BM25 parameter values");
    const auto unknown_parameter = client.Get("/search?q=alpha&limt=10");
    expect(unknown_parameter && unknown_parameter->status == 400,
           "reject misspelled search parameters");
    const auto missing_query = client.Get("/search");
    expect(missing_query && missing_query->status == 400,
           "require the search query parameter");
    const auto missing_route = client.Get("/not-an-endpoint");
    expect(missing_route && missing_route->status == 404 &&
               missing_route->body.find("\"error\"") != std::string::npos,
           "return structured JSON for unknown API routes");

    httplib::Headers headers{{"Origin", "http://localhost:5173"}};
    const auto preflight = client.Options("/search", headers);
    expect(preflight && preflight->status == 204 &&
               preflight->get_header_value("Access-Control-Allow-Methods").find("GET") !=
                   std::string::npos,
           "support browser CORS preflight requests");

    server.stop();
    server_thread.join();
}

} // namespace

int main() {
    test_api_endpoints_validation_and_cors();
    std::cout << "All API tests passed\n";
}
