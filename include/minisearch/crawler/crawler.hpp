#pragma once

#include "minisearch/crawler/html_parser.hpp"

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace minisearch::crawler {

struct CrawlConfig {
    std::size_t max_pages{100};
    std::size_t max_depth{2};
    std::size_t max_response_bytes{2 * 1024 * 1024};
    std::size_t max_concurrent_requests{4};
    std::chrono::milliseconds request_timeout{10000};
    std::chrono::milliseconds default_delay{1000};
    std::string user_agent{"MiniSearchBot/0.1"};
};

struct CrawledPage {
    std::string url;
    std::string title;
    std::string meta_description;
    std::string text;
    std::vector<std::string> links;
    std::size_t depth{};
};

struct CrawlError {
    std::string url;
    std::string message;
};

struct CrawlResult {
    std::vector<CrawledPage> pages;
    std::vector<CrawlError> errors;
};

class Crawler {
public:
    explicit Crawler(CrawlConfig config = {});
    [[nodiscard]] CrawlResult crawl(const std::vector<std::string>& seeds) const;

private:
    CrawlConfig config_;
    HtmlParser parser_;
};

} // namespace minisearch::crawler
