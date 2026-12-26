#include "minisearch/crawler/html_parser.hpp"

#include "minisearch/text_processor.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <string>
#include <unordered_map>
#include <vector>

namespace minisearch::crawler {
namespace {

bool is_space(char value) {
    return std::isspace(static_cast<unsigned char>(value)) != 0;
}

std::string lower(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return result;
}

std::string normalize_whitespace(std::string_view value) {
    std::string output;
    bool pending_space = false;
    for (const char ch : value) {
        if (is_space(ch)) {
            pending_space = !output.empty();
        } else {
            if (pending_space) output.push_back(' ');
            output.push_back(ch);
            pending_space = false;
        }
    }
    return output;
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
    } else if (codepoint <= 0x10ffff) {
        output.push_back(static_cast<char>(0xf0 | (codepoint >> 18)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
    }
}

std::string decode_entities(std::string_view value) {
    static const std::unordered_map<std::string_view, std::string_view> named_entities{
        {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"},
        {"nbsp", " "}, {"copy", "\xc2\xa9"}, {"reg", "\xc2\xae"},
        {"trade", "\xe2\x84\xa2"}, {"mdash", "\xe2\x80\x94"}, {"ndash", "\xe2\x80\x93"},
        {"hellip", "\xe2\x80\xa6"}, {"lsquo", "\xe2\x80\x98"}, {"rsquo", "\xe2\x80\x99"},
        {"ldquo", "\xe2\x80\x9c"}, {"rdquo", "\xe2\x80\x9d"}, {"euro", "\xe2\x82\xac"},
        {"pound", "\xc2\xa3"}, {"cent", "\xc2\xa2"}, {"NewLine", "\n"}, {"Tab", "\t"},
    };

    std::string output;
    output.reserve(value.size());
    for (std::size_t i = 0; i < value.size();) {
        if (value[i] != '&') {
            output.push_back(value[i++]);
            continue;
        }
        const auto end = value.find(';', i + 1);
        if (end == std::string_view::npos || end - i > 16) {
            output.push_back(value[i++]);
            continue;
        }
        const auto entity = value.substr(i + 1, end - i - 1);
        if (const auto found = named_entities.find(entity); found != named_entities.end()) {
            output.append(found->second);
        } else if (!entity.empty() && entity.front() == '#') {
            unsigned int codepoint = 0;
            const bool hex = entity.size() > 2 && (entity[1] == 'x' || entity[1] == 'X');
            const auto digits = entity.substr(hex ? 2 : 1);
            const auto result = std::from_chars(digits.data(), digits.data() + digits.size(),
                                                codepoint, hex ? 16 : 10);
            if (result.ec == std::errc{} && result.ptr == digits.data() + digits.size() &&
                codepoint <= 0x10ffff && !(codepoint >= 0xd800 && codepoint <= 0xdfff)) {
                append_utf8(output, codepoint);
            } else {
                output.append(value.substr(i, end - i + 1));
            }
        } else {
            output.append(value.substr(i, end - i + 1));
        }
        i = end + 1;
    }
    return output;
}

struct Tag {
    std::string name;
    bool closing{false};
    bool self_closing{false};
    std::unordered_map<std::string, std::string> attributes;
};

Tag parse_tag(std::string_view raw) {
    Tag tag;
    while (!raw.empty() && is_space(raw.front())) raw.remove_prefix(1);
    if (raw.empty() || raw.front() == '!' || raw.front() == '?') return tag;
    if (raw.front() == '/') {
        tag.closing = true;
        raw.remove_prefix(1);
        while (!raw.empty() && is_space(raw.front())) raw.remove_prefix(1);
    }

    std::size_t position = 0;
    while (position < raw.size() && !is_space(raw[position]) && raw[position] != '/') ++position;
    tag.name = lower(raw.substr(0, position));
    if (tag.name.empty() || tag.closing) return tag;

    auto remainder = raw.substr(position);
    while (!remainder.empty() && is_space(remainder.back())) remainder.remove_suffix(1);
    if (!remainder.empty() && remainder.back() == '/' &&
        (remainder.size() == 1 || is_space(remainder[remainder.size() - 2]))) {
        tag.self_closing = true;
        remainder.remove_suffix(1);
    }

    position = 0;
    while (position < remainder.size()) {
        while (position < remainder.size() && is_space(remainder[position])) ++position;
        const auto name_start = position;
        while (position < remainder.size() && !is_space(remainder[position]) &&
               remainder[position] != '=' && remainder[position] != '/') ++position;
        if (name_start == position) {
            ++position;
            continue;
        }
        auto name = lower(remainder.substr(name_start, position - name_start));
        while (position < remainder.size() && is_space(remainder[position])) ++position;
        std::string value;
        if (position < remainder.size() && remainder[position] == '=') {
            ++position;
            while (position < remainder.size() && is_space(remainder[position])) ++position;
            if (position < remainder.size() &&
                (remainder[position] == '"' || remainder[position] == '\'')) {
                const char quote = remainder[position++];
                const auto value_start = position;
                while (position < remainder.size() && remainder[position] != quote) ++position;
                value = decode_entities(remainder.substr(value_start, position - value_start));
                if (position < remainder.size()) ++position;
            } else {
                const auto value_start = position;
                while (position < remainder.size() && !is_space(remainder[position])) ++position;
                value = decode_entities(remainder.substr(value_start, position - value_start));
            }
        }
        tag.attributes.try_emplace(std::move(name), std::move(value));
    }
    return tag;
}

std::size_t find_tag_end(std::string_view html, std::size_t start) {
    char quote = '\0';
    for (std::size_t position = start; position < html.size(); ++position) {
        const char ch = html[position];
        if (quote != '\0') {
            if (ch == quote) quote = '\0';
        } else if (ch == '"' || ch == '\'') {
            quote = ch;
        } else if (ch == '>') {
            return position;
        }
    }
    return std::string_view::npos;
}

bool is_void_element(std::string_view name) {
    static constexpr std::array<std::string_view, 14> names{
        "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta",
        "param", "source", "track", "wbr",
    };
    return std::find(names.begin(), names.end(), name) != names.end();
}

bool is_hidden_element(const Tag& tag) {
    static constexpr std::array<std::string_view, 8> names{
        "script", "style", "noscript", "svg", "template", "iframe", "object", "canvas",
    };
    if (std::find(names.begin(), names.end(), tag.name) != names.end()) return true;
    if (tag.attributes.contains("hidden")) return true;
    if (const auto aria = tag.attributes.find("aria-hidden");
        aria != tag.attributes.end() && lower(aria->second) == "true") return true;
    if (const auto style = tag.attributes.find("style"); style != tag.attributes.end()) {
        auto normalized_style = lower(style->second);
        normalized_style.erase(std::remove_if(normalized_style.begin(), normalized_style.end(),
                                              [](unsigned char ch) {
                                                  return std::isspace(ch) != 0;
                                              }),
                               normalized_style.end());
        if (normalized_style.find("display:none") != std::string::npos ||
            normalized_style.find("visibility:hidden") != std::string::npos ||
            normalized_style.find("content-visibility:hidden") != std::string::npos) return true;
    }
    return false;
}

bool is_block_element(std::string_view name) {
    static constexpr std::array<std::string_view, 22> names{
        "address", "article", "aside", "blockquote", "br", "dd", "div", "dl", "dt",
        "fieldset", "figcaption", "figure", "footer", "form", "h1", "h2", "h3", "h4",
        "header", "hr", "li", "main",
    };
    return std::find(names.begin(), names.end(), name) != names.end() ||
           name == "nav" || name == "ol" || name == "p" || name == "pre" ||
           name == "section" || name == "table" || name == "td" || name == "th" ||
           name == "tr" || name == "ul";
}

std::string attribute_value(const Tag& tag, std::string_view name) {
    const auto found = tag.attributes.find(std::string(name));
    return found == tag.attributes.end() ? std::string{} : found->second;
}

} // namespace

ParsedHtml HtmlParser::parse(std::string_view html) const {
    ParsedHtml parsed;
    std::string visible_text;
    std::string title_text;
    std::string open_title;
    std::string open_description;
    std::vector<std::string> hidden_elements;
    bool in_head = false;
    bool in_body = true;
    bool in_title = false;

    for (std::size_t position = 0; position < html.size();) {
        if (html.substr(position, 4) == "<!--") {
            const auto end = html.find("-->", position + 4);
            position = end == std::string_view::npos ? html.size() : end + 3;
            continue;
        }
        if (html[position] != '<') {
            const auto end = html.find('<', position);
            const auto count = (end == std::string_view::npos ? html.size() : end) - position;
            if (hidden_elements.empty()) {
                const auto decoded = decode_entities(html.substr(position, count));
                if (in_title) title_text.append(decoded);
                else if (in_body) visible_text.append(decoded);
            }
            position += count;
            continue;
        }

        const auto end = find_tag_end(html, position + 1);
        if (end == std::string_view::npos) break;
        const auto tag = parse_tag(html.substr(position + 1, end - position - 1));
        if (tag.name.empty()) {
            position = end + 1;
            continue;
        }

        if (!hidden_elements.empty()) {
            if (tag.closing) {
                const auto found = std::find(hidden_elements.rbegin(), hidden_elements.rend(), tag.name);
                if (found != hidden_elements.rend()) {
                    hidden_elements.erase(found.base() - 1, hidden_elements.end());
                }
            }
            position = end + 1;
            continue;
        }

        if (tag.name == "head") {
            in_head = !tag.closing;
            in_body = tag.closing;
        } else if (tag.name == "body") {
            in_body = !tag.closing;
        } else if (!tag.closing && in_head && tag.name == "meta") {
            const auto name = lower(attribute_value(tag, "name"));
            const auto property = lower(attribute_value(tag, "property"));
            const auto content = attribute_value(tag, "content");
            if (name == "description" && parsed.meta_description.empty()) {
                parsed.meta_description = normalize_whitespace(content);
            } else if (property == "og:description" && open_description.empty()) {
                open_description = normalize_whitespace(content);
            } else if (property == "og:title" && open_title.empty()) {
                open_title = normalize_whitespace(content);
            }
        } else if (tag.name == "title") {
            in_title = !tag.closing;
        } else if (!tag.closing && in_body && tag.name == "a" && !is_hidden_element(tag)) {
            const auto href = attribute_value(tag, "href");
            if (!href.empty()) parsed.links.push_back(href);
        }

        if (!tag.closing && is_hidden_element(tag) && !is_void_element(tag.name) &&
            !tag.self_closing) {
            hidden_elements.push_back(tag.name);
            position = end + 1;
            continue;
        }

        if (in_body && !in_title &&
            (tag.closing || is_block_element(tag.name))) visible_text.push_back(' ');
        if (tag.closing && tag.name == "title") in_title = false;
        position = end + 1;
    }

    parsed.title = normalize_whitespace(title_text);
    if (parsed.title.empty()) parsed.title = std::move(open_title);
    if (parsed.meta_description.empty()) parsed.meta_description = std::move(open_description);
    parsed.text = minisearch::TextProcessor{}.normalize(visible_text);
    return parsed;
}

} // namespace minisearch::crawler
