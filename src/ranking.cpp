#include "minisearch/ranking.hpp"

#include <cmath>
#include <stdexcept>

namespace minisearch {

BM25Ranker::BM25Ranker(BM25Parameters parameters) : parameters_(parameters) {
    if (!std::isfinite(parameters_.k1) || parameters_.k1 < 0.0 ||
        !std::isfinite(parameters_.b) || parameters_.b < 0.0 || parameters_.b > 1.0) {
        throw std::invalid_argument("BM25 k1 must be non-negative and b must be in [0, 1]");
    }
}

double BM25Ranker::score(std::size_t term_frequency,
                         std::size_t document_frequency,
                         std::size_t document_count,
                         std::size_t document_length,
                         double average_document_length) const {
    if (term_frequency == 0 || document_count == 0) return 0.0;
    if (document_frequency > document_count)
        throw std::invalid_argument("document frequency cannot exceed document count");
    if (!std::isfinite(average_document_length) || average_document_length < 0.0)
        throw std::invalid_argument("average document length must be finite and non-negative");

    const double count = static_cast<double>(document_count);
    const double frequency = static_cast<double>(document_frequency);
    const double idf = std::log1p((count - frequency + 0.5) / (frequency + 0.5));
    const double average_length = average_document_length > 0.0
                                      ? average_document_length
                                      : 1.0;
    const double length_normalization =
        1.0 - parameters_.b +
        parameters_.b * static_cast<double>(document_length) / average_length;
    const double tf = static_cast<double>(term_frequency);
    const double denominator = tf + parameters_.k1 * length_normalization;
    if (denominator == 0.0) return 0.0;
    return idf * tf * (parameters_.k1 + 1.0) / denominator;
}

double TFIDFRanker::score(std::size_t term_frequency,
                          std::size_t document_frequency,
                          std::size_t document_count) const {
    if (term_frequency == 0 || document_count == 0) return 0.0;
    if (document_frequency > document_count)
        throw std::invalid_argument("document frequency cannot exceed document count");

    const double tf = 1.0 + std::log(static_cast<double>(term_frequency));
    const double idf =
        1.0 + std::log((static_cast<double>(document_count) + 1.0) /
                       (static_cast<double>(document_frequency) + 1.0));
    return tf * idf;
}

} // namespace minisearch
