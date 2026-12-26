# MiniSearch

MiniSearch is a C++20 web search engine, developed in tested phases. It
currently provides bounded, robots-aware crawling, HTML/text extraction,
reusable text normalization/tokenization, an in-memory inverted index, and
SQLite persistence. Search, the REST API, and the browser UI are planned
phases.

## Crawler, indexing, and storage

### Requirements

- CMake 3.20 or newer
- A C++20 compiler
- libcurl development files
- SQLite3 development files

### Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Crawl

```sh
./build/minisearch-crawl --pages 20 --depth 2 https://example.org/
```

The CLI prints extracted page titles, URLs, normalized body text, discovered
links, and a meta description when available. Crawling is breadth-first and
bounded by both page count and link depth. The crawler
identifies itself as `MiniSearchBot/0.1`, reads and caches each origin's
`robots.txt`, applies matching Allow/Disallow rules and Crawl-delay, uses
timeouts and a response-size cap, follows a limited number of HTTP(S) redirects,
and does not fetch non-HTTP(S) URLs.

### Current boundaries

`InvertedIndex` tokenizes each document with `TextProcessor` (including its
default English stop-word filtering), stores term frequencies per document,
reports document frequency and indexed document length, and updates an
existing document when its ID is indexed again. `SQLiteStorage` persists
document URLs, titles, descriptions, content, indexed terms, postings,
document lengths, and index statistics. It supports document upsert, retrieval,
deletion, and full index snapshot save/load. Empty documents are still counted.
Search ranking and a frontend are not included yet.

HTML parsing is intentionally dependency-light rather than a browser-grade
HTML5 parser. `TextProcessor` lowercases ASCII and common
Latin/Greek/Cyrillic text, removes punctuation, normalizes whitespace,
tokenizes, and optionally filters a basic English stop-word list. Crawl
politely: a site's robots policy and terms of service take precedence, and use
conservative limits.

## Planned phases

1. **Crawler and text processing** — complete.
2. **Inverted index** — complete; in-memory, using the shared `TextProcessor`.
3. **SQLite storage** — complete; transactional document CRUD and index persistence.
4. **Search and ranking** — multi-term search with TF-IDF and BM25 scoring.
5. **REST API** — expose crawl/index/search operations using cpp-httplib.
6. **Responsive frontend and documentation** — deliver the search UI and
   end-to-end verification.
