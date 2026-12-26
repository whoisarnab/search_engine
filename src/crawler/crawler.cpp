#include "minisearch/crawler/crawler.hpp"
#include "minisearch/crawler/robots.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

namespace minisearch::crawler {
namespace {

class CurlGlobal {
public:
    CurlGlobal() {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
            throw std::runtime_error("libcurl global initialization failed");
    }
    ~CurlGlobal() { curl_global_cleanup(); }
};

CURL* make_handle() {
    static const CurlGlobal global;
    (void)global;
    CURL* handle = curl_easy_init();
    if (!handle) throw std::runtime_error("libcurl could not create an easy handle");
    return handle;
}

using CurlHandle = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

struct Response {
    std::string body;
    bool too_large{false};
};

struct Url {
    std::string absolute;
    std::string origin;
    std::string path;
};

std::string curl_part(CURLU* url, CURLUPart part) {
    char* value = nullptr;
    if (curl_url_get(url, part, &value, 0) != CURLUE_OK) return {};
    std::string result(value);
    curl_free(value);
    return result;
}

bool parse_url(std::string_view input, Url& result) {
    CURLU* raw = curl_url();
    if (!raw) return false;
    std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> url(raw, &curl_url_cleanup);
    const std::string input_string(input);
    if (curl_url_set(url.get(), CURLUPART_URL, input_string.c_str(), CURLU_NON_SUPPORT_SCHEME) != CURLUE_OK)
        return false;
    auto scheme = curl_part(url.get(), CURLUPART_SCHEME);
    std::transform(scheme.begin(), scheme.end(), scheme.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    if (scheme != "http" && scheme != "https") return false;
    const auto host = curl_part(url.get(), CURLUPART_HOST);
    if (host.empty()) return false;
    const auto port = curl_part(url.get(), CURLUPART_PORT);
    result.origin = scheme + "://" + host + (port.empty() ? "" : ":" + port);
    result.path = curl_part(url.get(), CURLUPART_PATH);
    if (result.path.empty()) result.path = "/";
    const auto query = curl_part(url.get(), CURLUPART_QUERY);
    if (!query.empty()) result.path += "?" + query;
    if (curl_url_set(url.get(), CURLUPART_FRAGMENT, nullptr, 0) != CURLUE_OK) return false;
    char* normalized = nullptr;
    if (curl_url_get(url.get(), CURLUPART_URL, &normalized, 0) != CURLUE_OK) return false;
    result.absolute = normalized;
    curl_free(normalized);
    return true;
}

std::string resolve_link(std::string_view base, std::string_view link) {
    const auto trimmed_start = link.find_first_not_of(" \t\r\n");
    if (trimmed_start == std::string_view::npos) return {};
    link.remove_prefix(trimmed_start);
    const auto trimmed_end = link.find_last_not_of(" \t\r\n");
    link = link.substr(0, trimmed_end + 1);
    if (link.front() == '#' || link.substr(0, 11) == "javascript:" ||
        link.substr(0, 7) == "mailto:" || link.substr(0, 5) == "data:")
        return {};

    CURLU* raw = curl_url();
    if (!raw) return {};
    std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> url(raw, &curl_url_cleanup);
    const std::string base_string(base);
    const std::string link_string(link);
    if (curl_url_set(url.get(), CURLUPART_URL, base_string.c_str(), 0) != CURLUE_OK ||
        curl_url_set(url.get(), CURLUPART_URL, link_string.c_str(), 0) != CURLUE_OK)
        return {};
    Url resolved;
    char* absolute = nullptr;
    if (curl_url_get(url.get(), CURLUPART_URL, &absolute, 0) != CURLUE_OK) return {};
    const std::string candidate(absolute);
    curl_free(absolute);
    return parse_url(candidate, resolved) ? resolved.absolute : std::string{};
}

struct FetchContext {
    Response* response;
    std::size_t limit;
};

size_t write_response(char* data, size_t size, size_t count, void* context) {
    const auto bytes = size * count;
    auto& request = *static_cast<FetchContext*>(context);
    if (bytes > request.limit - std::min(request.limit, request.response->body.size())) {
        request.response->too_large = true;
        return 0;
    }
    request.response->body.append(data, bytes);
    return bytes;
}

bool fetch(const std::string& url, const CrawlConfig& config, Response& response,
           std::string& error, long* status_code = nullptr) {
    CurlHandle handle(make_handle(), &curl_easy_cleanup);
    FetchContext context{&response, config.max_response_bytes};
    curl_easy_setopt(handle.get(), CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle.get(), CURLOPT_USERAGENT, config.user_agent.c_str());
    curl_easy_setopt(handle.get(), CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle.get(), CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(handle.get(), CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(handle.get(), CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(handle.get(), CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(config.request_timeout.count()));
    curl_easy_setopt(handle.get(), CURLOPT_TIMEOUT_MS, static_cast<long>(config.request_timeout.count()));
    curl_easy_setopt(handle.get(), CURLOPT_WRITEFUNCTION, write_response);
    curl_easy_setopt(handle.get(), CURLOPT_WRITEDATA, &context);
    curl_easy_setopt(handle.get(), CURLOPT_NOSIGNAL, 1L);

    const auto status = curl_easy_perform(handle.get());
    if (status != CURLE_OK) {
        error = response.too_large ? "response exceeded configured size limit" : curl_easy_strerror(status);
        return false;
    }
    long response_code = 0;
    curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &response_code);
    if (status_code) *status_code = response_code;
    if (response_code < 200 || response_code >= 400) {
        error = "HTTP status " + std::to_string(response_code);
        return false;
    }
    return true;
}

} // namespace

Crawler::Crawler(CrawlConfig config) : config_(std::move(config)) {
    if (config_.max_response_bytes == 0) throw std::invalid_argument("max_response_bytes must be positive");
    if (config_.request_timeout.count() <= 0) throw std::invalid_argument("request_timeout must be positive");
    if (config_.default_delay.count() < 0) throw std::invalid_argument("default_delay cannot be negative");
    if (config_.user_agent.empty()) throw std::invalid_argument("user_agent cannot be empty");
}

CrawlResult Crawler::crawl(const std::vector<std::string>& seeds) const {
    struct QueueItem { std::string url; std::size_t depth; };
    CrawlResult result;
    std::deque<QueueItem> queue;
    std::map<std::string, RobotsRules> policies;
    std::map<std::string, std::chrono::steady_clock::time_point> last_request;
    std::map<std::string, bool> seen;

    for (const auto& seed : seeds) {
        Url parsed;
        if (!parse_url(seed, parsed)) {
            result.errors.push_back({seed, "unsupported or invalid URL; only HTTP(S) URLs are crawled"});
            continue;
        }
        if (seen.emplace(parsed.absolute, true).second) queue.push_back({parsed.absolute, 0});
    }

    while (!queue.empty() && result.pages.size() < config_.max_pages) {
        auto item = std::move(queue.front());
        queue.pop_front();
        Url url;
        if (!parse_url(item.url, url)) continue;

        if (!policies.contains(url.origin)) {
            Url robots_url;
            const auto robots_address = url.origin + "/robots.txt";
            if (parse_url(robots_address, robots_url)) {
                Response robots_response;
                std::string error;
                long status_code = 0;
                if (fetch(robots_url.absolute, config_, robots_response, error, &status_code)) {
                    policies.emplace(url.origin, RobotsRules::parse(robots_response.body, config_.user_agent));
                } else if (status_code >= 400 && status_code < 500 &&
                           status_code != 401 && status_code != 403) {
                    policies.emplace(url.origin, RobotsRules{});
                } else {
                    result.errors.push_back({robots_address, "robots.txt: " + error});
                    policies.emplace(url.origin, RobotsRules::parse(
                        "User-agent: *\nDisallow: /\n", config_.user_agent));
                }
                last_request[url.origin] = std::chrono::steady_clock::now();
            } else {
                policies.emplace(url.origin, RobotsRules{});
            }
        }
        const auto& policy = policies.at(url.origin);
        if (!policy.allows(url.path)) continue;

        const auto delay = policy.crawl_delay().count() > 0 ? policy.crawl_delay() : config_.default_delay;
        const auto previous = last_request.find(url.origin);
        if (previous != last_request.end()) {
            const auto ready_at = previous->second + delay;
            if (ready_at > std::chrono::steady_clock::now()) std::this_thread::sleep_until(ready_at);
        }
        last_request[url.origin] = std::chrono::steady_clock::now();

        Response response;
        std::string error;
        if (!fetch(url.absolute, config_, response, error)) {
            result.errors.push_back({item.url, error});
            continue;
        }
        auto parsed = parser_.parse(response.body);
        CrawledPage page{url.absolute, std::move(parsed.title),
                         std::move(parsed.meta_description), std::move(parsed.text),
                         std::move(parsed.links), item.depth};
        for (const auto& link : page.links) {
            const auto resolved = resolve_link(page.url, link);
            Url destination;
            if (!resolved.empty() && parse_url(resolved, destination) &&
                seen.emplace(destination.absolute, true).second && item.depth < config_.max_depth) {
                queue.push_back({destination.absolute, item.depth + 1});
            }
        }
        result.pages.push_back(std::move(page));
    }
    return result;
}

} // namespace minisearch::crawler
