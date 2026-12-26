#include "minisearch/query_processor.hpp"
#include "minisearch/ranking.hpp"
#include "minisearch/search.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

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
                ("minisearch-search-" + std::to_string(unique) + ".sqlite");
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

void test_query_processing_and_invalid_quotes() {
    const minisearch::QueryProcessor processor;
    const auto parsed = processor.parse("The QUICK fox \"brown fox\"");
    expect(parsed.unquoted_terms.size() == 2 &&
               parsed.unquoted_terms[0] == "quick" &&
               parsed.unquoted_terms[1] == "fox",
           "normalize query terms and remove stop words");
    expect(parsed.phrases.size() == 1 && parsed.phrases[0].size() == 2 &&
               parsed.phrases[0][0] == "brown" && parsed.phrases[0][1] == "fox",
           "parse quoted phrases while preserving phrase words");
    expect(parsed.terms.size() == 3 && parsed.terms[2] == "brown",
           "collect unique terms from phrases for ranking");

    bool threw = false;
    try {
        (void)processor.parse("\"unfinished phrase");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "reject unmatched query quotes");
}

void test_bm25_and_tfidf_scores() {
    const minisearch::BM25Ranker bm25;
    const auto repeated = bm25.score(3, 2, 10, 20, 10.0);
    const auto single = bm25.score(1, 2, 10, 20, 10.0);
    const auto expected_idf = std::log1p((10.0 - 2.0 + 0.5) / (2.0 + 0.5));
    const auto expected = expected_idf * 3.0 * (1.2 + 1.0) /
                          (3.0 + 1.2 * (1.0 - 0.75 + 0.75 * 2.0));
    expect(std::abs(repeated - expected) < 1e-12,
           "compute BM25 with the configured k1 and b values");
    expect(repeated > single, "increase BM25 relevance for repeated terms");
    expect(minisearch::BM25Ranker({1.2, 0.0}).score(1, 2, 10, 2, 10.0) >
               bm25.score(1, 2, 10, 20, 10.0),
           "configure BM25 length normalization");
    expect(minisearch::TFIDFRanker{}.score(2, 1, 10) >
               minisearch::TFIDFRanker{}.score(1, 1, 10),
           "increase TF-IDF score for repeated terms");

    bool threw = false;
    try {
        (void)minisearch::BM25Ranker({1.2, 1.1});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "reject invalid BM25 parameters");
}

void test_search_modes_phrases_ranking_and_persisted_loading() {
    const TemporaryDatabase database_file;
    minisearch::SQLiteStorage storage(database_file.path().string());
    storage.upsert_document({"doc-a", "Alpha beta", "A matching phrase",
                             "alpha beta beta is here"});
    storage.upsert_document({"doc-b", "Alpha only", "A separate match",
                             "alpha has a gap before gamma"});
    storage.upsert_document({"doc-c", "Beta only", "Another match",
                             "beta and gamma appear here"});
    storage.upsert_document({"doc-d", "Quick fox", "Stop-word phrase",
                             "quick the fox jumps"});

    const minisearch::SearchEngine engine(storage);
    const auto or_results = engine.search("alpha beta");
    expect(or_results.size() == 3, "OR mode returns documents matching either term");

    minisearch::SearchOptions options;
    options.mode = minisearch::QueryMode::And;
    const auto and_results = engine.search("alpha beta", options);
    expect(and_results.size() == 1 && and_results[0].url == "doc-a",
           "AND mode excludes documents containing only one query term");

    const auto phrase_results = engine.search("\"alpha beta\"");
    expect(phrase_results.size() == 1 && phrase_results[0].url == "doc-a",
           "match quoted phrases by adjacent word positions");
    const auto stop_word_phrase = engine.search("\"quick the fox\"");
    expect(stop_word_phrase.size() == 1 && stop_word_phrase[0].url == "doc-d",
           "phrase matching includes stop words");

    options.mode = minisearch::QueryMode::And;
    const auto mixed_and = engine.search("alpha \"quick the fox\"", options);
    expect(mixed_and.empty(), "AND mode requires terms and quoted phrases to match");
    options.mode = minisearch::QueryMode::Or;
    const auto mixed_or = engine.search("alpha \"quick the fox\"", options);
    expect(mixed_or.size() == 3, "OR mode accepts an unquoted term or a phrase");

    const auto ranked = engine.search("beta");
    expect(ranked.size() == 2 && ranked[0].url == "doc-a",
           "BM25 ranks the higher term-frequency result first");
    expect(ranked[0].score > 0.0 &&
               ranked[0].snippet.find("<mark>beta</mark>") != std::string::npos,
           "return a score and highlight matched snippet terms");

    std::vector<std::future<std::size_t>> concurrent_searches;
    for (int i = 0; i < 8; ++i) {
        concurrent_searches.push_back(std::async(std::launch::async, [&engine] {
            return engine.search("beta").size();
        }));
    }
    for (auto& search : concurrent_searches)
        expect(search.get() == 2, "serve concurrent cached search requests safely");

    options.top_k = 1;
    const auto limited = engine.search("alpha beta", options);
    expect(limited.size() == 1, "limit results to top K");

    options.ranking = minisearch::RankingAlgorithm::TFIDF;
    const auto tfidf_results = engine.search("beta", options);
    expect(tfidf_results.size() == 1 && tfidf_results[0].score > 0.0,
           "support TF-IDF ranking as an alternative");

    options.top_k = 1;
    const auto second_page = engine.search_page("alpha", options, 1);
    expect(second_page.total_results == 2 && second_page.results.size() == 1,
           "return a stable total count while paging through ranked results");

    minisearch::SQLiteStorage reopened(database_file.path().string());
    const minisearch::SearchEngine reopened_engine(reopened);
    expect(reopened_engine.search("\"alpha beta\"").size() == 1,
           "load the persisted index on search-engine construction without crawling");
}

void test_empty_queries_and_empty_results() {
    const TemporaryDatabase database_file;
    minisearch::SQLiteStorage storage(database_file.path().string());
    storage.upsert_document({"doc-a", "Title", "", "some searchable text"});
    const minisearch::SearchEngine engine(storage);

    expect(engine.search("").empty(), "return no results for an empty query");
    expect(engine.search("the and").empty(), "return no results for stop-word-only queries");
    expect(engine.search("missing").empty(), "return no results for absent terms");
    bool threw = false;
    try {
        (void)engine.search("\"   \"");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "reject empty quoted phrases");
}

} // namespace

int main() {
    test_query_processing_and_invalid_quotes();
    test_bm25_and_tfidf_scores();
    test_search_modes_phrases_ranking_and_persisted_loading();
    test_empty_queries_and_empty_results();
    std::cout << "All search tests passed\n";
}
