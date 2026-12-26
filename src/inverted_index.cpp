#include "minisearch/inverted_index.hpp"

#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace minisearch {

InvertedIndex::InvertedIndex(TextProcessor text_processor)
    : text_processor_(std::move(text_processor)) {}

void InvertedIndex::add_or_update_document(std::string document_id,
                                           std::string_view text) {
    if (document_id.empty()) throw std::invalid_argument("document_id cannot be empty");

    const auto tokens = text_processor_.tokenize(text);
    PostingList term_frequencies;
    term_frequencies.reserve(tokens.size());
    for (const auto& token : tokens) ++term_frequencies[token];

    if (const auto existing = documents_.find(document_id); existing != documents_.end()) {
        for (const auto& [term, frequency] : existing->second.term_frequencies) {
            (void)frequency;
            const auto posting_list = postings_.find(term);
            posting_list->second.erase(document_id);
            if (posting_list->second.empty()) postings_.erase(posting_list);
        }
    }

    const auto document_length = tokens.size();
    documents_.insert_or_assign(
        document_id, IndexedDocument{document_length, std::move(term_frequencies)});
    const auto& indexed_document = documents_.at(document_id);
    for (const auto& [term, frequency] : indexed_document.term_frequencies) {
        postings_[term].insert_or_assign(document_id, frequency);
    }
}

InvertedIndex::Snapshot InvertedIndex::snapshot() const {
    return documents_;
}

void InvertedIndex::restore(Snapshot snapshot) {
    std::unordered_map<std::string, PostingList> postings;
    for (const auto& [document_id, document] : snapshot) {
        if (document_id.empty()) throw std::invalid_argument("document_id cannot be empty");

        std::size_t length = 0;
        for (const auto& [term, frequency] : document.term_frequencies) {
            if (term.empty() || frequency == 0)
                throw std::invalid_argument("snapshot terms and frequencies must be valid");
            if (frequency > std::numeric_limits<std::size_t>::max() - length)
                throw std::invalid_argument("snapshot document length overflows");
            length += frequency;
            postings[term].emplace(document_id, frequency);
        }
        if (length != document.length)
            throw std::invalid_argument("snapshot document length does not match term frequencies");
    }

    documents_.swap(snapshot);
    postings_.swap(postings);
}

const InvertedIndex::PostingList* InvertedIndex::postings(std::string_view term) const {
    const auto found = postings_.find(std::string(term));
    return found == postings_.end() ? nullptr : &found->second;
}

std::size_t InvertedIndex::document_frequency(std::string_view term) const {
    const auto* term_postings = postings(term);
    return term_postings == nullptr ? 0 : term_postings->size();
}

std::optional<std::size_t> InvertedIndex::document_length(
    std::string_view document_id) const {
    const auto found = documents_.find(std::string(document_id));
    if (found == documents_.end()) return std::nullopt;
    return found->second.length;
}

std::size_t InvertedIndex::document_count() const noexcept {
    return documents_.size();
}

} // namespace minisearch
