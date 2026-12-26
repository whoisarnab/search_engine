#pragma once

#include "minisearch/text_processor.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace minisearch {

class InvertedIndex {
public:
    using TermFrequency = std::size_t;
    using PostingList = std::unordered_map<std::string, TermFrequency>;

    struct IndexedDocument {
        std::size_t length{};
        PostingList term_frequencies;
    };
    using Snapshot = std::unordered_map<std::string, IndexedDocument>;

    explicit InvertedIndex(TextProcessor text_processor = {});

    // Re-indexing an existing ID replaces its contents and postings.
    void add_or_update_document(std::string document_id, std::string_view text);
    [[nodiscard]] Snapshot snapshot() const;
    [[nodiscard]] const Snapshot& documents() const noexcept;
    void restore(Snapshot snapshot);

    [[nodiscard]] const PostingList* postings(std::string_view term) const;
    [[nodiscard]] std::size_t document_frequency(std::string_view term) const;
    [[nodiscard]] std::optional<std::size_t> document_length(
        std::string_view document_id) const;
    [[nodiscard]] std::size_t document_count() const noexcept;
    [[nodiscard]] std::size_t total_document_length() const noexcept;

private:
    TextProcessor text_processor_;
    std::unordered_map<std::string, PostingList> postings_;
    Snapshot documents_;
    std::size_t total_document_length_{};
};

} // namespace minisearch
