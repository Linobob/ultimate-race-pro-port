#!/usr/bin/env python3
"""La tabella delle costruzioni (nota 81): per ogni variante, l'ultimo pacchetto dato a chi prova,
da quale stato del codice viene e che cosa gli manca rispetto al codice di adesso.

Uso:
  port/stato_costruzioni.py                 riscrive note/costruzioni.md dallo stato salvato
  port/stato_costruzioni.py dato VARIANTE [VARIANTE...]
                                            segna come "dati" i pacchetti appena costruiti di quelle varianti
                                            (linux, windows, web, mister): legge lavoro/costruzioni/VARIANTE/BUILD.txt,
                                            scritto da port/etichetta.sh, e aggiorna note/costruzioni.json

Lo stato sta in note/costruzioni.json (in git). "Che cosa manca" sono i commit che hanno toccato i sorgenti del
programma (SORGENTI) dopo quello del pacchetto; per retro-tools si confrontano solo i commit (serve retro-tools accanto,
o in RETRO_TOOLS). Il PDF si fa a parte, come per le altre note.
"""
import json, os, subprocess, sys, datetime

QUI = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RT = os.environ.get("RETRO_TOOLS") or (os.path.join(QUI, "retro-tools") if os.path.isdir(os.path.join(QUI, "retro-tools"))
                                       else os.path.join(QUI, "..", "retro-tools"))
STATO = os.path.join(QUI, "note", "costruzioni.json")
# ciò che finisce nel programma: script, note e testi dei pacchetti non contano
SORGENTI = [":(glob)port/*.c", ":(glob)port/*.h", "port/ingressi.txt", "port/effetti_x87.txt", "port/web", ":(glob)port/mister/*.c",
            "pubblico/VERSIONE"]
VARIANTI = {"linux": "Linux (AppImage)", "windows": "Windows (zip)", "web": "Browser", "mister": "MiSTer (Pinedra GPU)"}


def git(dove, *argomenti):
    r = subprocess.run(["git", "-C", dove] + list(argomenti), capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


def leggi_build(variante):
    f = os.path.join(QUI, "lavoro", "costruzioni", variante, "BUILD.txt")
    if not os.path.exists(f):
        sys.exit("Manca %s: prima va costruito il pacchetto di %s" % (f, variante))
    v = {}
    for riga in open(f, encoding="utf-8"):
        if ":" in riga and not riga.startswith("Ultim"):
            k, _, x = riga.partition(":")
            v[k.strip()] = x.strip()
    return {"versione": v["version"], "gioco": v["game code"], "retro_tools": v["retro-tools"].split()[0],
            "ramo_retro_tools": v["retro-tools"].split("(")[-1].rstrip(")"), "data": v["built on"]}


def mancanti(dove, commit, percorsi):
    """I commit dopo `commit` (senza il + finale) che toccano i percorsi: None se il commit non si trova."""
    pulito = commit.rstrip("+")
    if git(dove, "cat-file", "-e", pulito + "^{commit}") is None:
        return None
    r = git(dove, "log", "--no-merges", "--format=%s", pulito + "..HEAD", "--", *percorsi)
    return [x for x in (r or "").splitlines() if x]


def scrivi(stato):
    testa = git(QUI, "rev-parse", "--short", "HEAD") or "?"
    ramo = git(QUI, "rev-parse", "--abbrev-ref", "HEAD") or "?"
    r = ["# Costruzioni: che cosa c'è in ogni pacchetto", "",
         "%s. Fatta da `port/stato_costruzioni.py` sul ramo `%s` (codice %s): si rifà a ogni fase." % (
             datetime.date.today().isoformat(), ramo, testa), "",
         "Ogni pacchetto dice da dove viene: prima riga di `registro.txt`, file `BUILD.txt`, voce \"Build\" in Settings, Game.",
         "Un `+` dopo il codice vuol dire che c'erano modifiche non ancora salvate in git.", "",
         "| Versione | Ultimo pacchetto dato | Codice del gioco | retro-tools | Al passo? |", "|---|---|---|---|---|"]
    dettagli = []
    for k, nome in VARIANTI.items():
        s = stato.get(k)
        if not s:
            r.append("| %s | nessuno con l'etichetta | - | - | non si sa |" % nome)
            continue
        m = mancanti(QUI, s["gioco"], SORGENTI)
        mr = mancanti(RT, s["retro_tools"], ["cpu/x86", "sistemi/windows"])
        if m is None:
            passo = "non si sa (codice non trovato)"
        elif not m and not mr and not s["gioco"].endswith("+"):
            passo = "sì"
        else:
            passo = "no: modifiche del gioco dopo: %d" % len(m) + (", di retro-tools: %d" % len(mr) if mr else "")
            if s["gioco"].endswith("+") and not m:
                passo = "quasi: costruito con modifiche non salvate"
        r.append("| %s | %s, %s | `%s` | `%s` (%s) | %s |" % (nome, s["data"], s["versione"], s["gioco"], s["retro_tools"],
                                                          s.get("ramo_retro_tools", "?"), passo))
        if m or mr:
            dettagli += ["", "### %s: che cosa manca" % nome, ""] + ["- " + x for x in (m or [])[:25]]
            if mr:
                dettagli += ["- (retro-tools) " + x for x in mr[:15]]
    r += ["", "## Che cosa cambia fra le versioni", "",
          "Il sorgente è uno solo (`port/`); ogni versione ha il suo script e qualche parametro.", "",
          "| Versione | Si costruisce con | Che cosa ha di suo | Dove sta nel codice |", "|---|---|---|---|",
          "| Linux | `port/appimage.sh` | niente: è la versione di riferimento | - |",
          "| Windows | `port/windows.sh` | memoria del gioco spostabile, errori in una finestra | retro-tools (`--windows`) |",
          "| Browser | `port/web.sh` | pagina che importa i dati, tasti sullo schermo, menu in HTML, niente volante | `port/web/`, `#ifdef __EMSCRIPTEN__` |",
          "| MiSTer | `port/mister/costruisci.sh --pinedra`, `pacchetto-pinedra.sh` | grafica senza shader, predefiniti del 1998, voce Resolution, voci di avvio (240p, 1 GHz) | `#ifdef URP_MISTER` in `port/gioco.c`, `port/mister/` |",
          ""] + dettagli
    open(os.path.join(QUI, "note", "costruzioni.md"), "w", encoding="utf-8").write("\n".join(r) + "\n")
    print("Scritto note/costruzioni.md")


def main():
    stato = json.load(open(STATO, encoding="utf-8")) if os.path.exists(STATO) else {}
    a = sys.argv[1:]
    if a and a[0] in ("-h", "--help"):
        print(__doc__); return
    if a and a[0] == "dato":
        for k in a[1:]:
            if k not in VARIANTI:
                sys.exit("Variante sconosciuta: %s (valgono: %s)" % (k, ", ".join(VARIANTI)))
            stato[k] = leggi_build(k)
        json.dump(stato, open(STATO, "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    elif a:
        sys.exit("Non capisco %r: vedi --help" % a[0])
    scrivi(stato)


if __name__ == "__main__":
    main()
