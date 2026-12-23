/* tocco.js — tasti sullo schermo per un gioco che si comanda da tastiera (pagina della versione per il
 * browser). Ogni pulsante, finché è premuto, tiene premuti uno o più tasti: manda al gioco gli stessi
 * eventi della tastiera vera (keydown/keyup su window, che SDL legge).
 *
 *   var t = Tocco.crea({ pulsanti: [...], quando: 'sempre' | '3d', mostra: 'auto' | 'si' | 'no' })
 *   t.modo('auto' | 'si' | 'no')     cambia in ogni momento se i tasti si vedono
 *
 * Ogni pulsante: { nome, testo, tasti: ['ShiftLeft', ...], dove: {left|right, top|bottom, w, h}, gruppo,
 *                 quando, nascosto, premuto }.
 * Le misure sono in centesimi del lato corto della parte di schermo che si vede davvero (non vmin:
 * su iPhone conta anche la parte sotto le barre del browser) e stanno fuori da tacca e angoli
 * (safe-area-inset). I pulsanti dello stesso gruppo si passano facendo scorrere il dito (per lo
 * sterzo: da sinistra a destra senza alzarlo).
 * quando (del pulsante, o di tutti in crea): '3d' si vede solo mentre il gioco disegna in 3D
 * (Module.onWeb3d), '2d' solo quando non lo fa, 'sempre'. nascosto: true lo tiene via finché la
 * pagina non chiama vedi(nome, true) sull'oggetto restituito da crea; premuto(nome) viene chiamata
 * a ogni pressione. Un tocco brevissimo tiene comunque il tasto premuto per 120 ms.
 * Con mostra: 'auto' (predefinito) solo sui dispositivi il cui puntatore è il dito, o dal primo tocco
 * vero sullo schermo; 'si' sempre, 'no' mai (anche true e false). ?tocco=1 nell'indirizzo li mostra
 * comunque, ?tocco=0 li toglie. crea() rende sempre l'oggetto, anche se per ora i tasti non si vedono. */
(function () {
  'use strict';
  // codice del tasto (KeyboardEvent.code) -> [key, keyCode]
  var TASTI = {
    ArrowLeft: ['ArrowLeft', 37], ArrowRight: ['ArrowRight', 39], ArrowUp: ['ArrowUp', 38], ArrowDown: ['ArrowDown', 40],
    ShiftLeft: ['Shift', 16], ControlLeft: ['Control', 17], AltLeft: ['Alt', 18], Enter: ['Enter', 13],
    Escape: ['Escape', 27], Space: [' ', 32], Tab: ['Tab', 9], Backspace: ['Backspace', 8]
  };
  function descrivi(code) {
    if (TASTI[code]) return TASTI[code];
    var m = /^Key([A-Z])$/.exec(code);
    if (m) return [m[1].toLowerCase(), m[1].charCodeAt(0)];
    m = /^Digit([0-9])$/.exec(code);
    if (m) return [m[1], m[1].charCodeAt(0)];
    m = /^Numpad([0-9])$/.exec(code);
    if (m) return [m[1], 96 + Number(m[1])];
    m = /^F([0-9]+)$/.exec(code);
    if (m) return [code, 111 + Number(m[1])];
    return [code, 0];
  }
  var premuti = {};                       // code -> quante dita lo tengono
  function manda(tipo, code) {
    var d = descrivi(code);
    var e = new KeyboardEvent(tipo, { key: d[0], code: code, keyCode: d[1], which: d[1], bubbles: true, cancelable: true });
    // keyCode/which in alcuni browser non passano dal costruttore
    try { Object.defineProperty(e, 'keyCode', { get: function () { return d[1]; } }); } catch (x) {}
    try { Object.defineProperty(e, 'which', { get: function () { return d[1]; } }); } catch (x) {}
    window.dispatchEvent(e);
  }
  function giu(tasti) { tasti.forEach(function (c) { premuti[c] = (premuti[c] || 0) + 1; if (premuti[c] === 1) manda('keydown', c); }); }
  function su(tasti) { tasti.forEach(function (c) { if (!premuti[c]) return; premuti[c]--; if (!premuti[c]) manda('keyup', c); }); }

  var STILE =
    '.tocco{position:fixed;inset:0;pointer-events:none;z-index:5;touch-action:none;user-select:none;-webkit-user-select:none}' +
    '.tocco div.via{display:none}' +
    '.tocco div{position:absolute;pointer-events:auto;display:flex;align-items:center;justify-content:center;' +
    'box-sizing:border-box;border:2px solid rgba(255,255,255,.28);border-radius:calc(var(--u)*2.5);background:rgba(255,255,255,.07);' +
    'color:rgba(255,255,255,.7);font:bold calc(var(--u)*3.6) system-ui,sans-serif;text-align:center;line-height:1.05;-webkit-tap-highlight-color:transparent}' +
    '.tocco div.giu{background:rgba(255,180,84,.45);border-color:rgba(255,200,120,.9);color:#fff}';

  function crea(opz) {
    var modo = opz.mostra === undefined ? 'auto' : opz.mostra === true ? 'si' : opz.mostra === false ? 'no' : opz.mostra;
    var q = new URLSearchParams(location.search).get('tocco');
    if (q === '1') modo = 'si'; else if (q === '0') modo = 'no';
    // 'auto': sui dispositivi il cui puntatore principale è il dito, oppure dal primo tocco vero sullo
    // schermo. Non basta che lo schermo accetti il tocco (navigator.maxTouchPoints): molti PC con
    // Windows o Linux lo dichiarano anche senza uno schermo tattile, e i tasti uscivano sul desktop.
    var toccato = matchMedia('(pointer: coarse)').matches;
    var st = document.createElement('style'); st.textContent = STILE; document.head.appendChild(st);
    var radice = document.createElement('div'); radice.className = 'tocco';
    function attivi() { return modo === 'si' || (modo === 'auto' && toccato); }
    function applicaModo() { radice.style.display = attivi() ? '' : 'none'; if (!attivi()) tuttoSu(); }
    addEventListener('pointerdown', function (e) {
      if (e.pointerType === 'touch' && !toccato) { toccato = true; applicaModo(); }
    }, true);
    var pulsanti = opz.pulsanti.map(function (p) {
      var el = document.createElement('div');
      el.innerHTML = p.testo; el.dataset.nome = p.nome;
      var d = p.dove;
      ['left', 'right', 'top', 'bottom'].forEach(function (k) {
        if (d[k] !== undefined) el.style[k] = 'calc(var(--u) * ' + d[k] + ' + env(safe-area-inset-' + k + ', 0px))';
      });
      el.style.width = 'calc(var(--u) * ' + d.w + ')'; el.style.height = 'calc(var(--u) * ' + d.h + ')';
      radice.appendChild(el);
      return { def: p, el: el, quando: p.quando || opz.quando || 'sempre', voluto: !p.nascosto };
    });
    document.body.appendChild(radice);
    // l'unità di misura: un centesimo del lato corto di quello che si vede
    function misura() {
      var v = window.visualViewport, l = v ? v.width : innerWidth, h = v ? v.height : innerHeight;
      radice.style.setProperty('--u', (Math.min(l, h) / 100) + 'px');
    }
    misura();
    addEventListener('resize', misura); addEventListener('orientationchange', misura);
    if (window.visualViewport) visualViewport.addEventListener('resize', misura);
    function trova(el) { for (var i = 0; i < pulsanti.length; i++) if (pulsanti[i].el === el) return pulsanti[i]; return null; }
    var MINIMO = 120;                                // millisecondi
    var dita = {};                                   // pointerId -> pulsante
    function premi(id, p) {
      if (dita[id] === p) return;
      if (dita[id]) lascia(id);
      if (!p) return;
      dita[id] = p; p.da = performance.now(); p.el.classList.add('giu'); giu(p.def.tasti);
      if (p.def.premuto) p.def.premuto(p.def.nome);
      if (navigator.vibrate) try { navigator.vibrate(8); } catch (x) {}
    }
    function lascia(id) {
      var p = dita[id]; if (!p) return;
      delete dita[id];
      // un tocco brevissimo deve durare almeno qualche immagine, o il gioco (che legge i tasti a ogni immagine) non lo vede
      var resta = MINIMO - (performance.now() - p.da);
      if (resta > 0) setTimeout(function () { su(p.def.tasti); }, resta); else su(p.def.tasti);
      var ancora = false; for (var k in dita) if (dita[k] === p) ancora = true;
      if (!ancora) p.el.classList.remove('giu');
    }
    function tuttoSu() { Object.keys(dita).forEach(lascia); }
    radice.addEventListener('pointerdown', function (e) {
      var p = trova(e.target); if (!p) return;
      e.preventDefault();
      premi(e.pointerId, p);         // il dito resta "catturato" dal pulsante: il rilascio arriva qui
    });
    radice.addEventListener('pointermove', function (e) {
      var prima = dita[e.pointerId]; if (!prima) return;
      e.preventDefault();
      var sotto = trova(document.elementFromPoint(e.clientX, e.clientY));
      // si passa solo fra pulsanti dello stesso gruppo; uscendo dal gruppo il pulsante resta premuto
      if (sotto && sotto !== prima && sotto.def.gruppo && sotto.def.gruppo === prima.def.gruppo) premi(e.pointerId, sotto);
    });
    ['pointerup', 'pointercancel'].forEach(function (t) {
      radice.addEventListener(t, function (e) { lascia(e.pointerId); });
    });
    radice.addEventListener('contextmenu', function (e) { e.preventDefault(); });
    window.addEventListener('blur', tuttoSu);
    document.addEventListener('visibilitychange', function () { if (document.hidden) tuttoSu(); });

    var tre_d = false, timer = null;
    function aggiorna() {
      pulsanti.forEach(function (p) {
        var si = p.voluto && (p.quando === 'sempre' || (p.quando === '3d') === tre_d);
        if (!si) Object.keys(dita).forEach(function (id) { if (dita[id] === p) lascia(id); });
        p.el.classList.toggle('via', !si);
      });
    }
    function cambia(si) {
      clearTimeout(timer); timer = null;
      if (si === tre_d) return;
      if (si) { tre_d = true; aggiorna(); return; }
      // il gioco può mostrare per un attimo un'immagine 2D anche in gara: si aspetta un po'
      timer = setTimeout(function () { timer = null; tre_d = false; aggiorna(); }, 800);
    }
    if (window.Module) {
      var prima = Module.onWeb3d;
      Module.onWeb3d = function (si) { cambia(si); if (prima) prima(si); };
    }
    aggiorna();
    function vedi(nome, si) {
      pulsanti.forEach(function (p) { if (p.def.nome === nome) p.voluto = !!si; });
      aggiorna();
    }
    applicaModo();
    // il modo si può cambiare in ogni momento: 'auto', 'si' (sempre), 'no' (mai)
    function cambiaModo(m) { modo = m === true ? 'si' : m === false ? 'no' : m; applicaModo(); }
    return { radice: radice, rilascia: tuttoSu, vedi: vedi, modo: cambiaModo, attivi: attivi };
  }
  window.Tocco = { crea: crea };
})();
