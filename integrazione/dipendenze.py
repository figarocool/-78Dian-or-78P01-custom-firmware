"""Confronta gli import ELF con gli export dei moduli del firmware stock."""
import json
import subprocess
from pathlib import Path

repo = Path(__file__).resolve().parents[1]
moduli = {}
export = {}
for file in sorted((repo / 'drivers/modules').glob('*.ko')):
    if not file.is_file():
        continue
    righe = subprocess.check_output(['nm', '-P', str(file)], text=True).splitlines()
    importati = []
    for riga in righe:
        nome, tipo, *_ = riga.split()
        if nome.startswith('__ksymtab_'):
            export.setdefault(nome.removeprefix('__ksymtab_'), []).append(file.stem)
        if tipo == 'U':
            importati.append(nome)
    depends = subprocess.check_output(['modinfo', '-F', 'depends', str(file)], text=True).strip()
    moduli[file.stem] = {'dipendenze_dichiarate': depends.split(',') if depends else [],
                        'importati': importati}

for nome, info in moduli.items():
    collegamenti = {}
    esterni = []
    for simbolo in info.pop('importati'):
        fornitori = [m for m in export.get(simbolo, []) if m != nome]
        if not fornitori:
            esterni.append(simbolo)
        for m in fornitori:
            collegamenti.setdefault(m, []).append(simbolo)
    info['simboli_per_modulo_fornitore'] = collegamenti
    info['simboli_esterni_ai_16_moduli'] = esterni
print(json.dumps(moduli, indent=2, sort_keys=True))
