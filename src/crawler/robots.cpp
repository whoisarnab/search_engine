#include "minisearch/crawler/robots.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace minisearch::crawler {
namespace {

std::string trim(std::string value) {
    const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    }).base();
    return first < last ? std::string(first, last) : std::string{};
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool agent_matches(std::string_view rule_agent, std::string_view user_agent) {
    const auto normalized_rule = lower(std::string(rule_agent));
    const auto normalized_agent = lower(std::string(user_agent));
    if (normalized_rule == "*") return true;
    const auto product_end = normalized_agent.find_first_of("/ ");
    const auto product = normalized_agent.substr(0, product_end);
    return !product.empty() && product.find(normalized_rule) != std::string::npos;
}

bool path_matches(std::string_view pattern, std::string_view path, bool anchored) {
    std::size_t pattern_position = 0;
    std::size_t path_position = 0;
    std::size_t wildcard_position = std::string_view::npos;
    std::size_t retry_path_position = 0;

    while (true) {
        if (pattern_position == pattern.size()) return !anchored || path_position == path.size();
        if (pattern[pattern_position] == '*') {
            wildcard_position = pattern_position++;
            retry_path_position = path_position;
        } else if (path_position < path.size() && pattern[pattern_position] == path[path_position]) {
            ++pattern_position;
            ++path_position;
        } else if (wildcard_position != std::string_view::npos) {
            pattern_position = wildcard_position + 1;
            path_position = ++retry_path_position;
            if (path_position > path.size()) return false;
        } else {
            return false;
        }
    }
}

} // namespace

RobotsRules RobotsRules::parse(std::string_view content, std::string_view user_agent) {
    struct Group {
        std::vector<std::string> agents;
        std::vector<Rule> rules;
        std::chrono::milliseconds delay{0};
        bool has_directive{false};
    };

    std::vector<Group> groups;
    Group current;
    std::size_t order = 0;
    auto flush = [&] {
        if (!current.agents.empty()) groups.push_back(std::move(current));
        current = Group{};
    };

    std::istringstream input{std::string(content)};
    std::string line;
    while (std::getline(input, line)) {
        if (const auto comment = line.find('#'); comment != std::string::npos) line.resize(comment);
        line = trim(std::move(line));
        if (line.empty()) continue;
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const auto directive = lower(trim(line.substr(0, colon)));
        const auto value = trim(line.substr(colon + 1));
        if (directive == "user-agent") {
            if (current.has_directive) flush();
            current.agents.push_back(value);
        } else if (!current.agents.empty()) {
            current.has_directive = true;
            if (directive == "allow" || directive == "disallow") {
                if (!value.empty()) current.rules.push_back(Rule{value, directive == "allow", order++});
            } else if (directive == "crawl-delay") {
                try {
                    const double seconds = std::stod(value);
                    if (std::isfinite(seconds) && seconds >= 0.0 && seconds <= 86400.0)
                        current.delay = std::chrono::milliseconds(
                            static_cast<std::chrono::milliseconds::rep>(seconds * 1000.0));
                } catch (const std::exception&) {
                    // Invalid optional directives are ignored.
                }
            }
        }
    }
    flush();

    std::vector<const Group*> matching;
    std::size_t best_agent_match = 0;
    for (const auto& group : groups) {
        std::size_t group_match = 0;
        for (const auto& agent : group.agents) {
            if (agent == "*") group_match = std::max(group_match, std::size_t{1});
            else if (agent_matches(agent, user_agent))
                group_match = std::max(group_match, lower(agent).size() + 1);
        }
        if (group_match > best_agent_match) {
            best_agent_match = group_match;
            matching.clear();
        }
        if (group_match != 0 && group_match == best_agent_match) matching.push_back(&group);
    }

    RobotsRules result;
    for (const auto* group : matching) {
        result.rules_.insert(result.rules_.end(), group->rules.begin(), group->rules.end());
        result.crawl_delay_ = std::max(result.crawl_delay_, group->delay);
    }
    return result;
}

bool RobotsRules::allows(std::string_view path) const {
    const Rule* best = nullptr;
    for (const auto& rule : rules_) {
        const auto pattern = std::string_view(rule.path);
        const bool terminal_wildcard = !pattern.empty() && pattern.back() == '$';
        const auto matcher = terminal_wildcard ? pattern.substr(0, pattern.size() - 1) : pattern;
        if (!path_matches(matcher, path, terminal_wildcard)) continue;
        const auto specificity = static_cast<std::size_t>(
            std::count_if(matcher.begin(), matcher.end(), [](char ch) { return ch != '*'; }));
        const auto best_specificity = best
            ? static_cast<std::size_t>(std::count_if(best->path.begin(), best->path.end(), [](char ch) {
                  return ch != '*' && ch != '$';
              }))
            : 0;
        if (!best || specificity > best_specificity ||
            (specificity == best_specificity && rule.allow && !best->allow) ||
            (specificity == best_specificity && rule.allow == best->allow && rule.order < best->order)) {
            best = &rule;
        }
    }
    return !best || best->allow;
}

std::chrono::milliseconds RobotsRules::crawl_delay() const noexcept {
    return crawl_delay_;
}

} // namespace minisearch::crawler
