#include "minisearch/crawler/crawler.hpp"
#include "minisearch/ranking.hpp"
#include "minisearch/search.hpp"

#include <httplib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <sys/resource.h>
#include <thread>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

double peak_rss_megabytes() {
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0)
        throw std::runtime_error("could not read peak resident memory");
#if defined(__APPLE__)
    return static_cast<double>(usage.ru_maxrss) / (1024.0 * 1024.0);
#else
    return static_cast<double>(usage.ru_maxrss) / 1024.0;
#endif
}

double percentile(std::vector<double> samples, double fraction) {
    if (samples.empty()) return 0.0;
    std::sort(samples.begin(), samples.end());
    const auto index = static_cast<std::size_t>(
        std::ceil(fraction * static_cast<double>(samples.size()))) - 1;
    return samples[std::min(index, samples.size() - 1)];
}

std::vector<minisearch::StoredDocument> make_documents(std::size_t count) {
    static const std::vector<std::string> vocabulary{
        "distributed", "search", "indexing", "ranking", "retrieval", "storage",
        "crawler", "document", "query", "database", "relevance", "content",
    };
    std::vector<minisearch::StoredDocument> documents;
    documents.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::string content = "minisearch search ranking retrieval";
        for (std::size_t word = 0; word < 28; ++word) {
            content.push_back(' ');
            content += vocabulary[(i + word) % vocabulary.size()];
        }
        documents.push_back({"https://benchmark.test/" + std::to_string(i),
                             "Benchmark document " + std::to_string(i), "", std::move(content)});
    }
    return documents;
}

double benchmark_indexing(const std::vector<minisearch::StoredDocument>& documents,
                          std::size_t workers) {
    minisearch::SQLiteStorage storage(":memory:");
    const auto start = Clock::now();
    storage.upsert_documents(documents, workers);
    const auto elapsed = seconds_since(start);
    if (storage.indexed_document_count() != documents.size())
        throw std::runtime_error("bulk index benchmark did not index every document");
    return elapsed;
}

struct SearchMeasurements {
    double cold_ms{};
    double cached_p50_ms{};
    double cached_p95_ms{};
    double uncached_p50_ms{};
    double uncached_p95_ms{};
    double bm25_scores_per_second{};
};

SearchMeasurements benchmark_search(minisearch::SQLiteStorage& storage,
                                    std::size_t document_count) {
    const minisearch::SearchEngine engine(storage);
    minisearch::SearchOptions options;
    options.top_k = 20;

    const auto cold_start = Clock::now();
    const auto first = engine.search_page("minisearch ranking retrieval", options, 0);
    const double cold_ms =
        std::chrono::duration<double, std::milli>(Clock::now() - cold_start).count();
    if (first.total_results != document_count)
        throw std::runtime_error("search benchmark returned an unexpected result count");

    std::vector<double> cached_samples;
    cached_samples.reserve(100);
    for (int i = 0; i < 100; ++i) {
        const auto start = Clock::now();
        (void)engine.search_page("minisearch ranking retrieval", options, 0);
        cached_samples.push_back(
            std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }

    std::vector<double> uncached_samples;
    uncached_samples.reserve(40);
    for (int i = 0; i < 40; ++i) {
        auto uncached_options = options;
        uncached_options.bm25.k1 = 1.0 + static_cast<double>(i) / 1000.0;
        const auto start = Clock::now();
        (void)engine.search_page("minisearch ranking retrieval", uncached_options, 0);
        uncached_samples.push_back(
            std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }

    constexpr std::size_t score_iterations = 2000000;
    const minisearch::BM25Ranker ranker;
    double score_sink = 0.0;
    const auto ranking_start = Clock::now();
    for (std::size_t i = 0; i < score_iterations; ++i) {
        score_sink = score_sink + ranker.score(
            (i % 5) + 1, document_count / 2, document_count, 32, 32.0);
    }
    const double ranking_seconds = seconds_since(ranking_start);
    if (!std::isfinite(score_sink))
        throw std::runtime_error("BM25 benchmark produced a non-finite score");

    return {cold_ms, percentile(cached_samples, 0.50), percentile(cached_samples, 0.95),
            percentile(uncached_samples, 0.50), percentile(uncached_samples, 0.95),
            static_cast<double>(score_iterations) / ranking_seconds};
}

class DelayedPageServer {
public:
    DelayedPageServer() {
        server_.Get("/robots.txt", [](const httplib::Request&, httplib::Response& response) {
            response.status = 404;
        });
        server_.Get("/page", [](const httplib::Request&, httplib::Response& response) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            response.set_content("<html><body>benchmark crawl page</body></html>",
                                 "text/html");
        });
        port_ = server_.bind_to_any_port("127.0.0.1");
        if (port_ <= 0) throw std::runtime_error("could not bind local crawl benchmark server");
        thread_ = std::thread([this] { server_.listen_after_bind(); });
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    ~DelayedPageServer() {
        server_.stop();
        if (thread_.joinable()) thread_.join();
    }

    [[nodiscard]] std::string url() const {
        return "http://127.0.0.1:" + std::to_string(port_) + "/page";
    }

private:
    httplib::Server server_;
    int port_{};
    std::thread thread_;
};

double benchmark_crawl(const std::vector<std::string>& seeds, std::size_t workers) {
    minisearch::crawler::CrawlConfig config;
    config.max_pages = seeds.size();
    config.max_depth = 0;
    config.default_delay = std::chrono::milliseconds(0);
    config.max_concurrent_requests = workers;
    const auto start = Clock::now();
    const auto result = minisearch::crawler::Crawler(config).crawl(seeds);
    const auto elapsed = seconds_since(start);
    if (result.pages.size() != seeds.size())
        throw std::runtime_error("local crawl benchmark failed to fetch every page");
    return elapsed;
}

void run_crawl_benchmark() {
    constexpr std::size_t origin_count = 8;
    std::vector<std::unique_ptr<DelayedPageServer>> servers;
    servers.reserve(origin_count);
    std::vector<std::string> seeds;
    seeds.reserve(origin_count);
    for (std::size_t i = 0; i < origin_count; ++i) {
        servers.push_back(std::make_unique<DelayedPageServer>());
        seeds.push_back(servers.back()->url());
    }

    std::vector<double> serial_samples;
    std::vector<double> parallel_samples;
    for (int repeat = 0; repeat < 3; ++repeat) {
        serial_samples.push_back(benchmark_crawl(seeds, 1));
        parallel_samples.push_back(benchmark_crawl(seeds, 4));
    }
    const double serial = percentile(serial_samples, 0.50);
    const double parallel = percentile(parallel_samples, 0.50);
    std::cout << "crawl pages=" << origin_count << " origins=" << origin_count
              << " serial_pages_per_s=" << origin_count / serial
              << " concurrent_pages_per_s=" << origin_count / parallel
              << " speedup=" << serial / parallel << "x\n";
}

void run_collection_benchmark(std::size_t document_count) {
    const auto documents = make_documents(document_count);
    const double serial_index_seconds = benchmark_indexing(documents, 1);
    const double parallel_index_seconds = benchmark_indexing(documents, 4);

    minisearch::SQLiteStorage storage(":memory:");
    storage.upsert_documents(documents, 4);
    const auto search = benchmark_search(storage, document_count);

    std::cout << "documents=" << document_count
              << " index_serial_docs_per_s=" << document_count / serial_index_seconds
              << " index_4_workers_docs_per_s=" << document_count / parallel_index_seconds
              << " index_speedup=" << serial_index_seconds / parallel_index_seconds << "x"
              << " cold_search_ms=" << search.cold_ms
              << " cached_search_p50_ms=" << search.cached_p50_ms
              << " cached_search_p95_ms=" << search.cached_p95_ms
              << " uncached_search_p50_ms=" << search.uncached_p50_ms
              << " uncached_search_p95_ms=" << search.uncached_p95_ms
              << " bm25_scores_per_s=" << search.bm25_scores_per_second
              << " peak_rss_mb=" << peak_rss_megabytes() << '\n';
}

} // namespace

int main() {
    try {
        std::cout << std::fixed << std::setprecision(4);
        run_crawl_benchmark();
        for (const auto count : {std::size_t{100}, std::size_t{1000},
                                 std::size_t{10000}}) {
            run_collection_benchmark(count);
        }
    } catch (const std::exception& error) {
        std::cerr << "Benchmark failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
