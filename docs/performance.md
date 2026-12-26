# Performance and benchmarks

MiniSearch has opt-in benchmarks for bounded concurrent crawling, bulk
indexing, search, BM25 scoring, and process peak resident memory. The
measurements below are from one local Release build; they describe this host and
the synthetic workloads, not a general performance guarantee.

## Reproduce

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMINISEARCH_BUILD_BENCHMARKS=ON
cmake --build build --target minisearch-benchmarks --parallel
./build/minisearch-benchmarks
```

The benchmark target is disabled by default. The harness uses in-memory SQLite
databases and local loopback HTTP servers; it does not crawl the public web.
The current collection cases contain 100, 1,000, and 10,000 synthetic
documents, each with 32 tokens. Index throughput includes token preparation,
document and posting writes, and the transaction. The serial and four-worker
index runs use separate databases.

The crawl case requests one delayed page from each of eight local origins.
Each response waits 25 ms; the output is the median of three serial and
four-worker runs. This isolates concurrency across origins and does not model
internet latency, varying origin politeness delays, or HTML-heavy pages.

Search uses the query `minisearch ranking retrieval` and top 20 results. Cold
latency is one first search; cached p50/p95 are 100 repetitions of the same
query; uncached p50/p95 are 40 searches with distinct BM25 parameters. The
standalone BM25 rate is measured over two million score calls. Peak RSS is
`getrusage` process high-water memory measured after each collection case. It
is cumulative for the benchmark process, not an isolated per-index memory
measurement.

## Results

Host: Apple M4, arm64, macOS 25.6.0. Compiler: Apple Clang 21.0.0; CMake
4.5.2. Build: CMake Release configuration. Times are milliseconds; throughput
is operations per second. Values are from a single run.

| Documents | Serial index docs/s | 4-worker index docs/s | Index speedup | Cold search ms | Cached p50 / p95 ms | Uncached p50 / p95 ms | BM25 scores/s | Cumulative peak RSS MB |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 12,281.43 | 14,155.45 | 1.15x | 0.7565 | 0.0020 / 0.0021 | 0.5431 / 0.6808 | 201,818,893 | 12.52 |
| 1,000 | 29,119.18 | 32,203.27 | 1.11x | 4.1734 | 0.0012 / 0.0012 | 4.1503 / 4.3860 | 233,967,166 | 19.55 |
| 10,000 | 29,309.15 | 30,233.36 | 1.03x | 49.1953 | 0.0015 / 0.0016 | 48.9511 / 50.6905 | 231,091,408 | 88.98 |

| Crawl workload | Serial pages/s | Four-worker pages/s | Speedup |
| --- | ---: | ---: | ---: |
| 8 local origins, 25 ms response delay | 32.37 | 129.33 | 4.00x |

## Interpretation and limits

- The local multi-origin crawl case approached the configured four-worker
  concurrency. Same-origin requests remain serialized, so this result should
  not be extrapolated to a single host.
- Four-worker indexing was faster in these cases, but the measured gain
  narrowed to 3% at 10,000 documents. Parallel tokenization does not guarantee
  a benefit for every collection size or machine.
- Cached search took approximately 1–2 microseconds in this run, compared with
  about 49 ms for the uncached 10,000-document query. Cache hits bypass repeated
  candidate retrieval and ranking; the cache is bounded to 128 entries and a
  five-second lifetime.
- Search latency and memory rise with collection size in this workload.
  Reported RSS is a cumulative process high-water mark, not memory attributable
  only to the row's collection.
- These measurements are not a before/after comparison against the previous
  implementation. They demonstrate current benchmark behavior, not a
  cross-machine performance claim.
