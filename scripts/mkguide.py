#!/usr/bin/env python3
# Copyright (c) 2026 ProtMonster (Bertold Mayer). Licence: MIT (see LICENSE).
# Builds usb-rndis.guide / usb-rndis.hu.guide from readme.md / readme.hu.md
# (one AmigaGuide node per "## " section). Run after editing the readmes.
# Usage, from anywhere:  python3 scripts/mkguide.py
import re, sys, unicodedata

def inline(t):
    t = t.replace('\\', '\\\\').replace('@', '\\@')
    t = t.replace('→', '>')
    t = re.sub(r'\*\*`([^`]+)`\*\*', r'@{b}\1@{ub}', t)
    t = re.sub(r'\*\*([^*]+)\*\*', r'@{b}\1@{ub}', t)
    t = re.sub(r'(?<![\w*])\*([^*\n]+)\*(?![\w*])', r'@{i}\1@{ui}', t)
    # usbrndis.device always bold, other code spans plain
    t = re.sub(r'`(usbrndis\.device(?::0)?)`', r'@{b}\1@{ub}', t)
    t = re.sub(r'`([^`]+)`', r'\1', t)
    return t

def nodename(title):
    title = unicodedata.normalize('NFKD', title).encode('ascii', 'ignore').decode()
    return re.sub(r'[^a-z0-9]+', '_', title.lower()).strip('_')

def build(src, dst, enc, guidename, maintitle, contents_label):
    text = open(src, encoding='utf-8').read()
    parts = text.split('\n## ')
    intro = parts[0].split('\n', 1)[1].strip('\n')
    secs = []
    for p in parts[1:]:
        title, body = p.split('\n', 1)
        secs.append((title.strip(), body.strip('\n')))
    out = []
    out.append('@database %s' % guidename)
    out.append('@$VER: %s 1.1 (15.12.2026)' % guidename)
    out.append('@wordwrap')
    out.append('@node main "%s"' % maintitle)
    out.append('@{b}%s@{ub}' % maintitle)
    out.append('')
    # one line per paragraph: @wordwrap wraps each line by itself
    for para in intro.split('\n\n'):
        out.append(inline(' '.join(x.strip() for x in para.split('\n'))))
        out.append('')
    out.append('@{b}%s@{ub}' % contents_label)
    out.append('')
    for title, _ in secs:
        out.append('  @{" %s " link %s}' % (title, nodename(title)))
    out.append('@endnode')
    for title, body in secs:
        out.append('')
        out.append('@node %s "%s"' % (nodename(title), title))
        out.append('@{b}%s@{ub}' % title)
        out.append('')
        lines = []   # (text, kind): kind 'h' heading, 'c' code, 't' text
        tablehead = [True]   # the first row of a table is its header
        for l in body.split('\n'):
            if not l.startswith('|'):
                tablehead[0] = True
            if l.startswith('### '):
                lines.append(('@{b}%s@{ub}' % inline(l[4:]), 'h'))
            elif l.startswith('|'):             # Markdown table row -> list item
                cells = [c.strip() for c in l.strip('|').split('|')]
                if set(''.join(cells)) <= set('-: ') or tablehead[0]:
                    tablehead[0] = False         # skip the header and |---| rows
                    if set(''.join(cells)) <= set('-: '):
                        continue
                    continue
                lines.append(('* ' + inline(cells[0]) + ': ' + inline(' '.join(cells[1:])), 't'))
            elif l.startswith('    '):          # code block: keep as is
                lines.append((l.replace('\\', '\\\\').replace('@', '\\@'), 'c'))
            else:
                lines.append((inline(l), 't'))
        # join wrapped paragraph lines (@wordwrap does the layout), keep lists
        joined = []
        prevkind = None
        for l, kind in lines:
            if (kind == 't' and prevkind == 't' and l and joined and joined[-1]
                    and not re.match(r'^(\* |\d+\. )', l)):
                joined[-1] += ' ' + l.strip()
            else:
                joined.append(l)
            prevkind = kind if l else None
        out.extend(joined)
        out.append('@endnode')
    data = '\n'.join(out) + '\n'
    open(dst, 'wb').write(data.encode(enc))

import os
base = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
build(base + '/readme.md', base + '/usb-rndis.guide', 'latin-1', 'usb-rndis.guide', 'rndis.class for MorphOS', 'Contents')
build(base + '/readme.hu.md', base + '/usb-rndis.hu.guide', 'iso-8859-2', 'usb-rndis.hu.guide', 'rndis.class MorphOS-hez', 'Tartalom')
print('ok')
