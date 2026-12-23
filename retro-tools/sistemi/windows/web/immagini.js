/* immagini.js — legge nel browser i file di un gioco da quello che chi gioca sceglie dal suo
 * dispositivo: un'immagine del CD (ISO, oppure BIN con o senza CUE), uno zip, o una cartella.
 * Non copia niente: restituisce un elenco di "voci", ognuna con il modo di leggerne il contenuto.
 *
 *   var r = await Immagini.daFile(files);       // files: i File scelti (input type=file, anche più d'uno)
 *   r.tipo     'iso' | 'bin' | 'zip' | 'cartella'
 *   r.voci     [{ percorso: 'CARTELLA/FILE.EXT', dimensione, blob }]  oppure, al posto di blob,
 *              pezzi: funzione che dà un generatore asincrono di Uint8Array (BIN grezzi, zip compressi)
 *   r.audio    tracce audio del CD (solo con il CUE): [{ traccia: 2, percorso: '02.wav', dimensione, blob }]
 *
 * Immagini.trova(voci, 'Gioco.exe') cerca un file senza badare a maiuscole e cartelle;
 * Immagini.sha1(blob) dà l'impronta in esadecimale; Immagini.tutto(voce) dà il contenuto intero.
 * ISO 9660 con i nomi lunghi Joliet se ci sono; BIN a settori grezzi da 2352 byte (modo 1 e modo 2);
 * zip senza compressione o con deflate (serve DecompressionStream), non zip64.
 * Va anche in Node (per le prove). (retro-tools, licenza MIT) */
(function (radice) {
  'use strict';
  var SETTORE = 2048, GREZZO = 2352;

  async function byte(blob, da, quanti) {
    return new Uint8Array(await blob.slice(da, da + quanti).arrayBuffer());
  }
  function le32(b, o) { return (b[o] | b[o + 1] << 8 | b[o + 2] << 16 | b[o + 3] << 24) >>> 0; }
  function le16(b, o) { return b[o] | b[o + 1] << 8; }
  function latino(b) { var s = ''; for (var i = 0; i < b.length; i++) s += String.fromCharCode(b[i]); return s; }

  /* --- settori: l'immagine vista come settori da 2048 byte di dati ------------------------------ */
  // inizio: dove comincia la traccia dei dati nel file; grezzo: settori da 2352; salto: 16 (modo 1) o 24 (modo 2)
  function Settori(blob, inizio, grezzo, salto) {
    this.blob = blob; this.inizio = inizio || 0; this.grezzo = !!grezzo; this.salto = salto || 16;
  }
  Settori.prototype.leggi = async function (lba, n) {
    if (!this.grezzo) return byte(this.blob, this.inizio + lba * SETTORE, n * SETTORE);
    var g = await byte(this.blob, this.inizio + lba * GREZZO, n * GREZZO);
    var fatti = Math.floor(g.length / GREZZO), out = new Uint8Array(fatti * SETTORE);
    for (var k = 0; k < fatti; k++) out.set(g.subarray(k * GREZZO + this.salto, k * GREZZO + this.salto + SETTORE), k * SETTORE);
    return out;
  };
  // un file dell'immagine: blob (se i dati sono di seguito nel file) o pezzi
  Settori.prototype.voce = function (percorso, lba, dimensione) {
    var s = this, v = { percorso: percorso, dimensione: dimensione };
    if (!s.grezzo) v.blob = s.blob.slice(s.inizio + lba * SETTORE, s.inizio + lba * SETTORE + dimensione);
    else v.pezzi = async function* () {
      var PER_VOLTA = 512, settori = Math.ceil(dimensione / SETTORE), resta = dimensione;
      for (var k = 0; k < settori; k += PER_VOLTA) {
        var p = await s.leggi(lba + k, Math.min(PER_VOLTA, settori - k));
        if (p.length > resta) p = p.subarray(0, resta);
        if (!p.length) throw new Error('image is truncated: ' + percorso);
        resta -= p.length;
        yield p;
      }
    };
    return v;
  };

  async function settoriDi(blob, inizio) {
    var t = await byte(blob, inizio || 0, 16);
    var sinc = t.length === 16 && t[0] === 0 && t[11] === 0;
    for (var k = 1; sinc && k < 11; k++) sinc = t[k] === 0xff;
    return sinc ? new Settori(blob, inizio, true, t[15] === 2 ? 24 : 16) : new Settori(blob, inizio, false);
  }

  /* --- ISO 9660 ------------------------------------------------------------------------------- */
  async function leggiIso(settori) {
    var radiceDir = null, joliet = false;
    for (var n = 16; n < 32; n++) {
      var d = await settori.leggi(n, 1);
      if (d.length < SETTORE || latino(d.subarray(1, 6)) !== 'CD001') {
        if (n === 16) throw new Error('not a CD image (no ISO 9660 file system)');
        break;
      }
      if (d[0] === 255) break;
      if (d[0] === 1 && !radiceDir) radiceDir = { lba: le32(d, 158), dim: le32(d, 166) };
      if (d[0] === 2 && d[88] === 0x25 && d[89] === 0x2f && (d[90] === 0x40 || d[90] === 0x43 || d[90] === 0x45)) {
        radiceDir = { lba: le32(d, 158), dim: le32(d, 166) }; joliet = true;
      }
    }
    if (!radiceDir) throw new Error('not a CD image (no volume descriptor)');
    var voci = [], visti = 0;
    async function cartella(lba, dim, prefisso, livello) {
      if (livello > 16 || ++visti > 20000) return;
      var d = await settori.leggi(lba, Math.ceil(dim / SETTORE));
      for (var o = 0; o < dim && o < d.length;) {
        var l = d[o];
        if (!l) { o = (Math.floor(o / SETTORE) + 1) * SETTORE; continue; }     // il resto del settore è vuoto
        var ln = d[o + 32], nb = d.subarray(o + 33, o + 33 + ln), nome;
        if (!(ln === 1 && (nb[0] === 0 || nb[0] === 1))) {                      // non "." e ".."
          if (joliet) { nome = ''; for (var k = 0; k + 1 < ln; k += 2) nome += String.fromCharCode(nb[k] << 8 | nb[k + 1]); }
          else nome = latino(nb);
          nome = nome.replace(/;\d+$/, '');
          if (!joliet) nome = nome.replace(/\.$/, '');
          var el = le32(d, o + 2), ed = le32(d, o + 10);
          if (d[o + 25] & 2) await cartella(el, ed, prefisso + nome + '/', livello + 1);
          else voci.push(settori.voce(prefisso + nome, el, ed));
        }
        o += l;
      }
    }
    await cartella(radiceDir.lba, radiceDir.dim, '', 0);
    return voci;
  }

  /* --- CUE ------------------------------------------------------------------------------------ */
  // -> [{ numero, audio, modo, file, wave, inizio (in settori, nel suo file), pausa (INDEX 00 o null) }]
  function leggiCue(testo) {
    var tracce = [], file = null, wave = false, t = null;
    testo.split(/\r?\n/).forEach(function (riga) {
      var m;
      if ((m = /^\s*FILE\s+(?:"([^"]*)"|(\S+))\s*(\S*)/i.exec(riga))) { file = m[1] !== undefined ? m[1] : m[2]; wave = /WAVE/i.test(m[3]); }
      else if ((m = /^\s*TRACK\s+(\d+)\s+(\S+)/i.exec(riga))) {
        t = { numero: Number(m[1]), audio: /AUDIO/i.test(m[2]), modo: m[2].toUpperCase(), file: file, wave: wave, inizio: 0, pausa: null };
        tracce.push(t);
      } else if (t && (m = /^\s*INDEX\s+(\d+)\s+(\d+):(\d+):(\d+)/i.exec(riga))) {
        var settori = (Number(m[2]) * 60 + Number(m[3])) * 75 + Number(m[4]);
        if (Number(m[1]) === 0) t.pausa = settori; else if (Number(m[1]) === 1) t.inizio = settori;
        t.file = t.file || file;
      }
    });
    return tracce;
  }

  function intestazioneWav(byteDati) {
    var b = new DataView(new ArrayBuffer(44)), scrivi = function (o, s) { for (var k = 0; k < s.length; k++) b.setUint8(o + k, s.charCodeAt(k)); };
    scrivi(0, 'RIFF'); b.setUint32(4, 36 + byteDati, true); scrivi(8, 'WAVEfmt '); b.setUint32(16, 16, true);
    b.setUint16(20, 1, true); b.setUint16(22, 2, true); b.setUint32(24, 44100, true); b.setUint32(28, 176400, true);
    b.setUint16(32, 4, true); b.setUint16(34, 16, true); scrivi(36, 'data'); b.setUint32(40, byteDati, true);
    return new Uint8Array(b.buffer);
  }
  function due(n) { return (n < 10 ? '0' : '') + n; }

  async function daCue(cue, altri) {
    var tracce = leggiCue(await cue.text());
    if (!tracce.length) throw new Error('the .cue file lists no tracks');
    function fileDi(nome) {
      var base = String(nome || '').replace(/^.*[\\/]/, '').toLowerCase();
      for (var k = 0; k < altri.length; k++) if (altri[k].name.toLowerCase() === base) return altri[k];
      var nomi = {}; tracce.forEach(function (t) { nomi[t.file] = 1; });
      return Object.keys(nomi).length === 1 && altri.length === 1 ? altri[0] : null;   // un solo BIN, nome diverso
    }
    var dati = tracce.filter(function (t) { return !t.audio; })[0], voci = [], audio = [];
    if (dati) {
      var f = fileDi(dati.file);
      if (!f) throw new Error('choose the .cue together with its file "' + dati.file + '"');
      var cotto = /2048/.test(dati.modo), inizio = dati.inizio * (cotto ? SETTORE : GREZZO);
      voci = await leggiIso(cotto ? new Settori(f, inizio, false) : new Settori(f, inizio, true, /MODE2/.test(dati.modo) ? 24 : 16));
    }
    tracce.forEach(function (t, k) {
      if (!t.audio) return;
      var f = fileDi(t.file);
      if (!f) return;                                 // il file di questa traccia non è stato scelto: senza
      var nome = due(t.numero) + '.wav';
      if (t.wave) {
        var sola = tracce.filter(function (x) { return x.file === t.file; }).length === 1;
        if (sola) audio.push({ traccia: t.numero, percorso: nome, dimensione: f.size, blob: f });
        return;
      }
      var dopo = tracce[k + 1], fine = f.size;
      if (dopo && dopo.file === t.file) fine = (dopo.pausa !== null ? dopo.pausa : dopo.inizio) * GREZZO;
      var da = t.inizio * GREZZO;
      if (fine <= da) return;
      var b = new Blob([intestazioneWav(fine - da), f.slice(da, fine)]);
      audio.push({ traccia: t.numero, percorso: nome, dimensione: b.size, blob: b });
    });
    return { tipo: 'bin', voci: voci, audio: audio };
  }

  /* --- zip ------------------------------------------------------------------------------------ */
  async function leggiZip(file) {
    var coda = Math.min(file.size, 65557), c = await byte(file, file.size - coda, coda), fine = -1;
    for (var o = c.length - 22; o >= 0; o--) if (le32(c, o) === 0x06054b50) { fine = o; break; }
    if (fine < 0) throw new Error('not a zip file');
    var quanti = le16(c, fine + 10), dimDir = le32(c, fine + 12), posDir = le32(c, fine + 16);
    if (quanti === 0xffff || posDir === 0xffffffff) throw new Error('zip64 archives are not supported: use a smaller zip or a CD image');
    var d = await byte(file, posDir, dimDir), voci = [], utf8 = new TextDecoder('utf-8');
    for (var p = 0, k = 0; k < quanti && p + 46 <= d.length; k++) {
      if (le32(d, p) !== 0x02014b50) throw new Error('damaged zip file');
      var segni = le16(d, p + 8), metodo = le16(d, p + 10), compresso = le32(d, p + 20), dim = le32(d, p + 24);
      var ln = le16(d, p + 28), le = le16(d, p + 30), lc = le16(d, p + 32), locale = le32(d, p + 42);
      var nb = d.subarray(p + 46, p + 46 + ln), nome = (segni & 0x800) ? utf8.decode(nb) : latino(nb);
      p += 46 + ln + le + lc;
      nome = nome.replace(/\\/g, '/');
      if (/\/$/.test(nome)) continue;
      if (metodo !== 0 && metodo !== 8) throw new Error('zip: unsupported compression in ' + nome);
      voci.push(voceZip(file, nome, metodo, locale, compresso, dim));
    }
    return voci;
  }
  function voceZip(file, nome, metodo, locale, compresso, dim) {
    async function dati() {
      var h = await byte(file, locale, 30);
      if (le32(h, 0) !== 0x04034b50) throw new Error('damaged zip file: ' + nome);
      var da = locale + 30 + le16(h, 26) + le16(h, 28);
      return file.slice(da, da + compresso);
    }
    return { percorso: nome, dimensione: dim, pezzi: async function* () {
      var b = await dati();
      if (metodo === 0) { for (var o = 0; o < b.size; o += 4 << 20) yield await byte(b, o, 4 << 20); return; }
      if (typeof DecompressionStream === 'undefined') throw new Error('this browser cannot unpack zip files: use a CD image');
      var lettore = b.stream().pipeThrough(new DecompressionStream('deflate-raw')).getReader();
      for (;;) { var r = await lettore.read(); if (r.done) break; yield r.value; }
    } };
  }

  /* --- ingresso ------------------------------------------------------------------------------- */
  function est(f) { var m = /\.([^.\/\\]+)$/.exec(f.name); return m ? m[1].toLowerCase() : ''; }

  async function daFile(files) {
    files = Array.prototype.slice.call(files);
    if (!files.length) throw new Error('no file chosen');
    var cue = files.filter(function (f) { return est(f) === 'cue'; })[0];
    if (cue) return daCue(cue, files.filter(function (f) { return f !== cue; }));
    var zip = files.filter(function (f) { return est(f) === 'zip'; })[0];
    if (zip) return { tipo: 'zip', voci: await leggiZip(zip), audio: [] };
    if (files.length === 1 && !files[0].webkitRelativePath) {
      var f = files[0], t = await byte(f, 0, 4);
      if (le32(t, 0) === 0x04034b50) return { tipo: 'zip', voci: await leggiZip(f), audio: [] };
      var s = await settoriDi(f, 0);
      return { tipo: s.grezzo ? 'bin' : 'iso', voci: await leggiIso(s), audio: [] };
    }
    // una cartella (webkitdirectory) o più file sciolti
    return { tipo: 'cartella', audio: [], voci: files.map(function (f) {
      return { percorso: (f.webkitRelativePath || f.name).replace(/\\/g, '/'), dimensione: f.size, blob: f };
    }) };
  }

  function trova(voci, nome) {
    var n = nome.toLowerCase();
    for (var k = 0; k < voci.length; k++) {
      var p = voci[k].percorso.toLowerCase();
      if (p === n || p.slice(-(n.length + 1)) === '/' + n) return voci[k];
    }
    return null;
  }

  async function tutto(voce) {
    if (voce.blob) return new Uint8Array(await voce.blob.arrayBuffer());
    var out = new Uint8Array(voce.dimensione), o = 0;
    for await (var p of voce.pezzi()) { if (o + p.length > out.length) throw new Error('wrong size: ' + voce.percorso); out.set(p, o); o += p.length; }
    return o === out.length ? out : out.subarray(0, o);
  }

  function sha1Puro(d) {
    var h = [0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0], n = d.length;
    var tot = ((n + 8) >> 6) + 1 << 6, m = new Uint8Array(tot), w = new Int32Array(80);
    m.set(d); m[n] = 0x80;
    new DataView(m.buffer).setUint32(tot - 4, n * 8 >>> 0); new DataView(m.buffer).setUint32(tot - 8, Math.floor(n / 0x20000000));
    var v = new DataView(m.buffer);
    for (var o = 0; o < tot; o += 64) {
      for (var i = 0; i < 16; i++) w[i] = v.getInt32(o + i * 4);
      for (i = 16; i < 80; i++) { var x = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = x << 1 | x >>> 31; }
      var a = h[0], b = h[1], c = h[2], dd = h[3], e = h[4];
      for (i = 0; i < 80; i++) {
        var f = i < 20 ? (b & c | ~b & dd) + 0x5a827999 : i < 40 ? (b ^ c ^ dd) + 0x6ed9eba1 : i < 60 ? (b & c | b & dd | c & dd) + 0x8f1bbcdc : (b ^ c ^ dd) + 0xca62c1d6;
        var t = (a << 5 | a >>> 27) + f + e + w[i] | 0;
        e = dd; dd = c; c = b << 30 | b >>> 2; b = a; a = t;
      }
      h[0] = h[0] + a | 0; h[1] = h[1] + b | 0; h[2] = h[2] + c | 0; h[3] = h[3] + dd | 0; h[4] = h[4] + e | 0;
    }
    return h.map(function (x) { return ('0000000' + (x >>> 0).toString(16)).slice(-8); }).join('');
  }
  async function sha1(blobOByte) {
    var d = blobOByte instanceof Uint8Array ? blobOByte : new Uint8Array(await blobOByte.arrayBuffer());
    var c = typeof crypto !== 'undefined' && crypto.subtle;        // manca nelle pagine http (non sicure)
    if (!c) return sha1Puro(d);
    return latino(new Uint8Array(await c.digest('SHA-1', d))).replace(/[\s\S]/g, function (x) { return ('0' + x.charCodeAt(0).toString(16)).slice(-2); });
  }

  var Immagini = { daFile: daFile, trova: trova, tutto: tutto, sha1: sha1, sha1Puro: sha1Puro, leggiCue: leggiCue };
  if (typeof module !== 'undefined' && module.exports) module.exports = Immagini; else radice.Immagini = Immagini;
})(typeof self !== 'undefined' ? self : this);
