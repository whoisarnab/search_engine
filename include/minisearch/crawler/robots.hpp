#pragma once

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

namespace minisearch::crawler {

class RobotsRules {
public:
    static RobotsRules parse(std::string_view content, std::string_view user_agent);

    [[nodiscard]] bool allows(std::string_view path) const;
    [[nodiscard]] std::chrono::milliseconds crawl_delay() const noexcept;

private:
    struct Rule {
        std::string path;
        bool allow{};
        std::size_t order{};
    };

    std::vector<Rule> rules_;
    std::chrono::milliseconds crawl_delay_{0};
};

} // namespace minisearch::crawler
