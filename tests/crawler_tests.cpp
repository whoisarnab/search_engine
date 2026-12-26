#include "minisearch/crawler/html_parser.hpp"
#include "minisearch/crawler/crawler.hpp"
#include "minisearch/crawler/robots.hpp"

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

} // namespace

int main() {
    test_html_parser_extracts_document_content();
    test_robots_rules_and_group_selection();
    test_crawler_rejects_non_http_seeds();
    std::cout << "All crawler tests passed\n";
}
