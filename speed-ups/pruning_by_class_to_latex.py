#!/usr/bin/env python3
"""Gera a tabela LaTeX de trabalho poupado por classe (n x m), no formato de
table_example.txt: máquinas podadas (NEH-Taillard-Cutoff, RLS-Taillard-Cutoff,
RLS-Grabowski, RLS-Taillard-Grabowski) e posições descartadas
(RLS-Grabowski / RLS-Taillard-Grabowski).
Cada célula é a média das instâncias da classe em results/*.csv; as classes em
EXCLUDED são ignoradas.

Uso: python3 pruning_by_class_to_latex.py [--results-dir results] [-o tabela.tex]
"""
import argparse
import csv
import os
import re
import sys
from collections import defaultdict
from itertools import groupby

# (arquivo em results/, coluna do CSV, rótulo) na ordem das colunas da tabela;
# as colunas de uma mesma métrica devem ficar contíguas.
COLUMNS = [
    ("taillard-insertion", "pruned_machines_pct", "NEH-Taillard-Cutoff"),
    ("rls-taillard-cutoff", "pruned_machines_pct", "RLS-Taillard-Cutoff"),
    ("rls-grabowski-blocks", "pruned_machines_pct", "RLS-Grabowski"),
    ("rls-grabowski", "pruned_machines_pct", "RLS-Taillard-Grabowski"),
    ("rls-grabowski", "discarded_positions_pct", r"RLS-Grabowski} / \texttt{RLS-Taillard-Grabowski"),
    # Ding ignorado por enquanto; descomente para voltar a incluí-lo.
    # ("hyprr-insertion-ding", "discarded_positions_pct", "Insertion-Ding"),
    # ("hyprr-insertion-ding-plus", "discarded_positions_pct", "Insertion-Taillard-Grabowski-Ding"),
]
METRIC_TITLES = {
    "pruned_machines_pct": r"Máquinas Podadas (\%)",
    "discarded_positions_pct": r"Posições Descartadas (\%)",
}
EXCLUDED = {(200, 5), (500, 5), (500, 10)}  # classes (n, m) ignoradas
INSTANCE_RE = re.compile(r"^J(\d+)M(\d+)N\d+$")


def load(path, column):
    """{(n, m): [valores]}"""
    groups = defaultdict(list)
    if not os.path.exists(path):
        sys.exit(f"sem resultados em {path}")
    with open(path, newline="") as f:
        for rec in csv.DictReader(f):
            mt = INSTANCE_RE.match(rec["instance"])
            if mt and rec[column] not in ("", None):
                groups[(int(mt[1]), int(mt[2]))].append(float(rec[column]))
    return groups


def fmt(x):
    return "--" if x is None else (f"{x:.2f}".replace(".", ",") + r"\%")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--results-dir", default="results")
    ap.add_argument("-o", "--output", help="arquivo de saída (padrão: stdout)")
    args = ap.parse_args()

    data = [load(os.path.join(args.results_dir, f + ".csv"), col) for f, col, _ in COLUMNS]
    classes = sorted({k for g in data for k in g} - EXCLUDED)
    if not classes:
        sys.exit("nenhum resultado encontrado")

    lines = [
        r"\begin{table}[htbp]",
        r"\centering",
        r"\caption{Percentual médio de trabalho poupado por classe de dimensão ($n \times m$).}",
        r"\label{tab:escalabilidade_podas}",
        r"\resizebox{\textwidth}{!}{",
        r"\begin{tabular}{l" + "c" * len(COLUMNS) + "}",
        r"\hline",
        r"\textbf{Classe ($n \times m$)} & "
        + " & ".join(rf"\multicolumn{{{len(list(g))}}}{{c}}{{\textbf{{{METRIC_TITLES[col]}}}}}"
                     for col, g in groupby(c for _, c, _ in COLUMNS))
        + rf" \\ \cline{{2-{len(COLUMNS) + 1}}}",
        " & " + " & ".join(rf"\texttt{{{label}}}" for _, _, label in COLUMNS) + r" \\ \hline",
    ]
    for n, m in classes:
        cells = []
        for g in data:
            v = g.get((n, m))
            cells.append(fmt(sum(v) / len(v)) if v else "--")
        lines.append(rf"${n} \times {m}$ & " + " & ".join(cells) + r" \\")
    lines[-1] += r" \hline"
    lines += [r"\end{tabular}", "}", r"\end{table}"]

    out = "\n".join(lines) + "\n"
    if args.output:
        with open(args.output, "w") as f:
            f.write(out)
    else:
        print(out, end="")


if __name__ == "__main__":
    main()
