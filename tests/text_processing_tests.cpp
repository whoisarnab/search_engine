#include "minisearch/crawler/html_parser.hpp"
#include "minisearch/text_processor.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void test_html_metadata_visible_text_and_links() {
    const auto parsed = minisearch::crawler::HtmlParser{}.parse(
        "<html><head><title>Quick &amp; Easy</title>"
        "<meta content='Meta &amp; Description.' name='description'>"
        "<style>.hidden { display:none }</style></head>"
        "<body><h1>Welcome</h1><p>A&nbsp; Test &lt;page&gt;."
        "<span hidden>secret words</span>"
        "<span style='display: none'>invisible style</span>"
        "<span aria-hidden='true'>assistive-only text</span>"
        "<script>hiddenScript()</script><!--hidden comment-->"
        "<a href='/next?q=1&amp;x=2'>Next</a>"
        "<a hidden href='/not-visible'>Hidden link</a>"
        "<a href=/unquoted/>Unquoted attribute</a>"
        "<div data-check='a > b'>Visible &amp; text</div></p></body></html>");

    expect(parsed.title == "Quick & Easy", "extract and decode the title");
    expect(parsed.meta_description == "Meta & Description.", "extract meta description independent of attribute order");
    expect(parsed.text == "welcome a test page next unquoted attribute visible text",
           "return normalized visible body text only");
    expect(parsed.links.size() == 2, "skip hidden hyperlinks");
    expect(parsed.links.front() == "/next?q=1&x=2", "decode anchor attributes");
    expect(parsed.links.back() == "/unquoted/", "preserve trailing slash in unquoted URL");
}

void test_html_metadata_fallback_and_malformed_attributes() {
    const auto parsed = minisearch::crawler::HtmlParser{}.parse(
        "<html><head><meta property='og:title' content='Fallback &amp; Title'>"
        "<meta property='og:description' content='  Short   summary.  '>"
        "</head><body><p title='greater > less'>Text</p></body></html>");
    expect(parsed.title == "Fallback & Title", "use Open Graph title when title element is absent");
    expect(parsed.meta_description == "Short summary.", "use Open Graph description fallback");
    expect(parsed.text == "text", "quoted greater-than does not end a tag early");
}

void test_text_normalization_and_tokenization() {
    const minisearch::TextProcessor processor;
    expect(processor.normalize("  MiXeD,\n\ttext! C++ [Search-engine] café.  ") ==
               "mixed text c search engine café",
           "lowercase, remove punctuation, and collapse whitespace");
    expect(processor.normalize("CAFÉ—MIXED") == "café mixed",
           "normalize common non-ASCII case and punctuation");

    const auto filtered = processor.tokenize(
        "The QUICK brown fox jumps over a lazy dog and searches with C++.");
    expect(filtered == std::vector<std::string>(
                           {"quick", "brown", "fox", "jumps", "lazy", "dog", "searches", "c"}),
           "tokenize normalized text and remove common stop words");

    const auto unfiltered = processor.tokenize("A, cat!", false);
    expect(unfiltered == std::vector<std::string>({"a", "cat"}),
           "allow tokenization without stop-word filtering");
    expect(processor.tokenize("... \n\t").empty(), "discard punctuation-only input");
}

} // namespace

int main() {
    test_html_metadata_visible_text_and_links();
    test_html_metadata_fallback_and_malformed_attributes();
    test_text_normalization_and_tokenization();
    std::cout << "All text-processing tests passed\n";
}
