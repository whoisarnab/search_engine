#pragma once

#include <cstddef>

namespace minisearch {

struct BM25Parameters {
    double k1{1.2};
    double b{0.75};
};

class BM25Ranker {
public:
    explicit BM25Ranker(BM25Parameters parameters = {});

    [[nodiscard]] double score(std::size_t term_frequency,
                               std::size_t document_frequency,
                               std::size_t document_count,
                               std::size_t document_length,
                               double average_document_length) const;

private:
    BM25Parameters parameters_;
};

class TFIDFRanker {
public:
    [[nodiscard]] double score(std::size_t term_frequency,
                               std::size_t document_frequency,
                               std::size_t document_count) const;
};

} // namespace minisearch
