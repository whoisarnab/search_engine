#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace minisearch::crawler {

struct ParsedHtml {
    std::string title;
    std::string meta_description;
    std::string text;
    std::vector<std::string> links;
};

class HtmlParser {
public:
    [[nodiscard]] ParsedHtml parse(std::string_view html) const;
};

} // namespace minisearch::crawler
