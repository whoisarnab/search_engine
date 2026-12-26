#include "minisearch/text_processor.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_set>

namespace minisearch {
namespace {

struct Utf8Character {
    unsigned int codepoint;
    std::size_t length;
};

Utf8Character decode_utf8(std::string_view text, std::size_t position) {
    const auto first = static_cast<unsigned char>(text[position]);
    if (first < 0x80) return {first, 1};
    std::size_t length = 0;
    unsigned int codepoint = 0;
    if ((first & 0xe0) == 0xc0) {
        length = 2;
        codepoint = first & 0x1f;
    } else if ((first & 0xf0) == 0xe0) {
        length = 3;
        codepoint = first & 0x0f;
    } else if ((first & 0xf8) == 0xf0) {
        length = 4;
        codepoint = first & 0x07;
    } else {
        return {first, 1};
    }
    if (position + length > text.size()) return {first, 1};
    for (std::size_t offset = 1; offset < length; ++offset) {
        const auto continuation = static_cast<unsigned char>(text[position + offset]);
        if ((continuation & 0xc0) != 0x80) return {first, 1};
        codepoint = (codepoint << 6) | (continuation & 0x3f);
    }
    return {codepoint, length};
}

void append_utf8(std::string& output, unsigned int codepoint) {
    if (codepoint <= 0x7f) {
        output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7ff) {
        output.push_back(static_cast<char>(0xc0 | (codepoint >> 6)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    } else if (codepoint <= 0xffff) {
        output.push_back(static_cast<char>(0xe0 | (codepoint >> 12)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    } else {
        output.push_back(static_cast<char>(0xf0 | (codepoint >> 18)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    }
}

unsigned int lowercase_codepoint(unsigned int codepoint) {
    if ((codepoint >= 0x00c0 && codepoint <= 0x00d6) ||
        (codepoint >= 0x00d8 && codepoint <= 0x00de) ||
        (codepoint >= 0x0391 && codepoint <= 0x03a1) ||
        (codepoint >= 0x03a3 && codepoint <= 0x03ab) ||
        (codepoint >= 0x0410 && codepoint <= 0x042f)) return codepoint + 0x20;
    if (codepoint >= 0x0400 && codepoint <= 0x040f) return codepoint + 0x50;
    return codepoint;
}

bool is_unicode_separator(unsigned int codepoint) {
    return codepoint == 0x00a0 || codepoint == 0x1680 ||
           (codepoint >= 0x2000 && codepoint <= 0x206f) ||
           (codepoint >= 0x2e00 && codepoint <= 0x2e7f) ||
           (codepoint >= 0x3000 && codepoint <= 0x303f) ||
           (codepoint >= 0xfe10 && codepoint <= 0xfe1f) ||
           (codepoint >= 0xfe30 && codepoint <= 0xfe4f) ||
           (codepoint >= 0xff01 && codepoint <= 0xff0f) ||
           (codepoint >= 0xff1a && codepoint <= 0xff20) ||
           (codepoint >= 0xff3b && codepoint <= 0xff40) ||
           (codepoint >= 0xff5b && codepoint <= 0xff65);
}

bool is_stop_word(std::string_view word) {
    static const std::unordered_set<std::string_view> stop_words{
        "a", "about", "above", "after", "again", "against", "all", "am", "an", "and",
        "any", "are", "as", "at", "be", "because", "been", "before", "being", "below",
        "between", "both", "but", "by", "can", "could", "did", "do", "does", "doing",
        "down", "during", "each", "few", "for", "from", "further", "had", "has", "have",
        "having", "he", "her", "here", "hers", "herself", "him", "himself", "his", "how",
        "i", "if", "in", "into", "is", "it", "its", "itself", "just", "me", "more",
        "most", "my", "myself", "no", "nor", "not", "of", "off", "on", "once", "only",
        "or", "other", "our", "ours", "ourselves", "out", "over", "own", "same", "she",
        "should", "so", "some", "such", "than", "that", "the", "their", "theirs", "them",
        "themselves", "then", "there", "these", "they", "this", "those", "through", "to",
        "too", "under", "until", "up", "very", "was", "we", "were", "what", "when",
        "where", "which", "while", "who", "whom", "why", "with", "would", "you", "your",
        "yours", "yourself", "yourselves",
    };
    return stop_words.contains(word);
}

} // namespace

std::string TextProcessor::normalize(std::string_view text) const {
    std::string normalized;
    normalized.reserve(text.size());
    bool pending_space = false;

    for (std::size_t position = 0; position < text.size();) {
        const auto character = decode_utf8(text, position);
        position += character.length;
        const auto codepoint = character.codepoint;
        if (codepoint < 0x80 && std::isalnum(static_cast<unsigned char>(codepoint)) != 0) {
            if (pending_space && !normalized.empty()) normalized.push_back(' ');
            normalized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(codepoint))));
            pending_space = false;
        } else if (codepoint >= 0x80 && !is_unicode_separator(codepoint)) {
            if (pending_space && !normalized.empty()) normalized.push_back(' ');
            append_utf8(normalized, lowercase_codepoint(codepoint));
            pending_space = false;
        } else {
            pending_space = !normalized.empty();
        }
    }
    return normalized;
}

std::vector<std::string> TextProcessor::tokenize(std::string_view text, bool remove_stop_words) const {
    const auto normalized = normalize(text);
    std::vector<std::string> tokens;
    std::size_t position = 0;
    while (position < normalized.size()) {
        while (position < normalized.size() && normalized[position] == ' ') ++position;
        const auto start = position;
        while (position < normalized.size() && normalized[position] != ' ') ++position;
        if (start == position) continue;
        const auto token = std::string_view(normalized).substr(start, position - start);
        if (!remove_stop_words || !is_stop_word(token)) tokens.emplace_back(token);
    }
    return tokens;
}

} // namespace minisearch
