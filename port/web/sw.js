/* sw.js — tiene una copia dei file della pagina, così il gioco parte anche senza rete.
 * Con la rete si prende sempre la versione del server (e si aggiorna la copia); senza, la copia.
 * VERSIONE la scrive port/web.sh a ogni costruzione. I dati del gioco non passano di qui. */
var VERSIONE = 'sviluppo';
var COPIA = 'urp-pagina';
var FILE = ['./', 'index.html', 'avvio.js', 'avvio.wasm', 'immagini.js', 'deposito.js', 'tocco.js', 'menu.js', 'manifest.json', 'icona-192.png', 'icona-512.png'];

self.addEventListener('install', function (e) {
  e.waitUntil(caches.open(COPIA).then(function (c) {
    return Promise.all(FILE.map(function (f) {
      return fetch(f, { cache: 'no-cache' }).then(function (r) { if (r.ok) return c.put(f, r); });
    }));
  }).then(function () { return self.skipWaiting(); }));
});
self.addEventListener('activate', function (e) { e.waitUntil(self.clients.claim()); });
self.addEventListener('fetch', function (e) {
  var u = new URL(e.request.url);
  if (e.request.method !== 'GET' || u.origin !== location.origin || u.search) return;
  e.respondWith(fetch(e.request, { cache: 'no-cache' }).then(function (r) {
    if (r.ok) { var copia = r.clone(); caches.open(COPIA).then(function (c) { c.put(e.request, copia); }); }
    return r;
  }).catch(function () {
    return caches.match(e.request).then(function (r) { return r || caches.match('index.html'); });
  }));
});
