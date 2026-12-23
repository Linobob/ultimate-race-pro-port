#!/usr/bin/env python3
"""Scrive il recomplauncher.json da mettere in un pacchetto, da pubblico/recomplauncher.json.

Quello di pubblico/ è per i pacchetti che compilano il codice del gioco sul PC di chi gioca
(--codice-separato, nota 68): fra i file "done" c'è DATI/codice/impronta.txt. Per i pacchetti con il
codice già dentro quella riga va tolta, se no il launcher crederebbe la preparazione mai finita.
Uso: port/json_launcher.py pubblico/recomplauncher.json USCITA [--codice-separato]
"""
import json
import sys

ingresso, uscita = sys.argv[1], sys.argv[2]
separato = '--codice-separato' in sys.argv[3:]
with open(ingresso) as f:
    d = json.load(f)
if not separato:
    d['prepare']['done'] = [p for p in d['prepare']['done'] if '/codice/' not in p]
    d['prepare']['label'] = 'Game files and music from your CD'
with open(uscita, 'w') as f:
    json.dump(d, f, indent=2, ensure_ascii=False)
    f.write('\n')
