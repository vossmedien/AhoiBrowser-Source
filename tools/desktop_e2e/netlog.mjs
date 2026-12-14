// Reads Chromium's NetLog (the JSON file written by --log-net-log) and answers
// per request which URL it fetched, which HTTP status came back and whether the
// request ended in ERR_BLOCKED_BY_CLIENT (-20).
//
// A NetLog has no plain-text lines like "http_response_code":200. The status of
// a response is only the status line in
// HTTP_TRANSACTION_READ_RESPONSE_HEADERS ("HTTP/1.1 200", see
// net/http/http_response_headers.cc), and an error is the numeric net_error of
// the event of that request (see net/log/net_log_event_type_list.h). Events are
// grouped by source.id, which is the request.
import fs from 'node:fs';

const ERR_BLOCKED_BY_CLIENT = -20;

export function loadNetlog(text) {
  // A log cut short by a killed browser lacks its closing brackets.
  for (const suffix of ['', ']}', '}]}']) {
    try {
      return JSON.parse(text.trim().replace(/,$/, '') + suffix);
    } catch {}
  }
  return {};
}

export function loadNetlogFile(file) {
  return loadNetlog(fs.readFileSync(file, 'utf8'));
}

export function readRequests(netlog) {
  const names = (netlog.constants && netlog.constants.logEventTypes) || {};
  const byNumber = new Map(Object.entries(names).map(([name, number]) => [number, name]));
  const typeName = (type) => (typeof type === 'number' ? byNumber.get(type) : type);
  const requests = new Map();
  const entry = (event) => {
    const id = event.source && event.source.id;
    if (id === undefined) return null;
    if (!requests.has(id)) requests.set(id, {id, urls: [], statuses: [], netErrors: []});
    return requests.get(id);
  };
  for (const event of netlog.events || []) {
    const request = entry(event);
    if (!request) continue;
    const params = event.params || {};
    const type = typeName(event.type);
    // A redirect carries the target in "location" (net/url_request/
    // url_request.cc and the URL_REQUEST_REDIRECTED doc in
    // net/log/net_log_event_type_list.h); the start event carries "url".
    const eventUrl = type === 'URL_REQUEST_REDIRECTED'
        ? (params.location || params.url)
        : params.url;
    if ((type === 'URL_REQUEST_START_JOB' || type === 'URL_REQUEST_REDIRECTED') &&
        typeof eventUrl === 'string') {
      request.urls.push(eventUrl);
    }
    const headers = Array.isArray(params.headers) ? params.headers :
        (typeof params.headers === 'string' ? [params.headers] : null);
    if (headers && headers.length) {
      const match = /^HTTP\/[\d.]+ (\d{3})/.exec(headers[0]);
      if (match) request.statuses.push(Number(match[1]));
    }
    if (typeof params.net_error === 'number') {
      request.netErrors.push(params.net_error);
    }
  }
  for (const request of requests.values()) {
    request.url = request.urls.length ? request.urls[request.urls.length - 1] : null;
    // The final response decides (a redirect chain logs 302, then 200).
    request.status = request.statuses.length
        ? request.statuses[request.statuses.length - 1]
        : null;
    request.blocked = request.netErrors.includes(ERR_BLOCKED_BY_CLIENT);
  }
  return [...requests.values()];
}

function hostOf(url) {
  try {
    return new URL(url).hostname;
  } catch {
    return null;
  }
}

// One CRX download is proven by a request that ends on `host` with HTTP 200 and
// no ERR_BLOCKED_BY_CLIENT anywhere on that request.
export function summarizeCrxDownload(netlog, host = 'clients2.googleusercontent.com') {
  const candidates = readRequests(netlog).filter(
      (request) => request.urls.some((url) => hostOf(url) === host));
  const downloaded = candidates.filter(
      (request) => request.status === 200 && !request.blocked).length;
  const blocked = candidates.filter((request) => request.blocked).length;
  return {
    host,
    requestCount: candidates.length,
    downloaded,
    blocked,
    status: downloaded > 0 && blocked === 0 ? 'PASS' : 'FAIL',
    requests: candidates.slice(0, 5).map((request) => ({
      status: request.status,
      blocked: request.blocked,
      netErrors: request.netErrors,
      urls: request.urls.slice(0, 4),
    })),
  };
}

export function crxDownloadProven(summary) {
  return summary.downloaded > 0 && summary.blocked === 0;
}
