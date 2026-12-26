# MiniSearch

MiniSearch is a C++20 web search engine, developed in tested phases. It
provides bounded, robots-aware crawling, HTML/text extraction, reusable text
normalization/tokenization, an in-memory inverted index, SQLite persistence,
modular search and ranking, a C++ REST API, and a responsive browser UI.

## Crawler, indexing, and storage

### Requirements

- CMake 3.20 or newer
- A C++20 compiler
- libcurl development files
- SQLite3 development files
- Network access during the first CMake configure to fetch cpp-httplib v0.18.3

### Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Crawl

```sh
./build/minisearch-crawl --db ./minisearch.sqlite --pages 20 --depth 2 --concurrency 4 https://example.org/
```

The CLI prints extracted page titles, URLs, normalized body text, discovered
links, and a meta description when available. Crawling is breadth-first and
bounded by both page count and link depth. Up to four requests to different
origins run concurrently by default; requests to the same origin remain
serialized to preserve robots and crawl-delay handling. `--concurrency` sets the
request limit (1–64). The crawler
identifies itself as `MiniSearchBot/0.1`, reads and caches each origin's
`robots.txt`, applies matching Allow/Disallow rules and Crawl-delay, uses
timeouts and a response-size cap, follows a limited number of HTTP(S) redirects,
and does not fetch non-HTTP(S) URLs. `--db PATH` additionally stores crawled
pages and their index in SQLite; it is optional, so the original print-only
workflow remains available.

### Run the API and frontend

Start the C++ server after crawling or point it at an existing MiniSearch
SQLite database:

```sh
./build/minisearch-server --db ./minisearch.sqlite --host 127.0.0.1 --port 8080
```

Open <http://127.0.0.1:8080/> for the responsive search interface. The server
serves the static frontend and its API from the same origin; no separate
frontend build or mock data is used. Use `--web-root DIRECTORY` to serve a
different frontend directory. The default database is `minisearch.sqlite` in
the current working directory.

### Static demo and GitHub Pages

MiniSearch also has a separate, backend-free static demo. It uses the same
responsive design, but searches a JSON export of indexed documents entirely in
the browser with BM25. It does not run a crawl, API, or C++ search engine on
GitHub Pages. The complete C++ engine and its live API/frontend remain available
for local use as described above. The static page also lists the exported
documents under “Indexed Documents” with title filtering and links to their
original NOAA pages.

Export your local SQLite index before previewing or deploying. The export
contains document URLs, metadata, stored content, indexed term frequencies, and
document lengths; it includes only indexed documents:

```sh
python3 tools/export_static_index.py \
  --db ./minisearch.sqlite \
  --output ./frontend/index.json \
  --exclude-url https://oceanservice.noaa.gov/education/literacy.html
```

The current sample corpus contains NOAA National Ocean Service Education
material. NOAA's [website disclaimer](https://oceanservice.noaa.gov/disclaimer.html)
states that site information may be distributed or copied unless specifically
noted otherwise. The page `literacy.html` is excluded because its content
identifies National Marine Educators Association material under CC BY-NC-SA 4.0.
The static demo attributes the corpus to NOAA National Ocean Service, and each
result retains its source URL and title.

The JSON file is the site's searchable corpus. Review it before publishing:
GitHub Pages makes its contents publicly downloadable. Preview the demo using a
static file server (the search itself needs no backend):

```sh
python3 -m http.server 8000 --directory frontend
```

Then open <http://127.0.0.1:8000/static.html>. Keyword searches support “Any
word” (OR) and “All words” (AND), ranked by BM25 with highlighted snippets,
result counts, and search latency.

Run the static search and SQLite export tests with:

```sh
node --test tests/static_demo.test.js
python3 -m unittest tests/test_static_export.py
```

To deploy, commit `frontend/index.json` with the exported content, push to
`master`, and enable **Settings → Pages → GitHub Actions** in the repository.
The workflow in `.github/workflows/pages.yml` validates the export and deploys
the standalone static demo to the repository's GitHub Pages URL. It deliberately
fails if no non-empty exported index is committed; the SQLite database itself
is not uploaded or used by the workflow. Re-export and commit the JSON whenever
the local index changes.

The API returns JSON:

```sh
curl "http://127.0.0.1:8080/health"
curl "http://127.0.0.1:8080/stats"
curl --get "http://127.0.0.1:8080/search" \
  --data-urlencode "q=distributed systems" \
  --data-urlencode "mode=AND" \
  --data-urlencode "ranking=BM25" \
  --data-urlencode "page=1" \
  --data-urlencode "limit=10"
curl --get "http://127.0.0.1:8080/page" \
  --data-urlencode "id=https://example.org/"
```

`GET /search` requires `q`; optional parameters are `mode=OR|AND` (default
`OR`), `ranking=BM25|TFIDF` (default `BM25`), `page` (default `1`), `limit`
(default `10`, maximum `100`), and BM25 `k1`/`b`. The response includes ranked
results, total result count, page count, and request latency. `GET /page?id=ID`
returns stored page metadata and content. Missing parameters and malformed
options return structured JSON errors. CORS is enabled for browser clients;
the unauthenticated server is intended for local development, not direct
public exposure.

`SearchEngine` loads the persisted index on construction; it does not start a
crawl. The default query mode is OR, the default ranker is BM25, and quoted
text is treated as an exact phrase. Snippets are normalized text with matching
terms wrapped in `<mark>` tags (and HTML-sensitive characters escaped).

### Current boundaries

`InvertedIndex` tokenizes each document with `TextProcessor` (including its
default English stop-word filtering), stores term frequencies per document,
reports document frequency and indexed document length, and updates an
existing document when its ID is indexed again. `SQLiteStorage` persists
document URLs, titles, descriptions, content, indexed terms, postings,
document lengths, and index statistics. It supports document upsert, retrieval,
deletion, and full index snapshot save/load. Empty documents are still counted.
The search library provides AND/OR matching, quoted phrase matching against
stored document content (using its normalized token positions), BM25 and TF-IDF
ranking, top-K results, and highlighted snippets. The API/frontend layer
exposes that existing index without changing crawling or storage behavior.

### Performance benchmarks

Benchmarks are opt-in and do not add dependencies or affect the normal build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMINISEARCH_BUILD_BENCHMARKS=ON
cmake --build build --target minisearch-benchmarks --parallel
./build/minisearch-benchmarks
```

The harness measures local delayed-origin crawling, serial versus parallel
bulk indexing, cold/cached/uncached search, BM25 score throughput, and process
peak RSS at several collection sizes. See [the benchmark methodology and
results](docs/performance.md); results are machine- and workload-specific.

HTML parsing is intentionally dependency-light rather than a browser-grade
HTML5 parser. `TextProcessor` lowercases ASCII and common
Latin/Greek/Cyrillic text, removes punctuation, normalizes whitespace,
tokenizes, and optionally filters a basic English stop-word list. Crawl
politely: a site's robots policy and terms of service take precedence, and use
conservative limits.

## Completed phases

1. **Crawler and text processing** — complete.
2. **Inverted index** — complete; in-memory, using the shared `TextProcessor`.
3. **SQLite storage** — complete; transactional document CRUD and index persistence.
4. **Search and ranking** — complete; query processing, phrase matching,
   configurable BM25 and TF-IDF ranking, and SQLite-backed search.
5. **REST API and responsive frontend** — complete; cpp-httplib JSON API,
   CORS, pagination, and a live-search UI served by the C++ backend.
6. **Optimization and benchmarking** — complete; bounded concurrent crawling,
   parallel bulk tokenization, candidate-only document retrieval, and a
   bounded thread-safe search cache. Benchmark scope and measured results are
   recorded in [docs/performance.md](docs/performance.md).
