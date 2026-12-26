#pragma once

#include "minisearch/inverted_index.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3;

namespace minisearch {

struct StoredDocument {
    std::string url;
    std::string title;
    std::string description;
    std::string content;
};

class SQLiteStorage {
public:
    explicit SQLiteStorage(std::string database_path, TextProcessor text_processor = {});
    ~SQLiteStorage();

    SQLiteStorage(const SQLiteStorage&) = delete;
    SQLiteStorage& operator=(const SQLiteStorage&) = delete;
    SQLiteStorage(SQLiteStorage&&) = delete;
    SQLiteStorage& operator=(SQLiteStorage&&) = delete;

    void upsert_document(const StoredDocument& document);
    void upsert_documents(const std::vector<StoredDocument>& documents,
                          std::size_t worker_count = 1);
    [[nodiscard]] bool delete_document(std::string_view url);
    [[nodiscard]] std::optional<StoredDocument> get_document(std::string_view url) const;
    [[nodiscard]] std::vector<StoredDocument> get_documents(
        const std::vector<std::string>& urls) const;
    [[nodiscard]] std::vector<StoredDocument> get_all_documents() const;
    [[nodiscard]] std::size_t indexed_document_count() const;

    void save_index(const InvertedIndex& index);
    void load_index(InvertedIndex& index) const;

private:
    void upsert_documents(std::span<const StoredDocument> documents,
                          std::size_t worker_count);

    sqlite3* database_{};
    TextProcessor text_processor_;
};

} // namespace minisearch
