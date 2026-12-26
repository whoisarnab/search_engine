const form = document.querySelector("#search-form");
const queryInput = document.querySelector("#query");
const searchButton = document.querySelector("#search-button");
const modeButtons = [...document.querySelectorAll(".mode-button")];
const resultsSection = document.querySelector(".results-section");
const resultsToolbar = document.querySelector("#results-toolbar");
const resultsSummary = document.querySelector("#results-summary");
const resultCount = document.querySelector("#result-count");
const latency = document.querySelector("#latency");
const resultsList = document.querySelector("#results-list");
const pagination = document.querySelector("#pagination");
const pageIndicator = document.querySelector("#page-indicator");
const previousButton = document.querySelector("#previous-page");
const nextButton = document.querySelector("#next-page");
const queryError = document.querySelector("#query-error");
const apiStatus = document.querySelector("#api-status");
const indexCount = document.querySelector("#index-count");
const documentCount = document.querySelector("#documents-count");
const documentFilter = document.querySelector("#document-filter");
const documentMatchCount = document.querySelector("#documents-match-count");
const documentList = document.querySelector("#documents-list");
const documentEmpty = document.querySelector("#documents-empty");

const pageSize = 10;
const state = { query: "", mode: "OR", page: 1, index: null };

function setStatus(online, message) {
  apiStatus.classList.toggle("is-online", online);
  apiStatus.classList.toggle("is-offline", !online);
  apiStatus.querySelector("span:last-child").textContent = message;
}

function showEmptyResults() {
  resultsList.replaceChildren();
  const card = document.createElement("div");
  card.className = "empty-card";
  card.innerHTML = `
    <div class="empty-symbol" aria-hidden="true">⌕</div>
    <h2>No pages found this time.</h2>
    <p>Try another phrase, use fewer words, or switch to “Any word” to widen things out.</p>`;
  resultsList.append(card);
}

function appendHighlightedSnippet(container, content, query) {
  const tokens = MiniSearchBM25.tokenize(content, false);
  const matched = new Set(MiniSearchBM25.tokenize(query));
  const firstMatch = tokens.findIndex((token) => matched.has(token));
  const matchPosition = firstMatch < 0 ? 0 : firstMatch;
  const start = Math.max(0, matchPosition - 12);
  const end = Math.min(tokens.length, start + 25);
  if (start > 0) container.append(document.createTextNode("… "));
  tokens.slice(start, end).forEach((token, index) => {
    if (index > 0) container.append(document.createTextNode(" "));
    if (matched.has(token)) {
      const mark = document.createElement("mark");
      mark.textContent = token;
      container.append(mark);
    } else {
      container.append(document.createTextNode(token));
    }
  });
  if (end < tokens.length) container.append(document.createTextNode(" …"));
}

function safeHttpUrl(value) {
  try {
    const url = new URL(value);
    return url.protocol === "http:" || url.protocol === "https:" ? url.href : null;
  } catch {
    return null;
  }
}

function renderIndexedDocuments() {
  if (!state.index) return;
  const documents = state.index.documents;
  const filter = documentFilter.value.trim().toLowerCase();
  const matches = documents.filter((indexedDocument) =>
    indexedDocument.title.toLowerCase().includes(filter)
  );

  documentList.replaceChildren();
  for (const indexedDocument of matches) {
    const item = document.createElement("li");
    item.className = "document-item";
    const safeUrl = safeHttpUrl(indexedDocument.url);
    const title = safeUrl ? document.createElement("a") : document.createElement("span");
    title.className = "document-title";
    title.textContent = indexedDocument.title || indexedDocument.url;
    if (safeUrl) {
      title.href = safeUrl;
      title.target = "_blank";
      title.rel = "noopener noreferrer";
    }

    const url = document.createElement("span");
    url.className = "document-url";
    url.textContent = indexedDocument.url;
    item.append(title, url);
    documentList.append(item);
  }

  documentCount.textContent = `${documents.length.toLocaleString()} indexed ${
    documents.length === 1 ? "document" : "documents"
  }`;
  documentMatchCount.textContent = filter
    ? `Showing ${matches.length.toLocaleString()} of ${documents.length.toLocaleString()}`
    : `Showing all ${documents.length.toLocaleString()} documents`;
  documentEmpty.hidden = matches.length > 0;
  documentEmpty.textContent = filter
    ? `No documents match “${filter}”. Try another title.`
    : "There are no indexed documents to display.";
}

function makeResultCard(result, offset) {
  const card = document.createElement("article");
  card.className = "result-card";
  const safeUrl = safeHttpUrl(result.url);
  const url = safeUrl ? document.createElement("a") : document.createElement("span");
  url.className = "result-url";
  url.textContent = result.url;
  if (safeUrl) {
    url.href = safeUrl;
    url.target = "_blank";
    url.rel = "noopener noreferrer";
  }
  card.append(url);

  const title = safeUrl ? document.createElement("a") : document.createElement("h2");
  title.className = "result-title";
  title.textContent = result.title || result.url;
  if (safeUrl) {
    title.href = safeUrl;
    title.target = "_blank";
    title.rel = "noopener noreferrer";
  }
  card.append(title);

  if (result.description) {
    const description = document.createElement("p");
    description.className = "result-description";
    description.textContent = result.description;
    card.append(description);
  }

  const snippet = document.createElement("p");
  snippet.className = "result-snippet";
  appendHighlightedSnippet(snippet, result.content, state.query);
  card.append(snippet);

  const bottom = document.createElement("div");
  bottom.className = "result-bottom";
  const score = document.createElement("span");
  score.className = "score-chip";
  score.textContent = `#${offset + 1} · ${result.score.toFixed(3)} relevance`;
  bottom.append(score);
  card.append(bottom);
  return card;
}

function renderResults(results, elapsedMs, page) {
  resultsToolbar.hidden = false;
  const queryLabel = document.createElement("span");
  queryLabel.textContent = `“${state.query}”`;
  resultsSummary.replaceChildren(document.createTextNode("Showing results for "), queryLabel);
  resultCount.textContent = `${results.length.toLocaleString()} ${
    results.length === 1 ? "result" : "results"
  }`;
  latency.textContent = `${elapsedMs.toFixed(1)} ms`;
  resultsList.replaceChildren();

  if (results.length === 0) {
    showEmptyResults();
    pagination.hidden = true;
    return;
  }

  const totalPages = Math.ceil(results.length / pageSize);
  results.slice((page - 1) * pageSize, page * pageSize).forEach((result, index) => {
    resultsList.append(makeResultCard(result, (page - 1) * pageSize + index));
  });
  pagination.hidden = totalPages <= 1;
  pageIndicator.textContent = `Page ${page} of ${totalPages}`;
  previousButton.disabled = page <= 1;
  nextButton.disabled = page >= totalPages;
}

function showError(message) {
  resultsToolbar.hidden = true;
  pagination.hidden = true;
  resultsList.replaceChildren();
  const card = document.createElement("div");
  card.className = "error-card";
  const icon = document.createElement("div");
  icon.className = "empty-symbol";
  icon.textContent = "!";
  icon.setAttribute("aria-hidden", "true");
  const heading = document.createElement("h2");
  heading.textContent = "The exported index couldn’t be loaded.";
  const detail = document.createElement("p");
  detail.textContent = message;
  card.append(icon, heading, detail);
  resultsList.append(card);
}

function search(page = 1) {
  const query = queryInput.value.trim();
  if (!query) {
    queryError.textContent = "Enter a word or phrase to search your index.";
    queryError.hidden = false;
    queryInput.focus();
    return;
  }
  state.query = query;
  state.mode = document.querySelector(".mode-button.is-active").dataset.mode;
  state.page = page;
  queryError.hidden = true;
  const startedAt = performance.now();
  const results = MiniSearchBM25.search(state.index, query, state.mode);
  renderResults(results, performance.now() - startedAt, page);
}

async function loadIndex() {
  try {
    const response = await fetch("./index.json");
    if (!response.ok) throw new Error(`Index request failed (${response.status}).`);
    const index = await response.json();
    if (
      index.version !== 1 ||
      !Array.isArray(index.documents) ||
      index.documents.some((document) =>
        typeof document.url !== "string" ||
        typeof document.title !== "string" ||
        typeof document.description !== "string" ||
        typeof document.content !== "string" ||
        !Number.isFinite(document.length) ||
        document.length < 0 ||
        document.terms === null ||
        typeof document.terms !== "object" ||
        Array.isArray(document.terms)
      )
    ) {
      throw new Error("The exported index has an unsupported or invalid format.");
    }
    state.index = index;
    indexCount.textContent = `${index.documents.length.toLocaleString()} pages indexed`;
    setStatus(true, "Static index ready");
    renderIndexedDocuments();
  } catch (error) {
    setStatus(false, "Index unavailable");
    indexCount.textContent = "Export an index to get started";
    documentCount.textContent = "Document list unavailable";
    showError(error.message || "The exported index could not be loaded.");
    throw error;
  }
}

form.addEventListener("submit", (event) => {
  event.preventDefault();
  search(1);
});

modeButtons.forEach((button) => {
  button.addEventListener("click", () => {
    modeButtons.forEach((candidate) => {
      const active = candidate === button;
      candidate.classList.toggle("is-active", active);
      candidate.setAttribute("aria-pressed", String(active));
    });
    if (state.query) search(1);
  });
});

previousButton.addEventListener("click", () => search(Math.max(1, state.page - 1)));
nextButton.addEventListener("click", () => search(state.page + 1));
documentFilter.addEventListener("input", renderIndexedDocuments);

loadIndex().then(() => {
  const initialQuery = new URLSearchParams(window.location.search).get("q");
  if (initialQuery) {
    queryInput.value = initialQuery;
    search(1);
  }
}).catch((error) => {
  console.error(error);
});
