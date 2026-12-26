#include "minisearch/inverted_index.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void test_indexing_and_repeated_words() {
    minisearch::InvertedIndex index;
    index.add_or_update_document("doc-1", "Search search engines!");

    const auto* search_postings = index.postings("search");
    expect(search_postings != nullptr, "index normalized terms");
    expect(search_postings->size() == 1, "store one posting per document and term");
    expect(search_postings->at("doc-1") == 2, "store repeated-term frequency");
    expect(index.document_frequency("search") == 1, "count documents containing a term");
    expect(index.document_length("doc-1") == 3, "store indexed document token count");
    expect(index.document_count() == 1, "count indexed documents");
    expect(index.total_document_length() == 3, "track total indexed document length");
}

void test_multiple_documents_and_text_processor_integration() {
    minisearch::InvertedIndex index;
    index.add_or_update_document("doc-1", "The QUICK fox");
    index.add_or_update_document("doc-2", "quick brown fox fox");

    const auto* quick_postings = index.postings("quick");
    expect(quick_postings != nullptr && quick_postings->size() == 2,
           "index shared terms in multiple documents");
    expect(index.document_frequency("fox") == 2,
           "document frequency counts documents, not occurrences");
    expect(index.postings("the") == nullptr, "use TextProcessor stop-word filtering");
    expect(index.document_length("doc-2") == 4, "count token occurrences per document");
    expect(index.document_count() == 2, "track multiple documents");
}

void test_empty_documents() {
    minisearch::InvertedIndex index;
    index.add_or_update_document("empty", "");

    expect(index.document_count() == 1, "count documents with no indexed terms");
    expect(index.document_length("empty") == 0, "store zero length for empty token set");
    expect(index.postings("the") == nullptr, "do not create postings for filtered terms");
    expect(!index.document_length("missing").has_value(),
           "distinguish missing documents from empty documents");
}

void test_updates_replace_old_postings_without_duplicates() {
    minisearch::InvertedIndex index;
    index.add_or_update_document("doc-1", "old shared shared");
    index.add_or_update_document("doc-2", "shared");
    index.add_or_update_document("doc-1", "new shared");

    expect(index.document_count() == 2, "updating an ID does not add a document");
    expect(index.document_length("doc-1") == 2, "update document length");
    expect(index.total_document_length() == 3, "update total length when replacing a document");
    expect(index.postings("old") == nullptr, "remove terms no longer in updated document");
    expect(index.document_frequency("shared") == 2,
           "retain document frequency without duplicate entries");
    expect(index.postings("shared")->at("doc-1") == 1,
           "replace the updated document term frequency");
    expect(index.postings("new")->at("doc-1") == 1, "index replacement terms");

    index.add_or_update_document("doc-1", "");
    expect(index.document_count() == 2, "retain updated documents with no terms");
    expect(index.document_length("doc-1") == 0, "update length to zero");
    expect(index.total_document_length() == 1, "subtract replaced document length");
    expect(index.postings("new") == nullptr, "remove all postings when updated to empty");
    expect(index.document_frequency("shared") == 1,
           "recalculate frequency after updating to empty");
}

} // namespace

int main() {
    test_indexing_and_repeated_words();
    test_multiple_documents_and_text_processor_integration();
    test_empty_documents();
    test_updates_replace_old_postings_without_duplicates();
    std::cout << "All inverted-index tests passed\n";
}
