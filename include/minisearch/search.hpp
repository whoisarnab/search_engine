#pragma once

#include "minisearch/query_processor.hpp"
#include "minisearch/ranking.hpp"
#include "minisearch/sqlite_storage.hpp"

#include <cstddef>
#include <string>
#include <string_view>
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
    const SQLiteStorage& storage_;
    TextProcessor text_processor_;
    InvertedIndex index_;
    QueryProcessor query_processor_;
};

} // namespace minisearch
