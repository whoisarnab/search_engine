#include "minisearch/crawler/crawler.hpp"
#include "minisearch/sqlite_storage.hpp"

#include <algorithm>
#include <charconv>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

bool parse_size(const std::string& value, std::size_t& output) {
    const auto result = std::from_chars(value.data(), value.data() + value.size(), output);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size();
}

void print_usage() {
    std::cerr << "Usage: minisearch-crawl [--pages N] [--depth N] "
                 "[--concurrency N] [--db PATH] URL [URL ...]\n";
}

} // namespace

int main(int argc, char** argv) {
    minisearch::crawler::CrawlConfig config;
    std::optional<std::string> database_path;
    std::vector<std::string> seeds;
    for (int i = 1; i < argc; ++i) {
        const std::string argument(argv[i]);
        if (argument == "--db" && i + 1 < argc) {
            database_path = argv[++i];
            if (database_path->empty()) {
                print_usage();
                return 2;
            }
            continue;
        }
        if ((argument == "--pages" || argument == "--depth" ||
             argument == "--concurrency") &&
            i + 1 < argc) {
            std::size_t value = 0;
            if (!parse_size(argv[++i], value)) {
                print_usage();
                return 2;
            }
            if (argument == "--pages") config.max_pages = value;
            else if (argument == "--depth") config.max_depth = value;
            else if (value == 0) {
                print_usage();
                return 2;
            } else {
                config.max_concurrent_requests = value;
            }
        } else if (argument.starts_with("--")) {
            print_usage();
            return 2;
        } else {
            seeds.push_back(argument);
        }
    }
    if (seeds.empty()) {
        print_usage();
        return 2;
    }

    try {
        const auto result = minisearch::crawler::Crawler(config).crawl(seeds);
        if (database_path) {
            minisearch::SQLiteStorage storage(*database_path);
            std::vector<minisearch::StoredDocument> documents;
            documents.reserve(result.pages.size());
            for (const auto& page : result.pages) {
                documents.push_back(
                    {page.url, page.title, page.meta_description, page.text});
            }
            const auto hardware_threads =
                static_cast<std::size_t>(std::thread::hardware_concurrency());
            storage.upsert_documents(documents, std::min<std::size_t>(
                                                    std::max<std::size_t>(1, hardware_threads),
                                                    8));
            std::cerr << "Stored " << result.pages.size() << " crawled pages in "
                      << *database_path << '\n';
        }
        for (const auto& page : result.pages) {
            std::cout << "\n## " << page.title << "\n" << page.url << "\n"
                      << page.text << "\n";
            if (!page.meta_description.empty())
                std::cout << "Description: " << page.meta_description << '\n';
            for (const auto& link : page.links) std::cout << "  - " << link << '\n';
        }
        for (const auto& error : result.errors)
            std::cerr << "Crawl error [" << error.url << "]: " << error.message << '\n';
        return result.pages.empty() ? 1 : 0;
    } catch (const std::exception& error) {
        std::cerr << "Crawler error: " << error.what() << '\n';
        return 1;
    }
}
