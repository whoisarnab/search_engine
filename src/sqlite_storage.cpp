#include "minisearch/sqlite_storage.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <cstdint>
#include <future>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace minisearch {
namespace {

[[noreturn]] void throw_database_error(sqlite3* database, std::string_view operation) {
    throw std::runtime_error(std::string(operation) + ": " + sqlite3_errmsg(database));
}

void execute_sql(sqlite3* database, const char* sql) {
    char* error = nullptr;
    const int result = sqlite3_exec(database, sql, nullptr, nullptr, &error);
    if (result == SQLITE_OK) return;
    const std::string message = error == nullptr ? sqlite3_errmsg(database) : error;
    sqlite3_free(error);
    throw std::runtime_error("SQLite execution failed: " + message);
}

class Statement {
public:
    Statement(sqlite3* database, const char* sql) : database_(database) {
        if (sqlite3_prepare_v2(database_, sql, -1, &statement_, nullptr) != SQLITE_OK) {
            sqlite3_finalize(statement_);
            statement_ = nullptr;
            throw_database_error(database_, "prepare statement");
        }
    }

    ~Statement() {
        sqlite3_finalize(statement_);
    }

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind_text(int position, std::string_view value) {
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw std::length_error("SQLite text value exceeds supported size");
        const char* data = value.empty() ? "" : value.data();
        if (sqlite3_bind_text(statement_, position, data, static_cast<int>(value.size()),
                              SQLITE_TRANSIENT) != SQLITE_OK)
            throw_database_error(database_, "bind text");
    }

    void bind_size(int position, std::size_t value) {
        if (value > static_cast<std::size_t>(std::numeric_limits<sqlite3_int64>::max()))
            throw std::overflow_error("value exceeds SQLite integer range");
        if (sqlite3_bind_int64(statement_, position, static_cast<sqlite3_int64>(value)) !=
            SQLITE_OK)
            throw_database_error(database_, "bind integer");
    }

    bool step_row() {
        const int result = sqlite3_step(statement_);
        if (result == SQLITE_ROW) return true;
        if (result == SQLITE_DONE) return false;
        throw_database_error(database_, "execute statement");
    }

    void execute() {
        if (step_row()) throw std::runtime_error("SQLite statement unexpectedly returned a row");
    }

    void reset() {
        if (sqlite3_reset(statement_) != SQLITE_OK)
            throw_database_error(database_, "reset statement");
        if (sqlite3_clear_bindings(statement_) != SQLITE_OK)
            throw_database_error(database_, "clear statement bindings");
    }

    [[nodiscard]] std::string text_column(int column) const {
        const auto* value = sqlite3_column_text(statement_, column);
        const int bytes = sqlite3_column_bytes(statement_, column);
        if (value == nullptr || bytes == 0) return {};
        return {reinterpret_cast<const char*>(value), static_cast<std::size_t>(bytes)};
    }

    [[nodiscard]] std::size_t size_column(int column) const {
        const auto value = sqlite3_column_int64(statement_, column);
        if (value < 0) throw std::runtime_error("SQLite contains a negative index statistic");
        if (static_cast<std::uint64_t>(value) >
            static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
            throw std::overflow_error("SQLite integer exceeds the platform size range");
        return static_cast<std::size_t>(value);
    }

private:
    sqlite3* database_{};
    sqlite3_stmt* statement_{};
};

class Transaction {
public:
    explicit Transaction(sqlite3* database) : database_(database) {
        execute_sql(database_, "BEGIN IMMEDIATE");
    }

    ~Transaction() {
        if (!committed_) sqlite3_exec(database_, "ROLLBACK", nullptr, nullptr, nullptr);
    }

    void commit() {
        execute_sql(database_, "COMMIT");
        committed_ = true;
    }

private:
    sqlite3* database_{};
    bool committed_{false};
};

void update_document_statistics(sqlite3* database) {
    Statement statement(
        database,
        "UPDATE index_statistics SET total_documents = "
        "(SELECT COUNT(*) FROM indexed_documents) WHERE id = 1");
    statement.execute();
}

void remove_document_postings(sqlite3* database, std::string_view url) {
    Statement remove_last_posting_terms(
        database,
        "DELETE FROM terms WHERE document_frequency = 1 "
        "AND term IN (SELECT term FROM postings WHERE url = ?1)");
    remove_last_posting_terms.bind_text(1, url);
    remove_last_posting_terms.execute();

    Statement decrement(
        database,
        "UPDATE terms SET document_frequency = document_frequency - 1 "
        "WHERE term IN (SELECT term FROM postings WHERE url = ?1)");
    decrement.bind_text(1, url);
    decrement.execute();

    Statement remove_postings(database, "DELETE FROM postings WHERE url = ?1");
    remove_postings.bind_text(1, url);
    remove_postings.execute();
}

void insert_document_postings(sqlite3* database, std::string_view url,
                              const InvertedIndex::PostingList& term_frequencies) {
    Statement insert_term(
        database,
        "INSERT INTO terms(term, document_frequency) VALUES(?1, 1) "
        "ON CONFLICT(term) DO UPDATE SET document_frequency = document_frequency + 1");
    Statement insert_posting(
        database,
        "INSERT INTO postings(term, url, term_frequency) VALUES(?1, ?2, ?3)");

    for (const auto& [term, frequency] : term_frequencies) {
        insert_term.bind_text(1, term);
        insert_term.execute();
        insert_term.reset();

        insert_posting.bind_text(1, term);
        insert_posting.bind_text(2, url);
        insert_posting.bind_size(3, frequency);
        insert_posting.execute();
        insert_posting.reset();
    }
}

void insert_or_preserve_document(sqlite3* database, std::string_view url) {
    Statement statement(
        database,
        "INSERT INTO documents(url, title, description, content) VALUES(?1, '', '', '') "
        "ON CONFLICT(url) DO NOTHING");
    statement.bind_text(1, url);
    statement.execute();
}

} // namespace

SQLiteStorage::SQLiteStorage(std::string database_path, TextProcessor text_processor)
    : text_processor_(std::move(text_processor)) {
    if (database_path.empty()) throw std::invalid_argument("database path cannot be empty");
    const int result = sqlite3_open_v2(database_path.c_str(), &database_,
                                       SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |
                                           SQLITE_OPEN_FULLMUTEX,
                                       nullptr);
    if (result != SQLITE_OK) {
        const std::string message = database_ == nullptr
                                        ? "could not allocate SQLite database handle"
                                        : sqlite3_errmsg(database_);
        if (database_ != nullptr) sqlite3_close(database_);
        database_ = nullptr;
        throw std::runtime_error("open SQLite database: " + message);
    }

    try {
        if (sqlite3_extended_result_codes(database_, 1) != SQLITE_OK)
            throw_database_error(database_, "enable extended SQLite result codes");
        if (sqlite3_busy_timeout(database_, 5000) != SQLITE_OK)
            throw_database_error(database_, "set SQLite busy timeout");
        execute_sql(database_, "PRAGMA foreign_keys = ON");
        execute_sql(
            database_,
            "CREATE TABLE IF NOT EXISTS documents ("
            "url TEXT PRIMARY KEY NOT NULL,"
            "title TEXT NOT NULL,"
            "description TEXT NOT NULL,"
            "content TEXT NOT NULL"
            ");"
            "CREATE TABLE IF NOT EXISTS indexed_documents ("
            "url TEXT PRIMARY KEY NOT NULL REFERENCES documents(url) ON DELETE CASCADE,"
            "document_length INTEGER NOT NULL CHECK(document_length >= 0)"
            ");"
            "CREATE TABLE IF NOT EXISTS terms ("
            "term TEXT PRIMARY KEY NOT NULL,"
            "document_frequency INTEGER NOT NULL CHECK(document_frequency > 0)"
            ");"
            "CREATE TABLE IF NOT EXISTS postings ("
            "term TEXT NOT NULL REFERENCES terms(term) ON DELETE CASCADE,"
            "url TEXT NOT NULL REFERENCES indexed_documents(url) ON DELETE CASCADE,"
            "term_frequency INTEGER NOT NULL CHECK(term_frequency > 0),"
            "PRIMARY KEY(term, url)"
            ");"
            "CREATE INDEX IF NOT EXISTS postings_by_url ON postings(url, term);"
            "CREATE TABLE IF NOT EXISTS index_statistics ("
            "id INTEGER PRIMARY KEY CHECK(id = 1),"
            "total_documents INTEGER NOT NULL CHECK(total_documents >= 0)"
            ");"
            "INSERT OR IGNORE INTO index_statistics(id, total_documents) VALUES(1, 0)");
    } catch (...) {
        sqlite3_close(database_);
        database_ = nullptr;
        throw;
    }
}

SQLiteStorage::~SQLiteStorage() {
    if (database_ != nullptr) sqlite3_close(database_);
}

void SQLiteStorage::upsert_document(const StoredDocument& document) {
    upsert_documents(std::span<const StoredDocument>(&document, 1), 1);
}

void SQLiteStorage::upsert_documents(const std::vector<StoredDocument>& documents,
                                     std::size_t worker_count) {
    upsert_documents(std::span<const StoredDocument>(documents.data(), documents.size()),
                     worker_count);
}

void SQLiteStorage::upsert_documents(std::span<const StoredDocument> documents,
                                     std::size_t worker_count) {
    if (worker_count == 0) throw std::invalid_argument("worker_count must be positive");
    if (documents.empty()) return;

    struct PreparedDocument {
        std::size_t length{};
        InvertedIndex::PostingList term_frequencies;
    };
    std::vector<PreparedDocument> prepared(documents.size());
    const auto prepare_range = [&](std::size_t begin, std::size_t end) {
        for (auto i = begin; i < end; ++i) {
            const auto& document = documents[i];
            if (document.url.empty())
                throw std::invalid_argument("document URL cannot be empty");
            const auto tokens = text_processor_.tokenize(document.content);
            auto& indexed = prepared[i];
            indexed.length = tokens.size();
            indexed.term_frequencies.reserve(tokens.size());
            for (const auto& token : tokens) ++indexed.term_frequencies[token];
        }
    };

    const auto workers = std::min({worker_count, documents.size(), std::size_t{32}});
    if (workers == 1) {
        prepare_range(0, documents.size());
    } else {
        std::vector<std::future<void>> jobs;
        jobs.reserve(workers);
        const auto chunk_size = documents.size() / workers;
        const auto remainder = documents.size() % workers;
        std::size_t begin = 0;
        for (std::size_t worker = 0; worker < workers; ++worker) {
            const auto count = chunk_size + (worker < remainder ? 1 : 0);
            const auto end = begin + count;
            jobs.push_back(std::async(std::launch::async, prepare_range, begin, end));
            begin = end;
        }
        for (auto& job : jobs) job.get();
    }

    Transaction transaction(database_);
    Statement save_document(
        database_,
        "INSERT INTO documents(url, title, description, content) VALUES(?1, ?2, ?3, ?4) "
        "ON CONFLICT(url) DO UPDATE SET title = excluded.title, "
        "description = excluded.description, content = excluded.content");
    Statement remove_last_posting_terms(
        database_,
        "DELETE FROM terms WHERE document_frequency = 1 "
        "AND term IN (SELECT term FROM postings WHERE url = ?1)");
    Statement decrement(
        database_,
        "UPDATE terms SET document_frequency = document_frequency - 1 "
        "WHERE term IN (SELECT term FROM postings WHERE url = ?1)");
    Statement remove_postings(database_, "DELETE FROM postings WHERE url = ?1");
    Statement save_length(
        database_,
        "INSERT INTO indexed_documents(url, document_length) VALUES(?1, ?2) "
        "ON CONFLICT(url) DO UPDATE SET document_length = excluded.document_length");
    Statement insert_term(
        database_,
        "INSERT INTO terms(term, document_frequency) VALUES(?1, 1) "
        "ON CONFLICT(term) DO UPDATE SET document_frequency = document_frequency + 1");
    Statement insert_posting(
        database_,
        "INSERT INTO postings(term, url, term_frequency) VALUES(?1, ?2, ?3)");

    for (std::size_t i = 0; i < documents.size(); ++i) {
        const auto& document = documents[i];
        const auto& indexed = prepared[i];

        save_document.bind_text(1, document.url);
        save_document.bind_text(2, document.title);
        save_document.bind_text(3, document.description);
        save_document.bind_text(4, document.content);
        save_document.execute();
        save_document.reset();

        remove_last_posting_terms.bind_text(1, document.url);
        remove_last_posting_terms.execute();
        remove_last_posting_terms.reset();
        decrement.bind_text(1, document.url);
        decrement.execute();
        decrement.reset();
        remove_postings.bind_text(1, document.url);
        remove_postings.execute();
        remove_postings.reset();

        save_length.bind_text(1, document.url);
        save_length.bind_size(2, indexed.length);
        save_length.execute();
        save_length.reset();

        for (const auto& [term, frequency] : indexed.term_frequencies) {
            insert_term.bind_text(1, term);
            insert_term.execute();
            insert_term.reset();

            insert_posting.bind_text(1, term);
            insert_posting.bind_text(2, document.url);
            insert_posting.bind_size(3, frequency);
            insert_posting.execute();
            insert_posting.reset();
        }
    }
    update_document_statistics(database_);
    transaction.commit();
}

bool SQLiteStorage::delete_document(std::string_view url) {
    Transaction transaction(database_);
    remove_document_postings(database_, url);

    Statement remove(database_, "DELETE FROM documents WHERE url = ?1");
    remove.bind_text(1, url);
    remove.execute();
    const bool deleted = sqlite3_changes(database_) != 0;
    update_document_statistics(database_);
    transaction.commit();
    return deleted;
}

std::optional<StoredDocument> SQLiteStorage::get_document(std::string_view url) const {
    Statement statement(
        database_,
        "SELECT url, title, description, content FROM documents WHERE url = ?1");
    statement.bind_text(1, url);
    if (!statement.step_row()) return std::nullopt;
    return StoredDocument{statement.text_column(0), statement.text_column(1),
                          statement.text_column(2), statement.text_column(3)};
}

std::vector<StoredDocument> SQLiteStorage::get_documents(
    const std::vector<std::string>& urls) const {
    constexpr std::size_t max_parameters = 500;
    std::vector<StoredDocument> documents;
    documents.reserve(urls.size());
    for (std::size_t begin = 0; begin < urls.size(); begin += max_parameters) {
        const auto count = std::min(max_parameters, urls.size() - begin);
        std::string sql =
            "SELECT url, title, description, content FROM documents WHERE url IN (";
        for (std::size_t i = 0; i < count; ++i) {
            if (i > 0) sql.push_back(',');
            sql += '?' + std::to_string(i + 1);
        }
        sql.push_back(')');

        Statement statement(database_, sql.c_str());
        for (std::size_t i = 0; i < count; ++i)
            statement.bind_text(static_cast<int>(i + 1), urls[begin + i]);
        while (statement.step_row()) {
            documents.push_back({statement.text_column(0), statement.text_column(1),
                                 statement.text_column(2), statement.text_column(3)});
        }
    }
    return documents;
}

std::vector<StoredDocument> SQLiteStorage::get_all_documents() const {
    Statement statement(
        database_,
        "SELECT url, title, description, content FROM documents ORDER BY url");
    std::vector<StoredDocument> documents;
    while (statement.step_row()) {
        documents.push_back({statement.text_column(0), statement.text_column(1),
                             statement.text_column(2), statement.text_column(3)});
    }
    return documents;
}

std::size_t SQLiteStorage::indexed_document_count() const {
    Statement statement(
        database_, "SELECT total_documents FROM index_statistics WHERE id = 1");
    if (!statement.step_row()) throw std::runtime_error("SQLite index statistics row is missing");
    return statement.size_column(0);
}

void SQLiteStorage::save_index(const InvertedIndex& index) {
    const auto snapshot = index.snapshot();
    Transaction transaction(database_);

    for (const auto& [url, document] : snapshot) {
        (void)document;
        insert_or_preserve_document(database_, url);
    }
    execute_sql(database_, "DELETE FROM terms");
    execute_sql(database_, "DELETE FROM indexed_documents");

    Statement insert_indexed_document(
        database_,
        "INSERT INTO indexed_documents(url, document_length) VALUES(?1, ?2)");
    for (const auto& [url, document] : snapshot) {
        insert_indexed_document.bind_text(1, url);
        insert_indexed_document.bind_size(2, document.length);
        insert_indexed_document.execute();
        insert_indexed_document.reset();
        insert_document_postings(database_, url, document.term_frequencies);
    }

    Statement save_statistics(
        database_, "UPDATE index_statistics SET total_documents = ?1 WHERE id = 1");
    save_statistics.bind_size(1, snapshot.size());
    save_statistics.execute();
    transaction.commit();
}

void SQLiteStorage::load_index(InvertedIndex& index) const {
    InvertedIndex::Snapshot snapshot;
    Statement documents(database_, "SELECT url, document_length FROM indexed_documents");
    while (documents.step_row()) {
        const auto url = documents.text_column(0);
        const auto length = documents.size_column(1);
        if (!snapshot.emplace(url, InvertedIndex::IndexedDocument{length, {}}).second)
            throw std::runtime_error("SQLite contains duplicate indexed document URLs");
    }

    Statement postings(
        database_, "SELECT term, url, term_frequency FROM postings ORDER BY term, url");
    while (postings.step_row()) {
        const auto term = postings.text_column(0);
        const auto url = postings.text_column(1);
        const auto frequency = postings.size_column(2);
        const auto document = snapshot.find(url);
        if (document == snapshot.end())
            throw std::runtime_error("SQLite posting references a missing indexed document");
        if (!document->second.term_frequencies.emplace(term, frequency).second)
            throw std::runtime_error("SQLite contains a duplicate term/document posting");
    }

    std::unordered_map<std::string, std::size_t> expected_frequencies;
    Statement terms(database_, "SELECT term, document_frequency FROM terms");
    while (terms.step_row()) {
        const auto term = terms.text_column(0);
        const auto frequency = terms.size_column(1);
        if (!expected_frequencies.emplace(term, frequency).second)
            throw std::runtime_error("SQLite contains duplicate terms");
    }

    std::unordered_map<std::string, std::size_t> actual_frequencies;
    for (const auto& [url, document] : snapshot) {
        (void)url;
        for (const auto& [term, frequency] : document.term_frequencies) {
            (void)frequency;
            ++actual_frequencies[term];
        }
    }
    if (actual_frequencies != expected_frequencies)
        throw std::runtime_error("SQLite term document frequencies do not match postings");

    Statement statistics(database_, "SELECT total_documents FROM index_statistics WHERE id = 1");
    if (!statistics.step_row() || statistics.size_column(0) != snapshot.size())
        throw std::runtime_error("SQLite document count does not match indexed documents");

    index.restore(std::move(snapshot));
}

} // namespace minisearch
