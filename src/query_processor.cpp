#include "minisearch/query_processor.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace minisearch {

QueryProcessor::QueryProcessor(TextProcessor text_processor)
    : text_processor_(std::move(text_processor)) {}

ParsedQuery QueryProcessor::parse(std::string_view query) const {
    ParsedQuery parsed;
    std::size_t position = 0;

    const auto append_unquoted_terms = [&parsed](const std::vector<std::string>& terms) {
        for (const auto& term : terms) {
            parsed.unquoted_terms.push_back(term);
            if (std::find(parsed.terms.begin(), parsed.terms.end(), term) ==
                parsed.terms.end()) {
                parsed.terms.push_back(term);
            }
        }
    };

    while (position < query.size()) {
        if (query[position] != '"') {
            const auto quote = query.find('"', position);
            const auto end = quote == std::string_view::npos ? query.size() : quote;
            const auto terms = text_processor_.tokenize(query.substr(position, end - position));
            append_unquoted_terms(terms);
            position = end;
            continue;
        }

        const auto close_quote = query.find('"', position + 1);
        if (close_quote == std::string_view::npos)
            throw std::invalid_argument("query contains an unmatched quote");

        auto phrase = text_processor_.tokenize(
            query.substr(position + 1, close_quote - position - 1), false);
        if (phrase.empty()) throw std::invalid_argument("query contains an empty phrase");

        const auto indexed_terms = text_processor_.tokenize(
            query.substr(position + 1, close_quote - position - 1));
        for (const auto& term : indexed_terms) {
            if (std::find(parsed.terms.begin(), parsed.terms.end(), term) ==
                parsed.terms.end()) {
                parsed.terms.push_back(term);
            }
        }
        parsed.phrases.push_back(std::move(phrase));
        position = close_quote + 1;
    }

    return parsed;
}

} // namespace minisearch
