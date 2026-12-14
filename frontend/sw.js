const CACHE_NAME = "qless-static-v2";

const APP_FILES = [
  "./manifest.json",
  "./images/pwa/icon-192.png",
  "./images/pwa/icon-512.png",
  "./images/pwa/apple-touch-icon.png",
  "./images/pwa/favicon.png",
];

self.addEventListener("install", (event) => {
  event.waitUntil(
    caches
      .open(CACHE_NAME)
      .then((cache) =>
        cache.addAll(
          APP_FILES.map((file) => new URL(file, self.location.href).href),
        ),
      ),
  );

  self.skipWaiting();
});

self.addEventListener("activate", (event) => {
  event.waitUntil(
    caches
      .keys()
      .then((cacheNames) =>
        Promise.all(
          cacheNames
            .filter((name) => name.startsWith("qless-") && name !== CACHE_NAME)
            .map((name) => caches.delete(name)),
        ),
      ),
  );

  self.clients.claim();
});

self.addEventListener("fetch", (event) => {
  const request = event.request;

  if (request.method !== "GET") return;

  const url = new URL(request.url);

  if (url.origin !== self.location.origin) return;

  const isStaticFile = /\.(css|js|png|jpg|jpeg|webp|svg|ico|woff2?)$/i.test(
    url.pathname,
  );

  if (!isStaticFile) return;

  event.respondWith(
    fetch(request)
      .then((response) => {
        if (response.ok) {
          const responseCopy = response.clone();

          caches.open(CACHE_NAME).then((cache) => {
            cache.put(request, responseCopy);
          });
        }

        return response;
      })
      .catch(async () => {
        const cachedResponse = await caches.match(request);

        if (cachedResponse) return cachedResponse;

        return new Response("This file is unavailable offline.", {
          status: 503,
          headers: { "Content-Type": "text/plain" },
        });
      }),
  );
});
