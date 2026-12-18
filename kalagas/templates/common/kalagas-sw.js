// Kalagas service worker. It does two jobs that static hosts such as GitHub Pages cannot:
//  1. adds the COOP/COEP headers that threaded WebAssembly needs (registered with ?isolate=1)
//  2. joins files that `kalagas web split` cut into parts because of host size limits
const isolate = new URL(location.href).searchParams.has("isolate");
let chunks;

self.addEventListener("install", () => self.skipWaiting());
self.addEventListener("activate", (e) => e.waitUntil(self.clients.claim()));

function manifest() {
  chunks ??= fetch(new URL("kalagas-chunks.json", self.registration.scope), { cache: "no-cache" })
    .then((r) => (r.ok ? r.json() : { files: {} }))
    .catch(() => {
      chunks = undefined; // try again on the next request
      return { files: {} };
    });
  return chunks;
}

function withHeaders(response) {
  if (!isolate || response.type === "opaque" || response.type === "opaqueredirect" || response.status === 0) return response;
  const headers = new Headers(response.headers);
  headers.set("Cross-Origin-Opener-Policy", "same-origin");
  headers.set("Cross-Origin-Embedder-Policy", "require-corp");
  headers.set("Cross-Origin-Resource-Policy", "same-origin");
  const empty = [101, 204, 205, 304].includes(response.status);
  return new Response(empty ? null : response.body, { status: response.status, statusText: response.statusText, headers });
}

function joined(entry, base) {
  let index = 0;
  let reader;
  const body = new ReadableStream({
    async pull(controller) {
      for (;;) {
        if (!reader) {
          if (index === entry.parts.length) return controller.close();
          const part = await fetch(new URL(entry.parts[index++], base));
          if (!part.ok) throw new Error(`missing part ${part.url}`);
          reader = part.body.getReader();
        }
        const { done, value } = await reader.read();
        if (!done) return controller.enqueue(value);
        reader = undefined;
      }
    },
    cancel: (reason) => reader?.cancel(reason),
  });
  return new Response(body, { headers: { "Content-Type": entry.type, "Content-Length": String(entry.size) } });
}

self.addEventListener("fetch", (event) => {
  const { request } = event;
  const url = new URL(request.url);
  if (request.method !== "GET" || url.origin !== location.origin) return;
  if (request.cache === "only-if-cached" && request.mode !== "same-origin") return;
  event.respondWith((async () => {
    const scope = self.registration.scope;
    const name = url.href.split(/[?#]/)[0].slice(scope.length);
    if (!name.endsWith("kalagas-chunks.json")) {
      const { files } = await manifest();
      const entry = files[decodeURIComponent(name)];
      if (entry) return withHeaders(joined(entry, scope));
    }
    return withHeaders(await fetch(request));
  })());
});
