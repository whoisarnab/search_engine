# Architecture

MiniSearch is organized as small C++20 libraries with public headers in
`include/minisearch` and implementation files in `src`.

## Current phase

- `TextProcessor` is a shared library that normalizes and tokenizes text.
- `crawler::Crawler` owns crawl configuration, performs bounded breadth-first
  traversal, and uses libcurl for HTTP(S).
- `crawler::HtmlParser` extracts a document title, meta description, visible
  body text, and anchor destinations from HTML while skipping common hidden
  content.
- `crawler::RobotsRules` parses robots.txt groups and resolves matching
  Allow/Disallow directives and Crawl-delay.
- `minisearch-crawl` is a small CLI for exercising the crawler.
- `InvertedIndex` consumes text through `TextProcessor`, stores one posting
  per term/document with term frequency, and tracks document frequency,
  indexed length, and document count. Re-indexing a document ID replaces its
  former postings.
- `SQLiteStorage` transactionally persists document metadata/content and the
  complete inverted index, including postings, term document frequencies,
  document lengths, and total indexed document count. It also provides
  document upsert, lookup, listing, and deletion by URL.
- `QueryProcessor` normalizes free-text terms and parses quoted phrases.
- `BM25Ranker` and `TFIDFRanker` provide independent ranking algorithms;
  BM25 is the primary/default algorithm and accepts configurable `k1` and `b`.
- `SearchEngine` loads the persisted index from `SQLiteStorage` at construction,
  uses posting lists to find candidates, applies AND/OR matching and phrase
  matching against normalized token positions in stored document content, and
  returns top-K ranked results with escaped, highlighted snippets.
- `ApiServer` exposes JSON health, statistics, page, and paginated search
  endpoints, validates query parameters, and applies CORS headers.
- `minisearch-server` composes SQLite, search, API routes, and the static
  frontend. The browser UI calls the same-origin C++ API; it has no mock-data
  or separate frontend runtime.
- `minisearch-crawl --db PATH` optionally persists crawled pages through
  `SQLiteStorage`, so the API and frontend can search an actual local index.

The crawler emits `CrawledPage` values independently from storage. Callers can
map a crawled page to a `StoredDocument` and pass its URL as the stable index
ID; network crawling is not coupled to SQLite.

```mermaid
flowchart LR
    HTML[HTML response] --> Parser[HTML parser]
    Parser --> Page[CrawledPage text]
    Page --> Index[InvertedIndex]
    Text[TextProcessor] --> Parser
    Text --> Index
    Index --> Postings[Term postings and document statistics]
    Page --> Storage[SQLiteStorage]
    Index --> Storage
    Storage --> Database[(SQLite documents, terms and postings)]
    Storage --> Search[SearchEngine]
    Postings --> Search
    Query[QueryProcessor] --> Search
    Search --> Rankers[BM25Ranker / TFIDFRanker]
    Rankers --> Results[Top-K results and snippets]
    Results --> API[ApiServer JSON]
    API --> UI[Static MiniSearch frontend]
```

## Planned modules

Search, ranking, the cpp-httplib API, and the static frontend are complete.
The frontend is served by `minisearch-server`; the search API remains a
separate library boundary around the existing storage and search modules.
