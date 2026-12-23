/* menu.js — il menu delle impostazioni e le pagine del programma, in HTML, per la pagina della
 * versione per il browser. Il Windows finto (winfinto_menu.c) non li disegna con WebGL: se la pagina
 * definisce Module.webMenu e Module.webPagina, li passa qui in JSON e aspetta la risposta, con il
 * programma fermo (tempo e suono fermi, come il menu di Tab sul PC).
 *
 *   Menu.crea({ vociPagina: [...], prima: function () {}, dopo: function () {} })
 *
 * - Module.webMenu(dati): il menu iniziale (--menu; pulsante "Play") e quello durante il gioco
 *   (Tab, il tasto Guide del pad, o Menu.apri(); pulsanti "Resume" e "Quit game"). Ogni valore
 *   cambiato vale subito: Module._web_imposta(chiave, valore), che lo applica e lo salva nel file
 *   delle impostazioni. Rende il numero del pulsante scelto.
 * - Module.webPagina(dati): una pagina del progetto (win_pagina): righe con le colonne separate da
 *   tab, '*' all'inizio = riga in evidenza, '#' = intestazione; i pulsanti in fondo. Esc sceglie
 *   l'ultimo pulsante.
 * - vociPagina: voci che riguardano solo la pagina (per esempio i tasti sullo schermo), mostrate
 *   in fondo al menu: { chiave, etichetta, aiuto, valori: [...], nomi: [...], valore, cambia(v) }.
 *   Il valore lo tiene la pagina (cambia() lo riceve).
 * - prima() e dopo() vengono chiamate quando il menu (o una pagina) si apre e si chiude (per
 *   esempio per togliere i tasti sullo schermo).
 * - Menu.apri(): chiede al programma di aprire il menu durante il gioco (al prossimo giro).
 *
 * Si usa col dito, col mouse (‹ e › cambiano il valore; un tocco sul valore va indietro sulla sua metà sinistra, avanti sulla destra), con la
 * tastiera (frecce, Invio, Esc, Tab) e con il pad (croce, A, B, Start). (retro-tools, licenza MIT)
 */
(function () {
  'use strict';
  var STILE =
    '.wm{position:fixed;inset:0;z-index:20;background:rgba(14,16,20,.94);color:#ddd;overflow:auto;' +
    'font:15px system-ui,sans-serif;-webkit-user-select:none;user-select:none;touch-action:pan-y}' +
    '.wm .d{max-width:40em;margin:0 auto;padding:calc(10px + env(safe-area-inset-top,0px)) calc(14px + env(safe-area-inset-right,0px)) ' +
    'calc(14px + env(safe-area-inset-bottom,0px)) calc(14px + env(safe-area-inset-left,0px))}' +
    '.wm h1{font-size:20px;margin:4px 0 2px;color:#ffb454;text-align:center}' +
    '.wm .sotto{color:#9aa;font-size:13px;text-align:center;margin:0 0 8px;min-height:1em}' +
    '.wm h2{font-size:13px;color:#9aa;font-weight:normal;margin:14px 0 4px;text-transform:uppercase;letter-spacing:.05em}' +
    '.wm .v{display:flex;align-items:center;gap:6px;padding:3px 6px;border-radius:8px;min-height:40px}' +
    '.wm .v.su{background:#2b3346}' +
    '.wm .e{flex:1 1 auto;min-width:0}' +
    '.wm .a{display:none;font-size:12px;color:#9aa;margin-top:2px}' +
    '.wm .v.su .a{display:block}' +
    '.wm .c{display:flex;align-items:center;flex:0 0 auto}' +
    '.wm .f{width:40px;height:36px;border:0;border-radius:8px;background:#3a3f4a;color:#fff;font-size:20px;cursor:pointer;line-height:1}' +
    '.wm .f:active{background:#556}' +
    '.wm .x{min-width:9em;text-align:center;color:#8fc4ff;padding:0 6px;cursor:pointer}' +
    '.wm .p{display:flex;justify-content:center;gap:12px;flex-wrap:wrap;margin:12px 0 0;padding:8px 0;' +
    'position:sticky;bottom:0;background:rgba(14,16,20,.97)}' +
    '.wm .p button{font:17px system-ui,sans-serif;padding:11px 26px;border-radius:10px;border:2px solid transparent;' +
    'background:#3a3f4a;color:#fff;cursor:pointer}' +
    '.wm .p button.su{border-color:#ffb454}' +
    '.wm .p button.primo{background:#c0262b}' +
    '.wm table{border-collapse:collapse;margin:6px auto;font-size:15px}' +
    '.wm td{padding:3px 10px;white-space:nowrap}.wm td[colspan]{white-space:normal}' +
    '.wm tr.ev td{color:#ffd166;background:#2b3346}' +
    '.wm tr.int td{color:#9aa;font-size:13px}' +
    '.wm .r1{padding:3px 10px}' +
    '@media (max-width:520px){.wm .x{min-width:6em}}' +
    // con un tema (dati.tema): i colori del programma, barre con l'ombra dura
    '.wm.tema{background:linear-gradient(var(--fa),var(--fb));color:var(--te)}' +
    '.wm.tema.sc{border-top:10px solid transparent;border-image:repeating-linear-gradient(90deg,#f0e2d0 0 10px,#140a08 10px 20px) 10}' +
    '.wm.tema h1{color:var(--ti);text-shadow:2px 2px 0 var(--om);text-align:left;font-size:24px}' +
    '.wm.tema .sotto,.wm.tema .a{color:var(--ai)}.wm.tema .sotto{text-align:left}' +
    '.wm.tema h2{color:var(--te);background:var(--ba);border:2px solid var(--bo);box-shadow:3px 3px 0 #000;padding:6px 10px;margin:16px 0 6px;font-weight:bold;text-shadow:1px 1px 0 #000}' +
    '.wm.tema .v{border-radius:0;border-bottom:1px solid color-mix(in srgb,var(--co) 35%,transparent)}' +
    '.wm.tema .v.su{background:color-mix(in srgb,var(--sc) 55%,#000)}' +
    '.wm.tema .f{background:var(--ba);border:2px solid var(--bo);border-radius:0;color:var(--va)}' +
    '.wm.tema .x{color:var(--va)}' +
    '.wm.tema .p{background:var(--fb)}' +
    '.wm.tema .p button{background:var(--ba);border:2px solid var(--bo);border-radius:0;box-shadow:3px 3px 0 #000;color:var(--te);text-shadow:1px 1px 0 #000}' +
    '.wm.tema .p button.primo{background:var(--sc)}.wm.tema .p button.su{border-color:var(--bs)}' +
    // sfondo del programma (tema.sfondo) e riquadri sopra
    '.wm.tema.img{background-size:cover;background-position:center}' +
    '.wm.tema.img .d{background:color-mix(in srgb,var(--pa) 82%,transparent);border:2px solid var(--co);margin-top:8px;margin-bottom:8px}' +
    // menu a gruppi: categorie a sinistra, voci a destra (una sopra l'altra se stretto)
    '.wm .gr{display:flex;gap:12px;align-items:flex-start}' +
    '.wm .gl{flex:0 0 11em;display:flex;flex-direction:column;gap:6px}' +
    '.wm .gv{flex:1 1 auto;min-width:0}' +
    '.wm .g{padding:9px 10px;border-radius:8px;background:#3a3f4a;cursor:pointer}' +
    '.wm .g.at{outline:2px solid #ffb454}.wm .g.su{background:#c0262b}' +
    '.wm.tema .g{background:var(--ba);border:2px solid var(--bo);border-radius:0;box-shadow:3px 3px 0 #000;text-shadow:1px 1px 0 #000;font-weight:bold}' +
    '.wm.tema .g.at{outline:0;border-color:var(--bs)}.wm.tema .g.su{background:var(--sc);border-color:var(--bs)}' +
    '.wm .gv .vuoto{color:#9aa;padding:8px}' +
    '@media (max-width:560px){.wm .gr{flex-direction:column}.wm .gl{flex:none;flex-direction:row;flex-wrap:wrap;width:100%}}' +
    // schermate (win_schermata): barre, scelte, immagine, tabella
    '.wm .sc2{display:flex;gap:16px;align-items:flex-start}.wm .sc2 .sx{flex:1 1 auto;min-width:0}' +
    // il riquadro dell'immagine ha sempre la stessa misura (240 x 180, 4:3): l'immagine ci sta dentro intera, sul nero
    '.wm .sc2 .im{flex:0 0 auto;text-align:center}' +
    '.wm .sc2 .cf{width:240px;max-width:40vw;aspect-ratio:4/3;background:#000;border:3px solid var(--bo,#556);box-sizing:content-box;' +
    'display:flex;align-items:center;justify-content:center;overflow:hidden}' +
    '.wm .sc2 .cf canvas{image-rendering:pixelated;width:100%;height:100%;object-fit:contain;display:block}' +
    '@media (max-width:560px){.wm .sc2{flex-direction:column-reverse}.wm .sc2 .cf{max-width:70vw}}' +
    '.wm .b{display:block;width:100%;text-align:left;font:bold 18px system-ui,sans-serif;padding:12px 14px;margin:0 0 8px;' +
    'border-radius:8px;border:2px solid transparent;background:#3a3f4a;color:#fff;cursor:pointer}' +
    '.wm .b.su{border-color:#ffb454;background:#c0262b}' +
    '.wm.tema .b{background:var(--ba);border:2px solid var(--bo);border-radius:0;box-shadow:3px 3px 0 #000;color:var(--te);text-shadow:1px 1px 0 #000}' +
    '.wm.tema .b.su{background:var(--sc);border-color:var(--bs)}' +
    '.wm .ba{height:6px;background:rgba(0,0,0,.45);margin:3px 6px 0}.wm .ba i{display:block;height:100%;background:var(--va,#8fc4ff)}' +
    '.wm .lu{width:40px;height:36px;border:0;margin-left:6px;border-radius:8px;background:#3a3f4a;font-size:18px;cursor:pointer}' +
    '.wm.tema .lu{background:var(--ba);border:2px solid var(--bo);border-radius:0}' +
    '.wm .lu.chiuso{background:#c0262b;border-color:#ffb454}.wm.tema .lu.chiuso{background:var(--sc);border-color:var(--bs)}' +
    '.wm .v.chiusa .x,.wm .v.chiusa .f{opacity:.45}' +
    '.wm .v input{font:16px system-ui,sans-serif;width:10em;padding:6px 8px;border-radius:6px;border:2px solid #556;background:#111;color:#fff}' +
    '.wm.tema .v input{border-radius:0;border-color:var(--bo);background:var(--ba);color:var(--va)}' +
    '.wm .tb{width:100%;margin:10px 0}.wm .tb td{padding:3px 8px}.wm .tb tr.int td{font-weight:bold}' +
    '.wm .si{font-size:13px;margin-top:4px}' +
    '.wm .tasto{font-size:20px;text-align:center;margin:30px 0}' +
    // telefono in orizzontale: tutto più fitto
    '@media (max-height:500px){.wm .b{font-size:16px;padding:7px 12px;margin-bottom:5px}.wm h1,.wm.tema h1{font-size:18px;margin:0 0 2px}' +
    '.wm .v{min-height:34px}.wm .f,.wm .lu{height:32px}.wm .p{margin-top:6px;padding:5px 0}.wm .p button{padding:7px 20px;font-size:15px}' +
    '.wm.tema.img .d{margin-top:4px;margin-bottom:4px}.wm .sotto{margin-bottom:4px}}';

  var opz = {}, aperto = null;

  /* Dopo la tastiera del telefono (iOS non sempre manda "resize" quando si chiude, e lascia la pagina
   * spostata): si riporta la pagina in cima e si fa rileggere la misura della finestra (SDL la legge
   * all'evento "resize"), qualche volta di seguito, finché la tastiera ha finito di chiudersi. */
  var timerRiallinea = [];
  function riallinea() {
    timerRiallinea.forEach(clearTimeout);
    timerRiallinea = [60, 350, 800].map(function (t) {
      return setTimeout(function () {
        try { window.scrollTo(0, 0); } catch (e) {}
        try { window.dispatchEvent(new Event('resize')); } catch (e) {}
      }, t);
    });
  }

  function el(tag, cls, testo) {
    var e = document.createElement(tag);
    if (cls) e.className = cls;
    if (testo !== undefined) e.textContent = testo;
    return e;
  }

  /* Una finestra (menu o pagina): elementi da scorrere con tastiera e pad, pulsanti in fondo.
   * Rende una Promise con il numero del pulsante. */
  function finestra(costruisci, n_pulsanti, indietro, o) {
    o = o || {};
    return new Promise(function (fatto) {
      if (opz.prima) try { opz.prima(); } catch (e) {}
      var st = document.querySelector('style[data-wm]');
      if (!st) { st = el('style'); st.setAttribute('data-wm', ''); st.textContent = STILE; document.head.appendChild(st); }
      var radice = el('div', 'wm'), d = el('div', 'd');
      radice.appendChild(d);
      var righe = [];          // { el, cambia(passo), attiva() }
      var scelta = 0, chiuso = false;
      function chiudi(n) {
        if (chiuso) return;
        chiuso = true;
        if (o.fine) try { o.fine(scelta); } catch (e) { console.log(e); }
        removeEventListener('keydown', tasto, true);
        removeEventListener('keypress', nelCampo, true);
        removeEventListener('keyup', nelCampo, true);
        if (window.visualViewport) visualViewport.removeEventListener('resize', riallinea);
        riallinea();
        cancelAnimationFrame(pad);
        radice.remove();
        aperto = null;
        if (opz.dopo) try { opz.dopo(); } catch (e) {}
        fatto(n);
      }
      function evidenzia() {
        righe.forEach(function (r, i) { r.el.classList.toggle('su', i === scelta); });
        // una riga con un campo di testo: il campo prende la tastiera solo quando la riga è scelta
        var inp = document.activeElement;
        if (inp && inp.tagName === 'INPUT' && radice.contains(inp) && (!righe[scelta] || !righe[scelta].el.contains(inp))) inp.blur();
      }
      function scegli(i, scorri) {
        if (!righe.length) return;
        scelta = (i + righe.length) % righe.length; evidenzia();
        if (scorri && righe[scelta].el.scrollIntoView) righe[scelta].el.scrollIntoView({ block: 'nearest' });
        if (scorri && righe[scelta].campo) righe[scelta].campo.focus();
      }
      function indietro_() {
        if (o.indietro && o.indietro()) return;     // la finestra lo usa da sé (menu a gruppi: dalle voci ai gruppi)
        if (indietro !== null) chiudi(indietro);
      }
      var api = {
        d: d,
        radice: radice,
        riga: function (e, cambia, attiva, campo) { var i = righe.length; righe.push({ el: e, cambia: cambia, attiva: attiva, campo: campo });
          // pointermove e non pointerenter: una riga rifatta sotto il puntatore fermo non deve prendersi la scelta
          e.addEventListener('pointermove', function (ev) { if (ev.pointerType === 'mouse' && scelta !== i) scegli(i); });
          return i; },
        scegli: scegli,
        scelta: function () { return scelta; },
        chiudi: chiudi,
        // rifà il contenuto (dopo un cambio che ne tocca altre parti), restando alla stessa riga
        ricostruisci: function (nuova) {
          var y = radice.scrollTop, inp = document.activeElement, eraCampo = inp && inp.tagName === 'INPUT' && radice.contains(inp);
          d.textContent = ''; righe.length = 0;
          costruisci(api);
          if (typeof nuova === 'number') scelta = nuova;
          scelta = Math.max(0, Math.min(scelta, righe.length - 1));
          evidenzia(); radice.scrollTop = y;
          if (eraCampo && righe[scelta] && righe[scelta].campo) righe[scelta].campo.focus();
        }
      };
      costruisci(api);
      // la prima riga scelta: quella chiesta, se no il primo pulsante
      scelta = typeof o.scelta === 'number' && o.scelta >= 0 && o.scelta < righe.length ? o.scelta : Math.max(0, righe.length - n_pulsanti);
      evidenzia();
      function tasto(e) {
        var k = e.key;
        if (o.tasto && o.tasto(e)) { e.preventDefault(); e.stopImmediatePropagation(); return; }
        var nelCampo = e.target && e.target.tagName === 'INPUT';
        if (nelCampo && k === 'Enter') { scegli(scelta + 1, true); e.preventDefault(); e.stopImmediatePropagation(); return; }
        // le lettere per il campo non devono arrivare al programma: SDL (in ascolto su window) annullerebbe il
        // tasto e nel campo non si scriverebbe niente (Safari, e la tastiera di un PC)
        if (nelCampo && k !== 'ArrowUp' && k !== 'ArrowDown' && k !== 'Escape' && k !== 'Tab') { e.stopPropagation(); return; }
        if (k === 'ArrowUp') scegli(scelta - 1, true);
        else if (k === 'ArrowDown') scegli(scelta + 1, true);
        else if (k === 'ArrowLeft' && righe[scelta].cambia) righe[scelta].cambia(-1);
        else if (k === 'ArrowRight' && righe[scelta].cambia) righe[scelta].cambia(1);
        else if (k === 'Enter' || k === ' ') { if (righe[scelta].attiva) righe[scelta].attiva(); else if (righe[scelta].cambia) righe[scelta].cambia(1); }
        else if (k === 'Escape') indietro_();
        else if (k === 'Tab' && indietro !== null) chiudi(indietro);
        else return;
        // i tasti usati qui non arrivano al programma (SDL li legge da window)
        e.preventDefault(); e.stopImmediatePropagation();
      }
      addEventListener('keydown', tasto, true);
      function nelCampo(e) { var t = e.target; if (t && t.tagName === 'INPUT' && radice.contains(t)) e.stopPropagation(); }
      addEventListener('keypress', nelCampo, true);
      addEventListener('keyup', nelCampo, true);
      // la tastiera del telefono rimpicciolisce la finestra: quando si chiude, la tela deve tornare alla misura giusta
      if (window.visualViewport) visualViewport.addEventListener('resize', riallinea);
      // pad: croce o levetta per muoversi, A conferma, B torna, Start riprende
      var prima = {}, pad = 0, ripeti = 0;
      function premuto(g, b) { return g.buttons[b] && g.buttons[b].pressed; }
      function leggi(t) {
        var pads = navigator.getGamepads ? navigator.getGamepads() : [];
        if (o.pad) { o.pad(pads); if (!chiuso) pad = requestAnimationFrame(leggi); return; }
        var ora = {};
        for (var i = 0; i < pads.length; i++) {
          var g = pads[i]; if (!g) continue;
          var ax = g.axes[0] || 0, ay = g.axes[1] || 0;
          if (premuto(g, 12) || ay < -0.6) ora.su = 1;
          if (premuto(g, 13) || ay > 0.6) ora.giu = 1;
          if (premuto(g, 14) || ax < -0.6) ora.sx = 1;
          if (premuto(g, 15) || ax > 0.6) ora.dx = 1;
          if (premuto(g, 0)) ora.a = 1;
          if (premuto(g, 1)) ora.b = 1;
          if (premuto(g, 9)) ora.start = 1;
        }
        var muovi = ['su', 'giu', 'sx', 'dx'];
        muovi.forEach(function (m) {
          var nuovo = ora[m] && !prima[m], tenuto = ora[m] && prima[m] && t > ripeti;
          if (!nuovo && !tenuto) return;
          ripeti = t + (nuovo ? 400 : 120);
          if (m === 'su') scegli(scelta - 1, true);
          else if (m === 'giu') scegli(scelta + 1, true);
          else if (righe[scelta].cambia) righe[scelta].cambia(m === 'sx' ? -1 : 1);
        });
        if (ora.a && !prima.a) { if (righe[scelta].attiva) righe[scelta].attiva(); else if (righe[scelta].cambia) righe[scelta].cambia(1); }
        if (ora.b && !prima.b) indietro_();
        if (ora.start && !prima.start && indietro !== null) chiudi(indietro);
        // i pulsanti tenuti all'apertura non contano finché non si lasciano
        prima = ora;
        if (!chiuso) pad = requestAnimationFrame(leggi);
      }
      // all'apertura si parte da quello che è già premuto (B o Guide con cui si è aperto il menu)
      (function () {
        var pads = navigator.getGamepads ? navigator.getGamepads() : [];
        for (var i = 0; i < pads.length; i++) if (pads[i]) { prima = { a: premuto(pads[i], 0) ? 1 : 0, b: premuto(pads[i], 1) ? 1 : 0, start: premuto(pads[i], 9) ? 1 : 0 }; }
      })();
      pad = requestAnimationFrame(leggi);
      document.body.appendChild(radice);
      aperto = api;
    });
  }

  function pulsanti(api, nomi, primo) {
    var p = el('div', 'p');
    nomi.forEach(function (nome, n) {
      var b = el('button', n === 0 && primo ? 'primo' : '', nome);
      var i = api.riga(b, null, function () { api.chiudi(n); });
      b.addEventListener('click', function () { api.chiudi(n); });
      b.addEventListener('focus', function () { api.scegli(i); });
      p.appendChild(b);
    });
    api.d.appendChild(p);
  }

  // un tocco sul valore: metà sinistra indietro, metà destra avanti
  function lato(x, ev) { var b = x.getBoundingClientRect(); return ev.clientX < b.left + b.width / 2 ? -1 : 1; }

  // una voce: etichetta, ‹ valore ›, aiuto sotto quando è scelta
  function voce(api, v, imposta) {
    var r = el('div', 'v'), e = el('div', 'e'), c = el('div', 'c');
    e.appendChild(el('div', '', v.etichetta));
    if (v.aiuto) e.appendChild(el('div', 'a', v.aiuto));
    var meno = el('button', 'f', '‹'), x = el('div', 'x'), piu = el('button', 'f', '›');
    meno.type = piu.type = 'button';
    meno.setAttribute('aria-label', 'previous'); piu.setAttribute('aria-label', 'next');
    var i = Math.max(0, v.valori.indexOf(v.valore));
    function mostra() { x.textContent = v.nomi[i] || v.valori[i]; }
    function cambia(passo) {
      i = (i + passo + v.valori.length) % v.valori.length;
      v.valore = v.valori[i];
      mostra();
      imposta(v.chiave, v.valore);
    }
    mostra();
    c.appendChild(meno); c.appendChild(x); c.appendChild(piu);
    r.appendChild(e); r.appendChild(c);
    var n = api.riga(r, cambia, null);
    meno.addEventListener('click', function (ev) { ev.stopPropagation(); api.scegli(n); cambia(-1); });
    piu.addEventListener('click', function (ev) { ev.stopPropagation(); api.scegli(n); cambia(1); });
    x.addEventListener('click', function (ev) { ev.stopPropagation(); api.scegli(n); cambia(lato(x, ev)); });
    e.addEventListener('click', function () { api.scegli(n); });           // un tocco sul nome mostra l'aiuto
    api.d.appendChild(r);
  }

  function imposta(chiave, valore) {
    try { Module.ccall('web_imposta', 'number', ['string', 'string'], [chiave, valore]); }
    catch (e) { console.log('web_imposta: ' + e); }
  }

  // un'immagine RGBA nella memoria del programma (indirizzo p, l x h) come tela
  function tela(p, l, h) {
    var c = document.createElement('canvas');
    c.width = l; c.height = h;
    try {
      var cx = c.getContext('2d'), im = cx.createImageData(l, h);
      im.data.set(Module.HEAPU8.subarray(p, p + l * h * 4));
      cx.putImageData(im, 0, 0);
    } catch (e) { console.log('menu.js: immagine ' + e); }
    return c;
  }
  var sfondi = {};
  // i colori del programma (win_menu_tema) e il suo sfondo, se c'è
  function tema(api, t) {
    if (!t) return;
    var st = api.radice.style;
    [['fa', 'fondo_alto'], ['fb', 'fondo_basso'], ['ba', 'barra'], ['bo', 'bordo'], ['sc', 'scelta'], ['bs', 'bordo_scelta'], ['pa', 'pannello'],
     ['co', 'cornice'], ['te', 'testo'], ['va', 'valore'], ['ti', 'titolo'], ['om', 'ombra'], ['ai', 'aiuto']].forEach(function (c) { st.setProperty('--' + c[0], t[c[1]]); });
    api.radice.classList.add('tema');
    if (t.scacchi) api.radice.classList.add('sc');
    if (t.sfondo && Module.HEAPU8) {
      var k = t.sfondo.p + ':' + t.sfondo.l + 'x' + t.sfondo.h;
      if (!sfondi[k]) sfondi[k] = tela(t.sfondo.p, t.sfondo.l, t.sfondo.h).toDataURL();
      st.backgroundImage = 'url(' + sfondi[k] + ')';
      api.radice.classList.add('img');
    }
  }

  function webMenu(dati) {
    var gruppi = [], perGruppo = {};
    dati.voci.forEach(function (v) {
      var g = v.gruppo || '';
      if (!perGruppo[g]) { perGruppo[g] = []; gruppi.push(g); }
      perGruppo[g].push(v);
    });
    var azioni = dati.azioni || [];
    azioni.forEach(function (a, n) {             // un'azione del programma: una riga in fondo al suo gruppo
      var g = a.gruppo || '';
      if (!perGruppo[g]) { perGruppo[g] = []; gruppi.push(g); }
      perGruppo[g].push({ azione: n, etichetta: a.etichetta, aiuto: a.aiuto });
    });
    var vp = (opz.vociPagina || []).filter(function (v) { return !v.solo || v.solo(); });
    var gPagina = opz.titoloPagina || 'This page';
    var aGruppi = dati.tema && gruppi.length > 1 && gruppi.indexOf('') < 0;
    if (aGruppi && vp.length) { gruppi.push(gPagina); perGruppo[gPagina] = vp; }
    // menu a gruppi, come quello del PC: si parte dalle categorie (livello 0), Invio o un tocco entra nelle
    // voci (livello 1), Esc (o B) dalle voci torna alle categorie e dalle categorie esce
    var g = 0, livello = 0, api_, rigaIniziale = 0;
    if (typeof dati.riapri === 'number' && dati.riapri >= 0 && azioni[dati.riapri]) {   // di ritorno da un'azione: sulla sua riga
      g = Math.max(0, gruppi.indexOf(azioni[dati.riapri].gruppo || '')); livello = 1;
      perGruppo[gruppi[g]].forEach(function (v, n) { if (v.azione === dati.riapri) rigaIniziale = n; });
    }
    // la riga di un'azione: la scritta e ›; scelta, il menu si chiude con 100 + il suo numero
    function rigaAzione(api, v) {
      var riga = el('div', 'v'), e = el('div', 'e'), c = el('div', 'c'), b = el('button', 'f', '›');
      b.type = 'button';
      e.appendChild(el('div', '', v.etichetta));
      if (v.aiuto) e.appendChild(el('div', 'a', v.aiuto));
      c.appendChild(b); riga.appendChild(e); riga.appendChild(c);
      function apri() { api_.chiudi(100 + v.azione); }
      api.riga(riga, function (passo) { if (passo > 0) apri(); }, apri);
      riga.addEventListener('click', function (ev) { if (api.finta) return; ev.stopPropagation(); apri(); });
      api.d.appendChild(riga);
    }
    function voceO(api, v, f) { if (typeof v.azione === 'number') rigaAzione(api, v); else voce(api, v, f); }
    function impostaV(v) { return function (k, val) { if (perGruppo[gPagina] === vp && vp.indexOf(v) >= 0) { v.valore = val; if (v.cambia) v.cambia(val); } else imposta(k, val); }; }
    function entra(n, riga) {
      g = n; livello = 1;
      api_.ricostruisci(riga || 0);
    }
    function costruisci(api) {
      api_ = api;
      tema(api, dati.tema);
      api.d.appendChild(el('h1', '', dati.tema && dati.tema.scritta ? dati.tema.scritta : dati.titolo));
      api.d.appendChild(el('p', 'sotto', dati.sotto || ''));
      if (aGruppi) {
        var gr = el('div', 'gr'), gl = el('div', 'gl'), gv = el('div', 'gv');
        gr.appendChild(gl); gr.appendChild(gv); api.d.appendChild(gr);
        gruppi.forEach(function (nome, n) {
          var b = el('div', 'g' + (n === g ? ' at' : ''), nome);
          if (livello === 0) {
            var i = api.riga(b, function (passo) { if (passo > 0) entra(n); }, function () { entra(n); });
            b.addEventListener('pointermove', function (ev) { if (ev.pointerType === 'mouse' && g !== n) { g = n; api.ricostruisci(i); } });
          }
          b.addEventListener('click', function () { if (livello === 0 && g === n) entra(n); else { g = n; livello = 0; api.ricostruisci(n); } });
          gl.appendChild(b);
        });
        var d0 = api.d;
        api.d = gv;
        perGruppo[gruppi[g]].forEach(function (v, n) {
          if (livello === 1) voceO(api, v, impostaV(v));
          else {           // nelle categorie le voci si vedono, e un tocco ci entra
            var finta = { d: gv, riga: function () { return -1; }, scegli: function () {}, finta: true };
            voceO(finta, v, impostaV(v));
            gv.lastChild.addEventListener('click', function (ev) { ev.stopPropagation(); entra(g, n); }, true);
          }
        });
        api.d = d0;
      } else {
        gruppi.forEach(function (nome) {
          if (nome) api.d.appendChild(el('h2', '', nome));
          perGruppo[nome].forEach(function (v) { voceO(api, v, imposta); });
        });
        if (vp.length) {
          api.d.appendChild(el('h2', '', gPagina));
          vp.forEach(function (v) { voce(api, v, function (k, val) { v.valore = val; if (v.cambia) v.cambia(val); }); });
        }
      }
      pulsanti(api, dati.pulsanti, true);
    }
    return finestra(costruisci, dati.pulsanti.length, dati.in_gioco ? 0 : null, {
      scelta: aGruppi ? rigaIniziale : undefined,
      indietro: function () { if (aGruppi && livello === 1) { livello = 0; api_.ricostruisci(g); return true; } return false; }
    });
  }

  // codici di Windows (VK_) dei tasti, da KeyboardEvent.code (come la tabella di winfinto_sdl.c)
  var VK = { Escape: 0x1b, Enter: 0x0d, NumpadEnter: 0x0d, Space: 0x20, Tab: 0x09, Backspace: 0x08, ShiftLeft: 0x10, ShiftRight: 0x10,
    ControlLeft: 0x11, ControlRight: 0x11, AltLeft: 0x12, AltRight: 0x12, ArrowLeft: 0x25, ArrowUp: 0x26, ArrowRight: 0x27, ArrowDown: 0x28,
    PageUp: 0x21, PageDown: 0x22, End: 0x23, Home: 0x24, Insert: 0x2d, Delete: 0x2e, CapsLock: 0x14, Pause: 0x13,
    Minus: 0xbd, Equal: 0xbb, BracketLeft: 0xdb, BracketRight: 0xdd, Semicolon: 0xba, Quote: 0xde, Backquote: 0xc0, Backslash: 0xdc,
    Comma: 0xbc, Period: 0xbe, Slash: 0xbf, NumpadMultiply: 0x6a, NumpadAdd: 0x6b, NumpadSubtract: 0x6d, NumpadDecimal: 0x6e, NumpadDivide: 0x6f };
  function vk(code) {
    if (VK[code]) return VK[code];
    var m = /^Key([A-Z])$/.exec(code); if (m) return m[1].charCodeAt(0);
    m = /^Digit([0-9])$/.exec(code); if (m) return m[1].charCodeAt(0);
    m = /^F([0-9]+)$/.exec(code); if (m && +m[1] >= 1 && +m[1] <= 12) return 0x6f + +m[1];
    m = /^Numpad([0-9])$/.exec(code); if (m) return 0x60 + +m[1];
    return 0;
  }

  /* Module.webSchermata(dati): una schermata del progetto (win_schermata): barre, scelte (‹ valore ›, con
   * barra, lucchetto o testo), immagine, tabella, pulsanti. Ogni cambio passa al programma, che ne fa i
   * conti (cambiata, conferma) e rende lo stato nuovo, che la pagina rimostra. Rende come la schermata
   * SDL: l'indice della barra, n_barre + l'indice del pulsante, oppure `indietro`. */
  function webSchermata(dati) {
    var s = dati, nb = s.barre.length, ns = s.scelte.length, immagine = null, serie = null;
    function stato() {
      try { var j = Module.ccall('web_schermata_stato', 'string', [], []); if (j && j !== 'null') s = JSON.parse(j); }
      catch (e) { console.log('web_schermata_stato: ' + e); }
    }
    function chiama(nome, tipi, arg) {
      try { return Module.ccall(nome, 'number', tipi, arg); } catch (e) { console.log(nome + ': ' + e); return 0; }
    }
    var api_;
    function costruisci(api) {
      api_ = api;
      tema(api, s.tema);
      api.d.appendChild(el('h1', '', s.titolo));
      if (s.tasto || s.pad) {
        api.d.appendChild(el('p', 'tasto', s.sotto || (s.pad ? 'Press a button' : 'Press a key')));
        var p = el('div', 'p'), b = el('button', '', 'Back');
        b.addEventListener('click', function () { api.chiudi(s.indietro); });
        p.appendChild(b); api.d.appendChild(p);
        return;
      }
      var corpo = el('div', 'sc2'), sx = el('div', 'sx');
      corpo.appendChild(sx); api.d.appendChild(corpo);
      if (s.immagine) {
        var im = el('div', 'im');
        if (!immagine || serie !== s.immagine.serie + ':' + s.immagine.p) {
          immagine = tela(s.immagine.p, s.immagine.l, s.immagine.h);
          serie = s.immagine.serie + ':' + s.immagine.p;
          // le figure piccole a pixel netti; quelle grandi (oltre 128 di larghezza, come nel menu SDL) lisce
          if (s.immagine.l > 128) immagine.style.imageRendering = 'auto';
        }
        var cf = el('div', 'cf');
        cf.appendChild(immagine);
        im.appendChild(cf);
        if (s.sotto_immagine) im.appendChild(el('div', 'si', s.sotto_immagine));
        corpo.appendChild(im);
      }
      var d0 = api.d;
      api.d = sx;
      s.barre.forEach(function (nome, i) {
        var b = el('button', 'b', nome);
        b.type = 'button';
        api.riga(b, null, function () { api.chiudi(i); });
        b.addEventListener('click', function () { api.chiudi(i); });
        sx.appendChild(b);
      });
      s.scelte.forEach(function (v, r) { scelta(api, v, r); });
      if (s.tabella.length) {
        var t = el('table', 'tb'), testa = true;
        s.tabella.forEach(function (riga) {
          if (riga === '') { var tr0 = el('tr'); tr0.appendChild(el('td', '', ' ')); t.appendChild(tr0); testa = true; return; }
          var tr = el('tr', testa ? 'int' : '');
          riga.split('\t').forEach(function (c) { tr.appendChild(el('td', '', c)); });
          t.appendChild(tr); testa = false;
        });
        sx.appendChild(t);
      }
      api.d = d0;
      if (s.sotto) api.d.appendChild(el('p', 'sotto', s.sotto));
      if (s.pulsanti.length) {
        var p = el('div', 'p');
        s.pulsanti.forEach(function (nome, n) {
          var b = el('button', n === 0 ? 'primo' : '', nome);
          b.type = 'button';
          api.riga(b, function (passo) {       // sinistra e destra passano da un pulsante all'altro
            api.scegli(nb + ns + (n + passo + s.pulsanti.length) % s.pulsanti.length);
          }, function () { api.chiudi(nb + n); });
          b.addEventListener('click', function () { api.chiudi(nb + n); });
          p.appendChild(b);
        });
        api.d.appendChild(p);
      }
    }
    // una scelta: etichetta, ‹ valore › (con barra), lucchetto, oppure un campo di testo
    function scelta(api, v, r) {
      var riga = el('div', 'v' + (v.lucchetto === 2 ? ' chiusa' : '')), e = el('div', 'e'), c = el('div', 'c');
      e.appendChild(el('div', '', v.etichetta));
      if (v.aiuto) e.appendChild(el('div', 'a', v.aiuto));
      riga.appendChild(e); riga.appendChild(c);
      var n;
      if (typeof v.testo === 'string') {
        var inp = el('input');
        inp.type = 'text'; inp.value = v.testo; inp.maxLength = v.testo_max; inp.autocomplete = 'off'; inp.spellcheck = false;
        inp.addEventListener('input', function () {
          chiama('web_schermata_testo', ['number', 'string'], [r, inp.value]);
          stato();
        });
        // uscendo dal campo si mostra il testo come l'ha tenuto il programma (senza rifare la schermata:
        // il tocco che ha fatto uscire dal campo, su un pulsante, deve arrivare al pulsante)
        inp.addEventListener('blur', function () { var t = s.scelte[r] && s.scelte[r].testo; if (typeof t === 'string') inp.value = t; riallinea(); });
        inp.autocapitalize = 'characters';
        inp.addEventListener('focus', function () { if (api.scelta() !== n) api.scegli(n); });
        c.appendChild(inp);
        n = api.riga(riga, null, function () { inp.focus(); }, inp);
        api.d.appendChild(riga);
        return;
      }
      var meno = el('button', 'f', '‹'), x = el('div', 'x', v.nomi[v.scelto] || ''), piu = el('button', 'f', '›');
      meno.type = piu.type = 'button';
      var val = el('div');
      val.style.display = 'flex'; val.style.flexDirection = 'column';
      var fila = el('div', 'c');
      fila.appendChild(meno); fila.appendChild(x); fila.appendChild(piu);
      val.appendChild(fila);
      if (v.barra && v.nomi.length > 1) {
        var ba = el('div', 'ba'), pieno = el('i');
        pieno.style.width = (100 * v.scelto / (v.nomi.length - 1)) + '%';
        ba.appendChild(pieno); val.appendChild(ba);
      }
      c.appendChild(val);
      function cambia(passo) {
        if (v.lucchetto === 2 || v.nomi.length < 2) return;
        var nuovo = v.scelto + passo;
        if (v.barra) nuovo = Math.max(0, Math.min(v.nomi.length - 1, nuovo));
        else nuovo = (nuovo + v.nomi.length) % v.nomi.length;
        if (chiama('web_schermata_valore', ['number', 'number'], [r, nuovo])) { stato(); api_.ricostruisci(); }
      }
      function conferma() { chiama('web_schermata_conferma', ['number'], [r]); stato(); api_.ricostruisci(); }
      if (v.lucchetto) {
        var lu = el('button', v.lucchetto === 2 ? 'lu chiuso' : 'lu', v.lucchetto === 2 ? '🔒' : '🔓');
        lu.type = 'button';
        lu.setAttribute('aria-label', v.lucchetto === 2 ? 'unlock' : 'lock');
        lu.addEventListener('click', function (ev) { ev.stopPropagation(); api.scegli(n); conferma(); });
        c.appendChild(lu);
      }
      n = api.riga(riga, cambia, v.lucchetto ? conferma : null);
      meno.addEventListener('click', function (ev) { ev.stopPropagation(); api.scegli(n); cambia(-1); });
      piu.addEventListener('click', function (ev) { ev.stopPropagation(); api.scegli(n); cambia(1); });
      x.addEventListener('click', function (ev) { ev.stopPropagation(); api.scegli(n); cambia(lato(x, ev)); });
      e.addEventListener('click', function () { api.scegli(n); });
      api.d.appendChild(riga);
    }
    var tasto = 0, lasciati = {};
    var tutti = nb + ns + s.pulsanti.length;
    return finestra(costruisci, s.pulsanti.length, s.indietro >= 0 ? s.indietro : null, {
      scelta: s.tasto || s.pad ? 0 : (s.fuoco >= 0 && s.fuoco < tutti ? s.fuoco : 0),
      // aspetta un elemento del pad (numeri di win_pad_elemento, dalla disposizione "standard" del browser):
      // conta solo se prima lo si è visto lasciato; Guide per lasciar stare
      pad: s.pad ? function (pads) {
        var BOT = { 0: 0, 1: 1, 2: 2, 3: 3, 4: 4, 5: 5, 6: 14, 7: 15, 8: 6, 9: 7, 10: 8, 11: 9, 12: 10, 13: 11, 14: 12, 15: 13 };
        var val = {};
        for (var i = 0; i < pads.length; i++) {
          var g = pads[i]; if (!g) continue;
          if (g.buttons[16] && g.buttons[16].pressed) { api_.chiudi(s.indietro); return; }
          for (var b in BOT) if (g.buttons[b]) val[BOT[b]] = Math.max(val[BOT[b]] || 0, g.buttons[b].value || (g.buttons[b].pressed ? 1 : 0));
          for (var a = 0; a < 4 && a < g.axes.length; a++) {
            var v = g.axes[a] || 0, e0 = 16 + 2 * a;
            val[e0] = Math.max(val[e0] || 0, v < 0 ? -v : 0);
            val[e0 + 1] = Math.max(val[e0 + 1] || 0, v > 0 ? v : 0);
          }
        }
        for (var e = 0; e < 24; e++) {
          var x = val[e] || 0;
          if (x < 0.3) lasciati[e] = 1;
          else if (x > 0.6 && lasciati[e]) { tasto = -(e + 1); api_.chiudi(0); return; }
        }
      } : null,
      tasto: s.tasto ? function (e) {
        if (e.key === 'Escape') { api_.chiudi(s.indietro); return true; }
        var k = vk(e.code);
        if (k && !e.repeat) { tasto = k; api_.chiudi(0); return true; }
        return false;
      } : null,
      fine: function (f) { chiama('web_schermata_fine', ['number', 'number'], [s.tasto || s.pad ? 0 : f, tasto]); }
    });
  }

  function webPagina(dati) {
    return finestra(function (api) {
      api.d.appendChild(el('h1', '', dati.titolo));
      api.d.appendChild(el('p', 'sotto', dati.sotto || ''));
      var t = el('table'), colonne = 1;
      dati.righe.forEach(function (r) { colonne = Math.max(colonne, r.replace(/^[*#]/, '').split('\t').length); });
      dati.righe.forEach(function (r) {
        var tr = el('tr');
        if (r[0] === '*') { tr.className = 'ev'; r = r.slice(1); }
        else if (r[0] === '#') { tr.className = 'int'; r = r.slice(1); }
        var celle = r.split('\t');
        celle.forEach(function (c, i) {
          var td = el('td', '', c);
          if (i === celle.length - 1 && celle.length < colonne) td.colSpan = colonne - i;   // una riga senza colonne non le allarga
          tr.appendChild(td);
        });
        t.appendChild(tr);
      });
      api.d.appendChild(t);
      pulsanti(api, dati.pulsanti, true);
    }, dati.pulsanti.length, dati.pulsanti.length - 1);
  }

  function crea(o) {
    opz = o || {};
    if (!window.Module) window.Module = {};
    Module.webMenu = webMenu;
    Module.webPagina = webPagina;
    Module.webSchermata = webSchermata;
    return { apri: apri };
  }

  // il menu durante il gioco, al prossimo giro del programma
  function apri() {
    if (aperto) return;
    try { Module._web_apri_menu(); } catch (e) { console.log('web_apri_menu: ' + e); }
  }

  window.Menu = { crea: crea, apri: apri, aperto: function () { return !!aperto; } };
})();
