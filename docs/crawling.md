# Crawler behavior

- Seeds and discovered links are restricted to `http` and `https`.
- Traversal is breadth-first. `max_pages` and `max_depth` bound work; a depth
  zero crawl fetches seeds only.
- A `robots.txt` policy is fetched once per origin and cached for the lifetime
  of a crawl. A missing (4xx) robots file is treated as unavailable; access
  denied (401/403), server errors, and network failures block crawling that
  origin and are reported.
- The configured user-agent is used both in HTTP requests and robots group
  selection.
- Crawl-delay is enforced per origin. A delay in robots.txt takes precedence
  over the configured default delay.
- Requests have a timeout, response-size cap, and redirect limit.
- Network failures are recorded in `CrawlResult::errors`; a failed URL does not
  prevent other queued URLs from being attempted.

Robots rules are not an authorization mechanism. The crawler does not bypass
access controls; only crawl pages you are permitted to access, and follow site
terms and applicable law.
