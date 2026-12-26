#pragma once

#include "minisearch/query_processor.hpp"
#include "minisearch/ranking.hpp"
#include "minisearch/sqlite_storage.hpp"

#include <chrono>
#include <cstddef>
#include <list>
#include <mutex>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace minisearch {

enum class QueryMode {
    Or,
    And,
};

enum class RankingAlgorithm {
    BM25,
    TFIDF,
};

struct SearchOptions {
    QueryMode mode{QueryMode::Or};
    RankingAlgorithm ranking{RankingAlgorithm::BM25};
    BM25Parameters bm25;
    std::size_t top_k{10};
};

struct SearchResult {
    std::string url;
    std::string title;
    std::string description;
    std::string snippet;
    double score{};
};

struct SearchPage {
    std::vector<SearchResult> results;
    std::size_t total_results{};
};

class SearchEngine {
public:
    explicit SearchEngine(const SQLiteStorage& storage,
                          TextProcessor text_processor = {});

    [[nodiscard]] std::vector<SearchResult> search(
        std::string_view query, const SearchOptions& options = {}) const;
    [[nodiscard]] SearchPage search_page(
        std::string_view query, const SearchOptions& options, std::size_t offset) const;

private:
    struct CacheKey {
        std::string query;
        QueryMode mode{};
        RankingAlgorithm ranking{};
        double k1{};
        double b{};
        std::size_t top_k{};
        std::size_t offset{};

        bool operator==(const CacheKey&) const = default;
    };

    struct CacheKeyHash {
        [[nodiscard]] std::size_t operator()(const CacheKey& key) const noexcept;
    };

    struct CacheEntry {
        CacheKey key;
        SearchPage page;
        std::chrono::steady_clock::time_point cached_at;
    };

    struct CacheState {
        std::mutex mutex;
        std::list<CacheEntry> entries;
        std::unordered_map<CacheKey, std::list<CacheEntry>::iterator, CacheKeyHash>
            lookup;
    };

    const SQLiteStorage& storage_;
    TextProcessor text_processor_;
    InvertedIndex index_;
    QueryProcessor query_processor_;
    std::shared_ptr<CacheState> cache_{std::make_shared<CacheState>()};
};

} // namespace minisearch
