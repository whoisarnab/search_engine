#include "minisearch/api.hpp"

#include <httplib.h>

#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace minisearch {
namespace {

std::string json_string(std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string escaped;
    escaped.reserve(value.size() + 2);
    escaped.push_back('"');
    for (const char raw_character : value) {
        const auto character = static_cast<unsigned char>(raw_character);
        switch (character) {
        case '"': escaped += "\\\""; break;
        case '\\': escaped += "\\\\"; break;
        case '\b': escaped += "\\b"; break;
        case '\f': escaped += "\\f"; break;
        case '\n': escaped += "\\n"; break;
        case '\r': escaped += "\\r"; break;
        case '\t': escaped += "\\t"; break;
        default:
            if (character < 0x20) {
                escaped += "\\u00";
                escaped.push_back(hex[character >> 4]);
                escaped.push_back(hex[character & 0x0f]);
            } else {
                escaped.push_back(static_cast<char>(character));
            }
        }
    }
    escaped.push_back('"');
    return escaped;
}

std::string json_number(double value) {
    std::ostringstream output;
    output << std::setprecision(10) << value;
    return output.str();
}

void send_json(httplib::Response& response, int status, std::string body) {
    response.status = status;
    response.set_content(std::move(body), "application/json; charset=utf-8");
}

void send_error(httplib::Response& response, int status, std::string_view message) {
    send_json(response, status,
              "{\"error\":{\"message\":" + json_string(message) + "}}");
}

template <typename Action>
void handle_request(httplib::Response& response, Action&& action) {
    try {
        action();
    } catch (const std::invalid_argument& error) {
        send_error(response, 400, error.what());
    } catch (const std::exception& error) {
        std::cerr << "MiniSearch API error: " << error.what() << '\n';
        send_error(response, 500, "The request could not be completed.");
    }
}

std::string parameter(const httplib::Request& request, std::string_view name,
                      std::string_view fallback = {}) {
    const auto [begin, end] = request.params.equal_range(std::string(name));
    if (begin == end) return std::string(fallback);
    if (std::next(begin) != end)
        throw std::invalid_argument("query parameter '" + std::string(name) +
                                    "' must appear only once");
    return begin->second;
}

std::size_t parse_size(std::string_view value, std::string_view name) {
    std::size_t parsed = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (value.empty() || result.ec != std::errc{} ||
        result.ptr != value.data() + value.size()) {
        throw std::invalid_argument("query parameter '" + std::string(name) +
                                    "' must be a positive integer");
    }
    return parsed;
}

double parse_double(std::string_view value, std::string_view name) {
    double parsed = 0.0;
    const auto result =
        std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (value.empty() || result.ec != std::errc{} ||
        result.ptr != value.data() + value.size() || !std::isfinite(parsed)) {
        throw std::invalid_argument("query parameter '" + std::string(name) +
                                    "' must be a finite number");
    }
    return parsed;
}

void validate_search_parameters(const httplib::Request& request) {
    constexpr std::array<std::string_view, 7> allowed{
        "q", "mode", "ranking", "page", "limit", "k1", "b",
    };
    for (const auto& [name, value] : request.params) {
        (void)value;
        bool recognized = false;
        for (const auto candidate : allowed) {
            if (name == candidate) {
                recognized = true;
                break;
            }
        }
        if (!recognized)
            throw std::invalid_argument("unknown query parameter '" + name + "'");
    }
}

std::string_view mode_name(QueryMode mode) {
    return mode == QueryMode::And ? "AND" : "OR";
}

std::string_view ranking_name(RankingAlgorithm ranking) {
    return ranking == RankingAlgorithm::TFIDF ? "TFIDF" : "BM25";
}

} // namespace

ApiServer::ApiServer(const SQLiteStorage& storage, const SearchEngine& search_engine)
    : storage_(storage), search_engine_(search_engine) {}

void ApiServer::register_routes(httplib::Server& server) const {
    server.set_pre_routing_handler(
        [](const httplib::Request& request, httplib::Response& response) {
            response.set_header("Access-Control-Allow-Origin", "*");
            response.set_header("Access-Control-Allow-Methods", "GET, OPTIONS");
            response.set_header("Access-Control-Allow-Headers", "Content-Type");
            response.set_header("X-Content-Type-Options", "nosniff");
            if (request.method == "OPTIONS") {
                response.status = 204;
                return httplib::Server::HandlerResponse::Handled;
            }
            return httplib::Server::HandlerResponse::Unhandled;
        });

    server.Get("/health", [this](const httplib::Request&, httplib::Response& response) {
        handle_request(response, [&] {
            (void)storage_.indexed_document_count();
            send_json(response, 200, "{\"status\":\"ok\",\"database\":\"ready\"}");
        });
    });

    server.Get("/stats", [this](const httplib::Request&, httplib::Response& response) {
        handle_request(response, [&] {
            const auto indexed = storage_.indexed_document_count();
            const auto stored = storage_.get_all_documents().size();
            send_json(response, 200,
                      "{\"indexedDocuments\":" + std::to_string(indexed) +
                          ",\"storedDocuments\":" + std::to_string(stored) + "}");
        });
    });

    server.Get("/page", [this](const httplib::Request& request,
                               httplib::Response& response) {
        handle_request(response, [&] {
            const auto id = parameter(request, "id");
            if (id.empty()) throw std::invalid_argument("query parameter 'id' is required");
            if (id.size() > 4096)
                throw std::invalid_argument("query parameter 'id' is too long");
            const auto document = storage_.get_document(id);
            if (!document) {
                send_error(response, 404, "No indexed page exists with that ID.");
                return;
            }
            send_json(response, 200,
                      "{\"id\":" + json_string(document->url) +
                          ",\"url\":" + json_string(document->url) +
                          ",\"title\":" + json_string(document->title) +
                          ",\"description\":" + json_string(document->description) +
                          ",\"content\":" + json_string(document->content) + "}");
        });
    });

    server.Get("/search", [this](const httplib::Request& request,
                                 httplib::Response& response) {
        handle_request(response, [&] {
            validate_search_parameters(request);
            const auto query = parameter(request, "q");
            if (query.empty()) throw std::invalid_argument("query parameter 'q' is required");
            if (query.size() > 2048)
                throw std::invalid_argument("query parameter 'q' cannot exceed 2048 bytes");

            SearchOptions options;
            const auto mode = parameter(request, "mode", "OR");
            if (mode == "AND") options.mode = QueryMode::And;
            else if (mode == "OR") options.mode = QueryMode::Or;
            else throw std::invalid_argument("mode must be AND or OR");

            const auto ranking = parameter(request, "ranking", "BM25");
            if (ranking == "BM25") options.ranking = RankingAlgorithm::BM25;
            else if (ranking == "TFIDF") options.ranking = RankingAlgorithm::TFIDF;
            else throw std::invalid_argument("ranking must be BM25 or TFIDF");

            const auto page = parse_size(parameter(request, "page", "1"), "page");
            const auto limit = parse_size(parameter(request, "limit", "10"), "limit");
            if (page == 0) throw std::invalid_argument("page must be at least 1");
            if (limit == 0 || limit > 100)
                throw std::invalid_argument("limit must be between 1 and 100");

            if (request.has_param("k1"))
                options.bm25.k1 = parse_double(parameter(request, "k1"), "k1");
            if (request.has_param("b"))
                options.bm25.b = parse_double(parameter(request, "b"), "b");
            if (options.bm25.k1 < 0.0 || options.bm25.k1 > 100.0)
                throw std::invalid_argument("k1 must be between 0 and 100");
            if (options.bm25.b < 0.0 || options.bm25.b > 1.0)
                throw std::invalid_argument("b must be between 0 and 1");

            if (page - 1 > std::numeric_limits<std::size_t>::max() / limit)
                throw std::invalid_argument("page offset is too large");
            const auto offset = (page - 1) * limit;
            options.top_k = limit;

            const auto start = std::chrono::steady_clock::now();
            const auto search_page = search_engine_.search_page(query, options, offset);
            const auto elapsed = std::chrono::duration<double, std::milli>(
                                     std::chrono::steady_clock::now() - start)
                                     .count();
            const auto total_pages =
                search_page.total_results / limit +
                (search_page.total_results % limit == 0 ? 0 : 1);

            std::ostringstream body;
            body << "{\"query\":" << json_string(query)
                 << ",\"mode\":" << json_string(mode_name(options.mode))
                 << ",\"ranking\":" << json_string(ranking_name(options.ranking))
                 << ",\"resultCount\":" << search_page.total_results
                 << ",\"page\":" << page
                 << ",\"pageSize\":" << limit
                 << ",\"totalPages\":" << total_pages
                 << ",\"latencyMs\":" << json_number(elapsed)
                 << ",\"results\":[";
            for (std::size_t i = 0; i < search_page.results.size(); ++i) {
                const auto& result = search_page.results[i];
                if (i > 0) body << ',';
                body << "{\"id\":" << json_string(result.url)
                     << ",\"url\":" << json_string(result.url)
                     << ",\"title\":" << json_string(result.title)
                     << ",\"description\":" << json_string(result.description)
                     << ",\"snippet\":" << json_string(result.snippet)
                     << ",\"score\":" << json_number(result.score) << '}';
            }
            body << "]}";
            send_json(response, 200, body.str());
        });
    });

    server.set_error_handler([](const httplib::Request&, httplib::Response& response) {
        send_error(response, response.status,
                   response.status == 404 ? "The requested endpoint was not found."
                                          : "The request could not be completed.");
    });
}

} // namespace minisearch
