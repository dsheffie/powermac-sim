#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Copyright (c) 2026 David Sheffield
"""summarize explore's findings: group by the kind of disagreement (which
fields differ, with addresses and values blanked) and by the last event, and
show the shortest sequence for each group.

usage: summarize.py FINDINGS [--top N]"""
import re
import sys
from collections import defaultdict


def kind(diff):
    parts = []
    for p in diff.split(';'):
        p = p.strip()
        if not p:
            continue
        if p.startswith('mem '):
            m = re.match(r'mem \S+((?: cmd/arg| resCount| xferStatus\.BT| xferStatus)*)', p)
            parts.append('mem' + (m.group(1) if m else ''))
        else:
            parts.append(p.split(' ')[0])
    return ' + '.join(sorted(set(parts)))


def per_model(diff):
    """'qemu: a; b; rtl: c; ' -> {'qemu': 'a; b; ', 'rtl': 'c; '}"""
    out = {}
    cur = None
    for tok in re.split(r'((?:^|(?<=; ))(?:qemu|rtl|mame): )', diff):
        if not tok:
            continue
        m = re.match(r'(qemu|rtl|mame): $', tok)
        if m:
            cur = m.group(1)
            out[cur] = ''
        elif cur:
            out[cur] += tok
    return out or {'?': diff}


def main():
    path = sys.argv[1]
    top = int(sys.argv[sys.argv.index('--top') + 1]) if '--top' in sys.argv else 40
    groups = defaultdict(list)
    for line in open(path):
        f = line.rstrip('\n').split(' | ')
        if len(f) != 3:
            continue
        seq = f[1].split()
        for model, d in per_model(f[2]).items():
            k = (model, kind(d), seq[-1] if seq else '')
            groups[k].append((len(seq), f[0], f[1], d))
    print('%d model findings, %d groups (model, difference, last event)' % (sum(len(g) for g in groups.values()), len(groups)))
    for (model, k, last), g in sorted(groups.items(), key=lambda x: (x[0][0], -len(x[1])))[:top]:
        g.sort()
        n, seed, seq, diff = g[0]
        print('\n%-5s %5d  %-40s last %-10s' % (model, len(g), k, last))
        print('       shortest: %s | %s' % (seed, seq))
        print('       %s' % diff[:300])


if __name__ == '__main__':
    main()
