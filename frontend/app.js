const form = document.querySelector("#search-form");
const queryInput = document.querySelector("#query");
const searchButton = document.querySelector("#search-button");
const modeButtons = [...document.querySelectorAll(".mode-button")];
const rankingSelect = document.querySelector("#ranking");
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

const pageSize = 10;
const state = { query: "", mode: "OR", ranking: "BM25", page: 1 };
let currentRequest;

function setApiStatus(online, message) {
  apiStatus.classList.toggle("is-online", online);
  apiStatus.classList.toggle("is-offline", !online);
  apiStatus.querySelector("span:last-child").textContent = message;
}

async function loadStats() {
  try {
    const response = await fetch("/stats");
    if (!response.ok) throw new Error("Stats request failed");
    const stats = await response.json();
    indexCount.textContent = `${stats.indexedDocuments.toLocaleString()} pages indexed`;
  } catch {
    indexCount.textContent = "Index unavailable";
  }
}

async function checkHealth() {
  try {
    const response = await fetch("/health");
    if (!response.ok) throw new Error("API unavailable");
    setApiStatus(true, "API connected");
    await loadStats();
  } catch {
    setApiStatus(false, "API offline");
    indexCount.textContent = "Start the MiniSearch server";
  }
}

function showEmptyResults() {
  resultsList.replaceChildren();
  const card = document.createElement("div");
  card.className = "empty-card";
  card.innerHTML = `
    <div class="empty-symbol" aria-hidden="true">⌕</div>
    <h2>No pages found this time.</h2>
    <p>Try another phrase, use fewer words, or switch to “Any word” to widen your search.</p>`;
  resultsList.append(card);
}

function appendSafeSnippet(container, snippet) {
  const parsed = new DOMParser().parseFromString(snippet, "text/html");
  for (const node of parsed.body.childNodes) {
    if (node.nodeType === Node.TEXT_NODE) {
      container.append(document.createTextNode(node.textContent));
    } else if (node.nodeType === Node.ELEMENT_NODE && node.tagName === "MARK") {
      const mark = document.createElement("mark");
      mark.textContent = node.textContent;
      container.append(mark);
    } else {
      container.append(document.createTextNode(node.textContent || ""));
    }
  }
}

function safeHttpUrl(value) {
  try {
    const url = new URL(value);
    return url.protocol === "http:" || url.protocol === "https:" ? url.href : null;
  } catch {
    return null;
  }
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
  appendSafeSnippet(snippet, result.snippet || "");
  card.append(snippet);

  const bottom = document.createElement("div");
  bottom.className = "result-bottom";
  const score = document.createElement("span");
  score.className = "score-chip";
  score.textContent = `#${offset + 1} · ${Number(result.score).toFixed(3)} relevance`;
  bottom.append(score);
  card.append(bottom);
  return card;
}

function renderResults(data) {
  resultsToolbar.hidden = false;
  const escapedQuery = document.createElement("span");
  escapedQuery.textContent = `“${data.query}”`;
  resultsSummary.replaceChildren(document.createTextNode("Showing results for "), escapedQuery);
  resultCount.textContent = `${data.resultCount.toLocaleString()} ${data.resultCount === 1 ? "result" : "results"}`;
  latency.textContent = `${Number(data.latencyMs).toFixed(1)} ms`;
  resultsList.replaceChildren();

  if (data.results.length === 0) {
    showEmptyResults();
    pagination.hidden = true;
    return;
  }

  const offset = (data.page - 1) * data.pageSize;
  data.results.forEach((result, index) => {
    resultsList.append(makeResultCard(result, offset + index));
  });
  pagination.hidden = data.totalPages <= 1;
  pageIndicator.textContent = `Page ${data.page} of ${data.totalPages}`;
  previousButton.disabled = data.page <= 1;
  nextButton.disabled = data.page >= data.totalPages;
}

function showLoading() {
  resultsToolbar.hidden = true;
  pagination.hidden = true;
  resultsList.replaceChildren();
  for (let i = 0; i < 3; i += 1) {
    const skeleton = document.createElement("div");
    skeleton.className = "skeleton";
    skeleton.setAttribute("aria-hidden", "true");
    resultsList.append(skeleton);
  }
  resultsSection.setAttribute("aria-busy", "true");
  searchButton.disabled = true;
  searchButton.querySelector("span").textContent = "Searching";
  queryError.hidden = true;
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
  heading.textContent = "Search couldn’t reach your index.";
  const detail = document.createElement("p");
  detail.textContent = message;
  card.append(icon, heading, detail);
  resultsList.append(card);
}

async function search(page = 1) {
  const query = queryInput.value.trim();
  if (!query) {
    queryError.textContent = "Enter a word or phrase to search your index.";
    queryError.hidden = false;
    queryInput.focus();
    return;
  }

  state.query = query;
  state.mode = document.querySelector(".mode-button.is-active").dataset.mode;
  state.ranking = rankingSelect.value;
  state.page = page;
  queryError.hidden = true;
  currentRequest?.abort();
  const requestController = new AbortController();
  currentRequest = requestController;
  showLoading();

  const params = new URLSearchParams({
    q: state.query,
    mode: state.mode,
    ranking: state.ranking,
    page: String(state.page),
    limit: String(pageSize),
  });
  try {
    const response = await fetch(`/search?${params}`, { signal: requestController.signal });
    const payload = await response.json();
    if (!response.ok) throw new Error(payload.error?.message || "The search request failed.");
    renderResults(payload);
  } catch (error) {
    if (error.name === "AbortError") return;
    showError(error.message || "Check that the MiniSearch server is running.");
  } finally {
    if (!requestController.signal.aborted && currentRequest === requestController) {
      resultsSection.setAttribute("aria-busy", "false");
      searchButton.disabled = false;
      searchButton.querySelector("span").textContent = "Search";
    }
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

rankingSelect.addEventListener("change", () => {
  if (state.query) search(1);
});
previousButton.addEventListener("click", () => search(Math.max(1, state.page - 1)));
nextButton.addEventListener("click", () => search(state.page + 1));

checkHealth();
const initialQuery = new URLSearchParams(window.location.search).get("q");
if (initialQuery) {
  queryInput.value = initialQuery;
  search(1);
}
