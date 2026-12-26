#include "minisearch/sqlite_storage.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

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
                ("minisearch-storage-" + std::to_string(unique) + ".sqlite");
    }

    ~TemporaryDatabase() {
        std::error_code error;
        std::filesystem::remove(path_, error);
        std::filesystem::remove(path_.string() + "-journal", error);
        std::filesystem::remove(path_.string() + "-wal", error);
        std::filesystem::remove(path_.string() + "-shm", error);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

void test_document_persistence_updates_deletion_and_reopening() {
    const TemporaryDatabase database_file;
    {
        minisearch::SQLiteStorage storage(database_file.path().string());
        storage.upsert_document(
            {"https://example.test/one", "First title", "First summary",
             "alpha shared shared"});
        storage.upsert_document(
            {"https://example.test/two", "Second title", "Second summary",
             "alpha shared"});

        expect(storage.get_all_documents().size() == 2, "insert and retrieve multiple documents");
        expect(storage.indexed_document_count() == 2, "persist total indexed document count");

        storage.upsert_document(
            {"https://example.test/one", "Updated title", "Updated summary",
             "new shared shared"});
        const auto updated = storage.get_document("https://example.test/one");
        expect(updated.has_value() && updated->title == "Updated title" &&
                   updated->description == "Updated summary" &&
                   updated->content == "new shared shared",
               "update document metadata and content for an existing URL");
        expect(storage.get_all_documents().size() == 2,
               "a duplicate URL updates rather than duplicates the document");

        minisearch::InvertedIndex index;
        storage.load_index(index);
        expect(index.document_count() == 2, "load all persisted indexed documents");
        expect(index.postings("alpha")->size() == 1,
               "remove old terms from the updated document");
        expect(index.postings("new")->at("https://example.test/one") == 1,
               "persist updated terms and term frequencies");
        expect(index.postings("shared")->at("https://example.test/one") == 2,
               "persist repeated-term frequencies");
        expect(index.document_length("https://example.test/one") == 3,
               "persist document lengths");
    }

    {
        minisearch::SQLiteStorage reopened(database_file.path().string());
        const auto persisted = reopened.get_document("https://example.test/one");
        expect(persisted.has_value() && persisted->content == "new shared shared",
               "reopen the database and retrieve document content");

        minisearch::InvertedIndex index;
        reopened.load_index(index);
        expect(index.document_count() == 2, "reopen and load the complete index");
        expect(index.document_frequency("shared") == 2,
               "persist document frequency across database reopening");

        expect(reopened.delete_document("https://example.test/two"),
               "delete an existing document");
        expect(!reopened.delete_document("https://example.test/two"),
               "report deletion of a missing document");
        expect(!reopened.get_document("https://example.test/two").has_value(),
               "deleted documents are no longer retrievable");
        expect(reopened.indexed_document_count() == 1,
               "update total indexed document count after deletion");

        reopened.load_index(index);
        expect(index.document_count() == 1, "remove deleted document from loaded index");
        expect(index.document_frequency("alpha") == 0,
               "remove terms that no longer have postings");
        expect(index.document_frequency("shared") == 1,
               "update term document frequency after deletion");
    }
}

void test_save_and_load_complete_index_snapshot() {
    const TemporaryDatabase database_file;
    minisearch::SQLiteStorage storage(database_file.path().string());

    minisearch::InvertedIndex original;
    original.add_or_update_document("https://example.test/a", "one one two");
    original.add_or_update_document("https://example.test/b", "two three");
    storage.save_index(original);

    minisearch::InvertedIndex restored;
    storage.load_index(restored);
    expect(restored.document_count() == 2, "save and restore all indexed documents");
    expect(restored.document_length("https://example.test/a") == 3,
           "restore document length from index snapshot");
    expect(restored.postings("one")->at("https://example.test/a") == 2,
           "restore term frequencies from index snapshot");
    expect(restored.document_frequency("two") == 2,
           "restore term document frequency from index snapshot");

    storage.save_index(minisearch::InvertedIndex{});
    storage.load_index(restored);
    expect(restored.document_count() == 0, "replace persisted state with an empty index");
}

void test_parallel_bulk_upserts_and_candidate_document_lookup() {
    const TemporaryDatabase database_file;
    minisearch::SQLiteStorage storage(database_file.path().string());
    const std::vector<minisearch::StoredDocument> documents{
        {"doc-a", "First", "", "shared alpha alpha"},
        {"doc-b", "Second", "", "shared beta"},
        {"doc-c", "Third", "", "shared gamma"},
    };
    storage.upsert_documents(documents, 2);

    expect(storage.indexed_document_count() == 3,
           "bulk indexing commits the whole document collection");
    expect(storage.get_documents({"doc-c", "missing", "doc-a"}).size() == 2,
           "load selected documents in a bounded batch query");
    minisearch::InvertedIndex index;
    storage.load_index(index);
    expect(index.document_frequency("shared") == 3 &&
               index.postings("alpha")->at("doc-a") == 2,
           "bulk indexing preserves document and term frequencies");

    bool threw = false;
    try {
        storage.upsert_documents(documents, 0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw && storage.indexed_document_count() == 3,
           "reject a zero-worker bulk index without changing persisted documents");
}

void test_database_open_errors_are_reported() {
    const TemporaryDatabase database_file;
    const auto invalid_path = database_file.path().parent_path() /
                             (database_file.path().filename().string() + ".missing") /
                             "database.sqlite";
    bool threw = false;
    try {
        minisearch::SQLiteStorage storage(invalid_path.string());
    } catch (const std::runtime_error&) {
        threw = true;
    }
    expect(threw, "report SQLite open failures instead of silently accepting them");
}

} // namespace

int main() {
    test_document_persistence_updates_deletion_and_reopening();
    test_save_and_load_complete_index_snapshot();
    test_parallel_bulk_upserts_and_candidate_document_lookup();
    test_database_open_errors_are_reported();
    std::cout << "All SQLite storage tests passed\n";
}
