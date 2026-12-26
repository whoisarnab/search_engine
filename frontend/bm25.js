(function (root) {
  "use strict";

  const stopWords = new Set(
    ("a about above after again against all am an and any are as at be because been before " +
      "being below between both but by can could did do does doing down during each few for " +
      "from further had has have having he her here hers herself him himself his how i if in " +
      "into is it its itself just me more most my myself no nor not of off on once only or " +
      "other our ours ourselves out over own same she should so some such than that the their " +
      "theirs them themselves then there these they this those through to too under until up " +
      "very was we were what when where which while who whom why with would you your yours " +
      "yourself yourselves").split(/\s+/)
  );

  function tokenize(text, removeStopWords = true) {
    const tokens = String(text)
      .toLowerCase()
      .match(/[\p{L}\p{N}]+/gu) || [];
    return removeStopWords ? tokens.filter((token) => !stopWords.has(token)) : tokens;
  }

  function search(index, query, mode) {
    const terms = [...new Set(tokenize(query))];
    if (terms.length === 0 || index.documents.length === 0) return [];
    const documentCount = index.documents.length;
    const averageLength =
      index.documents.reduce((sum, document) => sum + document.length, 0) / documentCount;
    const documentFrequencies = new Map(
      terms.map((term) => [
        term,
        index.documents.reduce(
          (count, document) => count + (document.terms[term] ? 1 : 0),
          0
        ),
      ])
    );

    const matches = [];
    for (const document of index.documents) {
      const frequencies = terms.map((term) => document.terms[term] || 0);
      const matchedTerms = frequencies.filter((frequency) => frequency > 0).length;
      if (matchedTerms === 0 || (mode === "AND" && matchedTerms !== terms.length)) continue;

      const score = terms.reduce((total, term) => {
        const frequency = document.terms[term] || 0;
        if (!frequency) return total;
        const documentFrequency = documentFrequencies.get(term);
        const inverseFrequency = Math.log1p(
          (documentCount - documentFrequency + 0.5) / (documentFrequency + 0.5)
        );
        const lengthNormalization =
          1 - 0.75 + 0.75 * document.length / (averageLength || 1);
        return total +
          inverseFrequency * frequency * 2.2 /
          (frequency + 1.2 * lengthNormalization);
      }, 0);
      matches.push({ ...document, score });
    }

    return matches.sort((left, right) =>
      right.score - left.score || (left.url < right.url ? -1 : left.url > right.url ? 1 : 0)
    );
  }

  const api = { search, tokenize };
  if (typeof module !== "undefined" && module.exports) module.exports = api;
  root.MiniSearchBM25 = api;
})(typeof globalThis !== "undefined" ? globalThis : this);
