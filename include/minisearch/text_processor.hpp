#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace minisearch {

class TextProcessor {
public:
    [[nodiscard]] std::string normalize(std::string_view text) const;
    [[nodiscard]] std::vector<std::string> tokenize(
        std::string_view text, bool remove_stop_words = true) const;
};

} // namespace minisearch
