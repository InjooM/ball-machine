// Minimal app-shell caching so the PWA still launches (though BLE itself
// requires live connectivity to the ESP32) when offline or on a flaky
// connection. Bump CACHE_NAME whenever any cached file changes so clients
// pick up the update instead of being stuck on a stale cache.
const CACHE_NAME = "ball-machine-shell-v3";
const SHELL_FILES = [
  "./",
  "./index.html",
  "./styles.css",
  "./app.js",
  "./ble.js",
  "./manifest.json",
  "./icons/icon-192.png",
  "./icons/icon-512.png",
];

self.addEventListener("install", (event) => {
  event.waitUntil(
    caches.open(CACHE_NAME).then((cache) => cache.addAll(SHELL_FILES))
  );
  self.skipWaiting();
});

self.addEventListener("activate", (event) => {
  event.waitUntil(
    caches.keys().then((names) =>
      Promise.all(
        names
          .filter((name) => name !== CACHE_NAME)
          .map((name) => caches.delete(name))
      )
    )
  );
  self.clients.claim();
});

self.addEventListener("fetch", (event) => {
  // Cache-first for the static app shell; network requests for anything
  // else (there is no backend API, since control happens over BLE, not
  // HTTP) fall through to the network as-is.
  event.respondWith(
    caches.match(event.request).then((cached) => {
      return cached || fetch(event.request);
    })
  );
});
