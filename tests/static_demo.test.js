const assert = require("node:assert/strict");
const test = require("node:test");
const { search, tokenize } = require("../frontend/bm25.js");

const index = {
  documents: [
    {
      url: "https://example.org/alpha",
      length: 5,
      terms: { distributed: 3, systems: 2 },
    },
    {
      url: "https://example.org/beta",
      length: 20,
      terms: { distributed: 1, systems: 1 },
    },
    {
      url: "https://example.org/gamma",
      length: 5,
      terms: { systems: 4 },
    },
  ],
};

test("tokenizes keywords and filters the same common stop words as the C++ index", () => {
  assert.deepEqual(tokenize("The Distributed, systems!"), ["distributed", "systems"]);
});

test("BM25 ranks documents and supports any-word and all-word matching", () => {
  const anyWord = search(index, "distributed systems", "OR");
  assert.equal(anyWord.length, 3);
  assert.equal(anyWord[0].url, "https://example.org/alpha");

  const allWords = search(index, "distributed systems", "AND");
  assert.deepEqual(
    allWords.map((document) => document.url),
    ["https://example.org/alpha", "https://example.org/beta"]
  );
});

test("queries containing only stop words do not return documents", () => {
  assert.deepEqual(search(index, "the and of", "OR"), []);
});
