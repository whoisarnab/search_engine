#include "minisearch/search.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace minisearch {
namespace {

bool contains_phrase(const std::vector<std::string>& document_tokens,
                     const std::vector<std::string>& phrase) {
    if (phrase.size() > document_tokens.size()) return false;
    return std::search(document_tokens.begin(), document_tokens.end(),
                       phrase.begin(), phrase.end()) != document_tokens.end();
}

std::string escape_html(std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());
    for (const char character : text) {
        switch (character) {
        case '&': escaped += "&amp;"; break;
        case '<': escaped += "&lt;"; break;
        case '>': escaped += "&gt;"; break;
        case '"': escaped += "&quot;"; break;
        case '\'': escaped += "&#39;"; break;
        default: escaped.push_back(character); break;
        }
    }
    return escaped;
}

std::string make_snippet(std::string_view content,
                         const std::unordered_set<std::string>& highlight_terms,
                         const TextProcessor& text_processor) {
    const auto tokens = text_processor.tokenize(content, false);
    if (tokens.empty()) return {};

    std::size_t first_match = 0;
    while (first_match < tokens.size() && !highlight_terms.contains(tokens[first_match]))
        ++first_match;
    if (first_match == tokens.size()) first_match = 0;

    constexpr std::size_t context_words = 12;
    const auto begin = first_match > context_words ? first_match - context_words : 0;
    const auto end = std::min(tokens.size(), begin + context_words * 2 + 1);

    std::string snippet;
    for (std::size_t i = begin; i < end; ++i) {
        if (!snippet.empty()) snippet.push_back(' ');
        const auto escaped = escape_html(tokens[i]);
        if (highlight_terms.contains(tokens[i]))
            snippet += "<mark>" + escaped + "</mark>";
        else
            snippet += escaped;
    }
    if (begin > 0) snippet = "... " + snippet;
    if (end < tokens.size()) snippet += " ...";
    return snippet;
}

} // namespace

SearchEngine::SearchEngine(const SQLiteStorage& storage, TextProcessor text_processor)
    : storage_(storage), text_processor_(text_processor), index_(text_processor),
      query_processor_(text_processor) {
    storage_.load_index(index_);
}

std::vector<SearchResult> SearchEngine::search(std::string_view query,
                                               const SearchOptions& options) const {
    return search_page(query, options, 0).results;
}

SearchPage SearchEngine::search_page(std::string_view query,
                                     const SearchOptions& options,
                                     std::size_t offset) const {
    const auto parsed = query_processor_.parse(query);
    if (parsed.terms.empty() && parsed.phrases.empty()) return {};
    if (options.top_k == 0) return {};
    if (options.mode != QueryMode::And && options.mode != QueryMode::Or)
        throw std::invalid_argument("unsupported query mode");
    if (options.ranking != RankingAlgorithm::BM25 &&
        options.ranking != RankingAlgorithm::TFIDF)
        throw std::invalid_argument("unsupported ranking algorithm");

    const BM25Ranker bm25(options.bm25);
    const TFIDFRanker tfidf;
    const auto document_count = index_.document_count();
    if (document_count == 0) return {};

    std::size_t total_length = 0;
    const auto snapshot = index_.snapshot();
    for (const auto& [document_id, document] : snapshot) {
        (void)document_id;
        if (document.length > std::numeric_limits<std::size_t>::max() - total_length)
            throw std::overflow_error("total indexed document length overflows");
        total_length += document.length;
    }
    const double average_length =
        static_cast<double>(total_length) / static_cast<double>(document_count);

    std::unordered_set<std::string> candidates;
    if (options.mode == QueryMode::And) {
        bool first_term = true;
        for (const auto& term : parsed.terms) {
            const auto* postings = index_.postings(term);
            if (postings == nullptr) return {};
            if (first_term) {
                for (const auto& [document_id, frequency] : *postings) {
                    (void)frequency;
                    candidates.insert(document_id);
                }
                first_term = false;
            } else {
                for (auto candidate = candidates.begin(); candidate != candidates.end();) {
                    if (!postings->contains(*candidate))
                        candidate = candidates.erase(candidate);
                    else
                        ++candidate;
                }
            }
        }
        if (first_term) {
            for (const auto& [document_id, document] : snapshot) {
                (void)document;
                candidates.insert(document_id);
            }
        }
    } else {
        for (const auto& term : parsed.unquoted_terms) {
            const auto* postings = index_.postings(term);
            if (postings == nullptr) continue;
            for (const auto& [document_id, frequency] : *postings) {
                (void)frequency;
                candidates.insert(document_id);
            }
        }
        for (const auto& phrase : parsed.phrases) {
            bool has_indexed_term = false;
            for (const auto& term : phrase) {
                const auto* postings = index_.postings(term);
                if (postings == nullptr) continue;
                has_indexed_term = true;
                for (const auto& [document_id, frequency] : *postings) {
                    (void)frequency;
                    candidates.insert(document_id);
                }
                break;
            }
            if (!has_indexed_term) {
                for (const auto& [document_id, document] : snapshot) {
                    (void)document;
                    candidates.insert(document_id);
                }
            }
        }
    }

    std::unordered_map<std::string, StoredDocument> stored_documents;
    for (auto& document : storage_.get_all_documents()) {
        const auto url = document.url;
        stored_documents.emplace(url, std::move(document));
    }

    std::unordered_set<std::string> highlight_terms(parsed.terms.begin(),
                                                     parsed.terms.end());
    for (const auto& phrase : parsed.phrases)
        highlight_terms.insert(phrase.begin(), phrase.end());

    std::vector<SearchResult> results;
    for (const auto& [document_id, indexed_document] : snapshot) {
        if (!candidates.contains(document_id)) continue;
        const auto stored = stored_documents.find(document_id);
        if (stored == stored_documents.end()) continue;

        std::size_t matched_unquoted_terms = 0;
        for (const auto& term : parsed.unquoted_terms) {
            const auto* postings = index_.postings(term);
            if (postings != nullptr && postings->contains(document_id))
                ++matched_unquoted_terms;
        }

        const auto content_tokens = text_processor_.tokenize(stored->second.content, false);
        std::size_t matched_phrases = 0;
        for (const auto& phrase : parsed.phrases) {
            if (contains_phrase(content_tokens, phrase)) ++matched_phrases;
        }

        bool matches = false;
        switch (options.mode) {
        case QueryMode::And:
            matches = matched_phrases == parsed.phrases.size();
            for (const auto& term : parsed.terms) {
                const auto* postings = index_.postings(term);
                if (postings == nullptr || !postings->contains(document_id)) {
                    matches = false;
                    break;
                }
            }
            break;
        case QueryMode::Or:
            matches = matched_unquoted_terms > 0 || matched_phrases > 0;
            break;
        default:
            throw std::invalid_argument("unsupported query mode");
        }
        if (!matches) continue;

        double score = 0.0;
        for (const auto& term : parsed.terms) {
            const auto* postings = index_.postings(term);
            if (postings == nullptr) continue;
            const auto posting = postings->find(document_id);
            if (posting == postings->end()) continue;
            if (options.ranking == RankingAlgorithm::BM25) {
                score += bm25.score(posting->second, index_.document_frequency(term),
                                    document_count, indexed_document.length, average_length);
            } else if (options.ranking == RankingAlgorithm::TFIDF) {
                score += tfidf.score(posting->second, index_.document_frequency(term),
                                     document_count);
            } else {
                throw std::invalid_argument("unsupported ranking algorithm");
            }
        }
        results.push_back({stored->second.url, stored->second.title,
                           stored->second.description,
                           make_snippet(stored->second.content, highlight_terms, text_processor_),
                           score});
    }

    std::sort(results.begin(), results.end(),
              [](const SearchResult& left, const SearchResult& right) {
                  if (left.score != right.score) return left.score > right.score;
                  return left.url < right.url;
              });
    const auto total_results = results.size();
    if (offset >= results.size()) return {{}, total_results};
    results.erase(results.begin(), results.begin() + static_cast<std::ptrdiff_t>(offset));
    if (results.size() > options.top_k) results.resize(options.top_k);
    return {std::move(results), total_results};
}

} // namespace minisearch
