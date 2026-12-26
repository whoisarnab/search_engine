#pragma once

#include "minisearch/text_processor.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace minisearch {

struct ParsedQuery {
    std::vector<std::string> terms;
    std::vector<std::string> unquoted_terms;
    std::vector<std::vector<std::string>> phrases;
};

class QueryProcessor {
public:
    explicit QueryProcessor(TextProcessor text_processor = {});

    [[nodiscard]] ParsedQuery parse(std::string_view query) const;

private:
    TextProcessor text_processor_;
};

} // namespace minisearch
