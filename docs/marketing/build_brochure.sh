#!/bin/bash
# Rebuilds file_tracker-brochure.pdf (two Letter pages) from file_tracker-brochure.md, docs/screenshots and the app icon.
# Needs python3, Google Chrome and an internet connection (it installs python-markdown in a temporary folder).
# The layout expects the Markdown's sections (## headings) in their current order; edit their text freely.
#
# Copyright (c) 2026 Dennis Metzger
# SPDX-License-Identifier: MIT
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
python3 -m venv "$WORK/venv"
"$WORK/venv/bin/pip" -q install markdown pypdf
"$WORK/venv/bin/python" - "$HERE" "$WORK" <<'PY'
import pathlib, re, subprocess, sys
import markdown, pypdf
here, work = map(pathlib.Path, sys.argv[1:])
repo = here.parent.parent
html = markdown.markdown((here / 'file_tracker-brochure.md').read_text(), extensions=['smarty'])
html = html.replace('SHA-256', 'SHA\u2011256')  # keep it on one line
html = html.replace('src="../screenshots/', f'src="{(repo / "docs/screenshots").as_uri()}/')
html = re.sub(r'<p>(<img [^>]*alt="([^"]*)"[^>]*>)</p>', r'<figure><div>\1</div><figcaption>\2</figcaption></figure>', html)
parts = re.split(r'(?=<h2>)', html)
if len(parts) != 6:
    sys.exit(f'Expected 5 "## " sections in the Markdown, found {len(parts) - 1}')
hero, how, damage, features, people, get = parts
head, *cards = re.split(r'(?=<h3>)', features)
features = head + '<div class="grid">' + ''.join(f'<div>{c}</div>' for c in cards) + '</div>'
css = """
@page{size:Letter;margin:0}*{box-sizing:border-box}
body{margin:0;font:10.5pt/1.45 "Helvetica Neue",Helvetica,sans-serif;color:#1c2536;-webkit-print-color-adjust:exact}
.page{width:8.5in;height:11in;padding:.6in .7in;overflow:hidden;position:relative}
.one{background:linear-gradient(135deg,#1c2b4a,#0a0f1c);color:#fff;break-after:page}
.brand{display:flex;align-items:center;gap:10pt;font-size:15pt;font-weight:600}.brand img{width:40pt}
h1{font-size:33pt;line-height:1.12;margin:.32in 0 .16in;letter-spacing:-.4pt;text-wrap:balance}
h2{font-size:17pt;line-height:1.2;margin:0 0 8pt}h3{font-size:11.5pt;margin:0 0 2pt}p{margin:0 0 7pt}
.hero>p{font-size:14pt;line-height:1.4;color:#c9d5ea;max-width:6.4in}
figure{margin:0}figure img{display:block;width:100%}figcaption{font-size:9pt}
.one figure{margin:.12in -.18in 0}.one figcaption{color:#b9c7e0;text-align:center}
.how{margin-top:.3in}.how ol{list-style:none;counter-reset:n;margin:0;padding:0;display:grid;grid-template-columns:repeat(3,1fr);gap:.3in}
.how li{counter-increment:n;color:#c9d5ea}.how li strong{display:block;color:#fff;font-size:13pt;margin-bottom:2pt}.how li strong::before{content:counter(n) "  ";color:#5aa9ff}
.damage{display:grid;grid-template-columns:1fr 3.7in;column-gap:.3in;align-items:start}.damage h2{grid-column:1/-1}
.damage p{grid-column:1}.damage figure{grid-column:2;grid-row:2/4}.damage figcaption{color:#56617a;text-align:center}
/* summary.png, cropped to Run Details */
.damage figure div{height:1.42in;overflow:hidden;position:relative;border-radius:5pt;margin-bottom:5pt}.damage figure img{position:absolute;width:10.3in;left:-6.34in;top:-.56in}
.features{margin-top:.3in}.grid{display:grid;grid-template-columns:repeat(3,1fr);gap:.2in .3in}.grid p{margin:0}.grid h3{color:#0a5fc4}
.people{margin-top:.34in}.people ul{margin:0 0 8pt;padding-left:14pt}.people li{margin:3pt 0}
.get{position:absolute;left:0;right:0;bottom:0;padding:.32in .7in .4in;background:linear-gradient(135deg,#1c2b4a,#0a0f1c);color:#fff}
.get p{font-size:9.5pt;color:#c9d5ea;margin:0}.get h2{margin-bottom:4pt}.get h2+p{font-size:13pt;color:#fff;margin-bottom:6pt}.get a{color:#7dbbff;text-decoration:none}
"""
icon = (repo / 'icon/AppIcon.png').as_uri()
page = work / 'brochure.html'
page.write_text(f"""<!doctype html><html lang="en"><meta charset="utf-8"><title>File Tracker</title><style>{css}</style>
<div class="page one"><div class="brand"><img src="{icon}" alt="">File Tracker</div><section class="hero">{hero}</section><section class="how">{how}</section></div>
<div class="page"><section class="damage">{damage}</section><section class="features">{features}</section><section class="people">{people}</section><section class="get">{get}</section></div></html>""")
out = work / 'brochure.pdf'
subprocess.run(['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '--headless=new', '--disable-gpu',
                f'--user-data-dir={work}/chrome', '--no-pdf-header-footer', f'--print-to-pdf={out}', page.as_uri()],
               check=True, capture_output=True)
pages = len(pypdf.PdfReader(out).pages)
if pages != 2:
    sys.exit(f'The brochure came out at {pages} pages instead of 2')
target = here / 'file_tracker-brochure.pdf'
target.write_bytes(out.read_bytes())
print(f'Saved {target}')
PY
