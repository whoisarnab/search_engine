#include "minisearch/crawler/html_parser.hpp"
#include "minisearch/crawler/crawler.hpp"
#include "minisearch/crawler/robots.hpp"

#include <httplib.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void test_html_parser_extracts_document_content() {
    const auto parsed = minisearch::crawler::HtmlParser{}.parse(
        "<html><head><title>Quick &amp; Easy</title>"
        "<script>hidden()</script></head><body><h1>Welcome</h1>"
        "<p>A&nbsp; test &lt;page&gt;.</p><a href='/next?q=1&amp;x=2'>Next</a>"
        "<a href=\"https://example.test/a\">External</a><!--ignored--></body></html>");
    expect(parsed.title == "Quick & Easy", "decode entities in title");
    expect(parsed.text.find("welcome a test page") != std::string::npos,
           "extract normalized visible text");
    expect(parsed.text.find("hidden") == std::string::npos, "exclude script content");
    expect(parsed.links.size() == 2, "extract anchor links");
    expect(parsed.links[0] == "/next?q=1&x=2", "decode link attribute entities");
}

void test_robots_rules_and_group_selection() {
    const auto rules = minisearch::crawler::RobotsRules::parse(
        "User-agent: *\nDisallow: /private\nAllow: /private/public\n"
        "User-agent: MiniSearchBot\nDisallow: /internal\nCrawl-delay: 0.25\n",
        "MiniSearchBot/0.1");
    expect(!rules.allows("/internal/page"), "select specific crawler group");
    expect(rules.allows("/private/page"), "ignore less-specific wildcard group");
    expect(rules.crawl_delay().count() == 250, "parse fractional crawl delay");

    const auto wildcard = minisearch::crawler::RobotsRules::parse(
        "User-agent: *\nDisallow: /private\nAllow: /private/public\n"
        "Disallow: /exact$\nDisallow: /wild/*/blocked\n",
        "OtherBot");
    expect(!wildcard.allows("/private/secret"), "block matching disallow prefix");
    expect(wildcard.allows("/private/public/page"), "longest matching allow wins");
    expect(!wildcard.allows("/exact"), "support end-of-path match");
    expect(wildcard.allows("/exact/more"), "end-of-path rule is exact");
    expect(!wildcard.allows("/wild/a/b/blocked/page"), "support wildcard path match");
}

void test_crawler_rejects_non_http_seeds() {
    const auto result = minisearch::crawler::Crawler{}.crawl(
        {"ftp://example.test/file", "not a URL"});
    expect(result.pages.empty(), "do not fetch non-HTTP seeds");
    expect(result.errors.size() == 2, "report invalid seed URLs");
}

class DelayedServer {
public:
    DelayedServer(std::atomic<int>& active, std::atomic<int>& maximum,
                  std::atomic<int>& requests)
        : active_(active), maximum_(maximum), requests_(requests) {
        server_.Get("/robots.txt", [](const httplib::Request&, httplib::Response& response) {
            response.status = 404;
        });
        server_.Get("/page", [this](const httplib::Request&, httplib::Response& response) {
            requests_.fetch_add(1);
            const int current = active_.fetch_add(1) + 1;
            int observed = maximum_.load();
            while (current > observed &&
                   !maximum_.compare_exchange_weak(observed, current)) {
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
            response.set_content("<html><body>parallel crawl page</body></html>",
                                 "text/html");
            active_.fetch_sub(1);
        });
        port_ = server_.bind_to_any_port("127.0.0.1");
        expect(port_ > 0, "bind local crawler test server");
        thread_ = std::thread([this] { server_.listen_after_bind(); });
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    ~DelayedServer() {
        server_.stop();
        if (thread_.joinable()) thread_.join();
    }

    [[nodiscard]] std::string page_url(std::string_view suffix = {}) const {
        return "http://127.0.0.1:" + std::to_string(port_) + "/page" +
               std::string(suffix);
    }

private:
    std::atomic<int>& active_;
    std::atomic<int>& maximum_;
    std::atomic<int>& requests_;
    httplib::Server server_;
    int port_{};
    std::thread thread_;
};

void test_crawler_parallelizes_origins_and_serializes_same_origin() {
    std::atomic<int> active{0};
    std::atomic<int> maximum{0};
    std::atomic<int> first_requests{0};
    std::atomic<int> second_requests{0};
    DelayedServer first(active, maximum, first_requests);
    DelayedServer second(active, maximum, second_requests);

    minisearch::crawler::CrawlConfig config;
    config.max_pages = 2;
    config.max_depth = 0;
    config.default_delay = std::chrono::milliseconds(0);
    config.request_timeout = std::chrono::seconds(2);
    config.max_concurrent_requests = 2;
    const minisearch::crawler::Crawler crawler(config);
    const auto across_origins =
        crawler.crawl({first.page_url(), second.page_url()});
    expect(across_origins.pages.size() == 2 && maximum.load() == 2,
           "fetch different origins concurrently");

    active.store(0);
    maximum.store(0);
    const auto same_origin =
        crawler.crawl({first.page_url(), first.page_url("?second=1")});
    expect(same_origin.pages.size() == 2 && maximum.load() == 1,
           "serialize requests to one origin while preserving crawl delay");

    first_requests.store(0);
    second_requests.store(0);
    config.max_pages = 1;
    const auto limited =
        minisearch::crawler::Crawler(config).crawl(
            {first.page_url(), second.page_url()});
    expect(limited.pages.size() == 1 &&
               first_requests.load() + second_requests.load() == 1,
           "do not fetch beyond the crawl page limit");
}

} // namespace

int main() {
    test_html_parser_extracts_document_content();
    test_robots_rules_and_group_selection();
    test_crawler_rejects_non_http_seeds();
    test_crawler_parallelizes_origins_and_serializes_same_origin();
    std::cout << "All crawler tests passed\n";
}
