/* deposito.js — tiene nel browser i file di un gioco, così chi gioca li sceglie una volta sola.
 * Usa la memoria privata del sito (OPFS, navigator.storage.getDirectory): serve una pagina sicura
 * (https o localhost). Dove non c'è, i file restano in memoria finché la pagina è aperta
 * (persistente: false) e alla visita dopo vanno scelti di nuovo.
 *
 *   var d = await Deposito.apri('nome-del-gioco');
 *   d.persistente                       true se i file restano fra una visita e l'altra
 *   await d.elenco()                    [{ percorso, dimensione }] dell'ultima importazione finita, o []
 *   await d.importa(voci, avanza)       voci come quelle di immagini.js; avanza(byteFatti, byteTotali, percorso)
 *   await d.blob('BNK/PISTA.BD')        il contenuto (senza badare alle maiuscole), o null
 *   await d.svuota()
 *
 * Un'importazione interrotta non lascia un deposito a metà: l'elenco si scrive solo alla fine.
 * (retro-tools, licenza MIT) */
(function (radice) {
  'use strict';
  var ELENCO = '.elenco.json';

  async function cartellaDi(base, percorso, crea) {
    var parti = percorso.split('/').filter(Boolean), nome = parti.pop(), d = base;
    for (var k = 0; k < parti.length; k++) d = await d.getDirectoryHandle(parti[k], { create: crea });
    return { cartella: d, nome: nome };
  }

  function Opfs(base) { this.base = base; this.persistente = true; this.indice = null; }
  Opfs.prototype.elenco = async function () {
    if (this.indice) return this.indice;
    try {
      var f = await (await this.base.getFileHandle(ELENCO)).getFile();
      this.indice = JSON.parse(await f.text());
    } catch (e) { this.indice = []; }
    return this.indice;
  };
  Opfs.prototype.svuota = async function () {
    this.indice = [];
    var nomi = [];
    for await (var nome of this.base.keys()) nomi.push(nome);
    for (var k = 0; k < nomi.length; k++) await this.base.removeEntry(nomi[k], { recursive: true });
  };
  Opfs.prototype.importa = async function (voci, avanza) {
    await this.svuota();
    var totale = voci.reduce(function (s, v) { return s + v.dimensione; }, 0), fatti = 0, elenco = [];
    for (var k = 0; k < voci.length; k++) {
      var v = voci[k], dove = await cartellaDi(this.base, v.percorso, true);
      var w = await (await dove.cartella.getFileHandle(dove.nome, { create: true })).createWritable();
      try {
        var scritti = 0;
        if (v.blob) {
          for (var o = 0; o < v.blob.size; o += 4 << 20) {
            var p = v.blob.slice(o, o + (4 << 20));
            await w.write(p); scritti += p.size;
            if (avanza) avanza(fatti + scritti, totale, v.percorso);
          }
        } else {
          for await (var pezzo of v.pezzi()) {
            await w.write(pezzo); scritti += pezzo.length;
            if (avanza) avanza(fatti + scritti, totale, v.percorso);
          }
        }
        await w.close();
      } catch (e) { try { await w.abort(); } catch (x) {} throw e; }
      fatti += v.dimensione;
      elenco.push({ percorso: v.percorso, dimensione: scritti });
      if (avanza) avanza(fatti, totale, v.percorso);
    }
    var we = await (await this.base.getFileHandle(ELENCO, { create: true })).createWritable();
    await we.write(JSON.stringify(elenco)); await we.close();
    this.indice = elenco;
  };
  Opfs.prototype.blob = async function (percorso) {
    var vero = vera(await this.elenco(), percorso);
    if (!vero) return null;
    var dove = await cartellaDi(this.base, vero, false);
    return (await dove.cartella.getFileHandle(dove.nome)).getFile();
  };

  function InMemoria() { this.persistente = false; this.file = {}; this.indice = []; }
  InMemoria.prototype.elenco = async function () { return this.indice; };
  InMemoria.prototype.svuota = async function () { this.file = {}; this.indice = []; };
  InMemoria.prototype.importa = async function (voci, avanza) {
    await this.svuota();
    var totale = voci.reduce(function (s, v) { return s + v.dimensione; }, 0), fatti = 0, elenco = [];
    for (var k = 0; k < voci.length; k++) {
      var v = voci[k], b = v.blob;
      if (!b) {                                  // va letto ora: la sorgente potrebbe non restare
        var pezzi = [];
        for await (var p of v.pezzi()) { pezzi.push(p.slice()); if (avanza) avanza(fatti, totale, v.percorso); }
        b = new Blob(pezzi);
      }
      this.file[v.percorso.toLowerCase()] = b;
      fatti += v.dimensione;
      elenco.push({ percorso: v.percorso, dimensione: b.size });
      if (avanza) avanza(fatti, totale, v.percorso);
    }
    this.indice = elenco;
  };
  InMemoria.prototype.blob = async function (percorso) { return this.file[percorso.toLowerCase()] || null; };

  function vera(elenco, percorso) {
    var n = percorso.toLowerCase();
    for (var k = 0; k < elenco.length; k++) if (elenco[k].percorso.toLowerCase() === n) return elenco[k].percorso;
    return null;
  }

  async function apri(nome) {
    try {
      if (typeof navigator !== 'undefined' && navigator.storage && navigator.storage.getDirectory) {
        var r = await navigator.storage.getDirectory();
        var base = await r.getDirectoryHandle(nome, { create: true });
        // senza createWritable (browser vecchi) non si può scrivere da qui
        var prova = await base.getFileHandle('.prova', { create: true });
        if (prova.createWritable) {
          await base.removeEntry('.prova');
          if (navigator.storage.persist) navigator.storage.persist().catch(function () {});   // chiede di non cancellarli
          return new Opfs(base);
        }
      }
    } catch (e) { /* pagina non sicura, navigazione privata...: si resta in memoria */ }
    return new InMemoria();
  }

  var Deposito = { apri: apri, InMemoria: InMemoria };
  if (typeof module !== 'undefined' && module.exports) module.exports = Deposito; else radice.Deposito = Deposito;
})(typeof self !== 'undefined' ? self : this);
