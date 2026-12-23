// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_PAGE_H_
#define AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_PAGE_H_

#include <string_view>

namespace ahoi::live_preview {

// A few lines without any framework, so they live next to their controller.
inline constexpr std::string_view kPageHtml = R"(<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
<title>Ahoi</title>
<link rel="stylesheet" href="app.css">
<script type="module" src="app.js"></script>
</head>
<body>
<header>
  <span id="dot" aria-hidden="true"></span>
  <span id="status" role="status" aria-live="polite"></span>
  <button id="stop" hidden></button>
</header>
<main>
  <img id="picture" alt="" hidden>
  <section id="message">
    <h1 id="title"></h1>
    <p id="text"></p>
    <button id="ask" hidden></button>
  </section>
</main>
</body>
</html>
)";

inline constexpr std::string_view kPageCss = R"(
:root {
  --ground: #eef1f4; --bar: #fbfcfd; --line: #d9dee4; --ink: #16202b;
  --quiet: #55616e; --accent: #0b6e8f; --on-accent: #fff; --live: #1c8a4e;
}
@media (prefers-color-scheme: dark) {
  :root {
    --ground: #12171d; --bar: #1b2229; --line: #2c353f; --ink: #edf1f5;
    --quiet: #a5b0bb; --accent: #6cc4e0; --on-accent: #0b1a21; --live: #54cf8a;
  }
}
* { box-sizing: border-box; }
[hidden] { display: none !important; }
html, body { height: 100%; margin: 0; }
body {
  background: var(--ground); color: var(--ink); display: flex;
  flex-direction: column; font: 13px/1.45 system-ui, sans-serif;
}
header {
  align-items: center; background: var(--bar);
  border-bottom: 1px solid var(--line); display: flex; gap: 8px;
  min-height: 44px; padding: 6px 12px;
}
#dot {
  background: var(--quiet); border-radius: 50%; height: 8px; width: 8px;
}
.live #dot { background: var(--live); }
#status {
  flex: 1; font-weight: 500; min-width: 0; overflow: hidden;
  text-overflow: ellipsis; white-space: nowrap;
}
button {
  background: transparent; border: 1px solid var(--line); border-radius: 8px;
  color: inherit; font: inherit; font-weight: 500; min-height: 30px;
  padding: 4px 14px;
}
button:hover { background: var(--ground); }
button:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
#ask {
  background: var(--accent); border-color: transparent; color: var(--on-accent);
}
#ask:hover { filter: brightness(1.06); }
main {
  align-items: center; display: flex; flex: 1; justify-content: center;
  min-height: 0; padding: 16px;
}
#picture {
  background: #fff; border-radius: 6px; max-height: 100%; max-width: 100%;
  object-fit: contain;
}
#message { max-width: 44ch; text-align: center; }
h1 { font-size: 20px; font-weight: 600; line-height: 1.25; margin: 0 0 8px; }
p { color: var(--quiet); margin: 0 0 18px; }
)";

// The browser calls window.ahoiPreview; the page only reports clicks and that
// a picture is on the screen.
inline constexpr std::string_view kPageScript = R"(
const byId = id => document.getElementById(id);
const picture = byId('picture');

window.ahoiPreview = {
  state(value) {
    document.documentElement.lang = value.language;
    document.body.classList.toggle('live', value.live);
    byId('status').textContent = value.status;
    byId('title').textContent = value.title;
    byId('text').textContent = value.text;
    byId('ask').textContent = value.ask;
    byId('ask').hidden = !value.ask;
    byId('stop').textContent = value.stop;
    byId('stop').hidden = !value.stop;
    picture.alt = value.alt;
    if (!value.live) {
      picture.hidden = true;
      picture.removeAttribute('src');
      byId('message').hidden = false;
    }
  },
  picture(url) {
    picture.src = url;
  },
};

const shown = () => requestAnimationFrame(() => chrome.send('shown'));
picture.addEventListener('load', () => {
  picture.hidden = false;
  byId('message').hidden = true;
  // Frames are not painted in the background, so nothing is asked for then.
  shown();
});
picture.addEventListener('error', () => {
  if (picture.hasAttribute('src')) {
    shown();
  }
});
byId('ask').addEventListener('click', () => chrome.send('ask'));
byId('stop').addEventListener('click', () => chrome.send('stop'));
chrome.send('ready');
)";

}  // namespace ahoi::live_preview

#endif  // AHOI_BROWSER_LIVE_PREVIEW_LIVE_PREVIEW_PAGE_H_
