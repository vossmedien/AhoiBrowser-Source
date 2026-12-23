(async () => {
  const stored = await browser.storage.local.get("opened");
  const opened = (stored.opened || 0) + 1;
  await browser.storage.local.set({ opened });
  document.getElementById("count").textContent = "Opened " + opened + " time(s)";
})();
