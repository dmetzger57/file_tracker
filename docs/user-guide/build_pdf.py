#!/usr/bin/env python3
# Builds "file_tracker - User Guide.pdf" from the Markdown guide. Run it through build_pdf.sh.
#
# Copyright (c) 2026 Dennis Metzger
# SPDX-License-Identifier: MIT
import datetime, pathlib, re, subprocess, sys
import markdown

GUIDE = pathlib.Path(__file__).resolve().parent
REPO = GUIDE.parent.parent
CHROME = '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'
work = pathlib.Path(sys.argv[1])
version = re.search(r'^VERSION = (.+)$', (REPO / 'Makefile').read_text(), re.M).group(1)

text = (GUIDE / 'file_tracker - User Guide.md').read_text()
if f'version {version}.' not in text:
    sys.exit(f'The guide does not say "version {version}", the version in the Makefile. Update it first.')

# python-markdown needs a blank line between a paragraph and a list
lines, code = [], False
for line in text.split('\n'):
    if line.startswith('```'):
        code = not code
    item = r'(- |\d+\. )'
    if not code and re.match(item, line) and lines and lines[-1].strip() and not re.match(item + r'|\s', lines[-1]):
        lines.append('')
    lines.append(line)
text = '\n'.join(lines).replace('](../../README.md', '](https://github.com/dmetzger57/file_tracker/blob/main/README.md')

slug = lambda heading, sep: re.sub(r'[^\w\- ]', '', heading.lower()).replace(' ', '-')
html = markdown.markdown(text, extensions=['tables', 'fenced_code', 'toc', 'sane_lists'], extension_configs={'toc': {'slugify': slug}})
html = html.replace('src="../screenshots/', f'src="{(REPO / "docs/screenshots").as_uri()}/')
html = re.sub(r'<p>(<img [^>]*alt="([^"]*)"[^>]*>)</p>', r'<figure>\1<figcaption>\2</figcaption></figure>', html)
html = re.sub(r'<h1[^>]*>.*?</h1>', '', html, count=1).replace('<hr />', '')
before, trouble = html.split('<h2 id="8-', 1)  # troubleshooting: each answer on its own line
html = before + '<h2 id="8-' + re.sub(r'<p>(<strong>.*?</strong>)\n', r'<p>\1<br>', trouble)
intro, rest = html.split('<h2 id="contents">', 1)

CSS = """
@page{size:Letter;margin:20mm 19mm 20mm;@bottom-left{content:"File Tracker User Guide";font:8.5pt -apple-system,Helvetica;color:#666}@bottom-right{content:counter(page);font:8.5pt -apple-system,Helvetica;color:#666}}
@page:first{@bottom-left{content:""}@bottom-right{content:""}}
*{box-sizing:border-box}body{font:10.5pt/1.5 -apple-system,"Helvetica Neue",Helvetica,sans-serif;color:#1d1d1f;margin:0;-webkit-print-color-adjust:exact}
.cover{height:225mm;padding-top:62mm;break-after:page}.cover h1{font-size:36pt;line-height:1.1;margin:0 0 8mm;font-weight:700}.cover p{font-size:12pt;max-width:135mm;color:#333}.cover .v{margin-top:14mm;font-size:10.5pt;color:#666}
h2{font-size:20pt;line-height:1.2;margin:0 0 5mm;break-before:page}h2#contents{break-before:auto}h3{font-size:14pt;margin:8mm 0 2.5mm}h4{font-size:11.5pt;margin:6mm 0 2mm}h2,h3,h4{break-after:avoid}h2+h3{margin-top:0}
p{margin:0 0 3mm;orphans:3;widows:3}ul,ol{margin:0 0 3.5mm;padding-left:6mm}li{margin:.8mm 0}a{color:#0058b0;text-decoration:none}
h2#contents+ol{font-size:12pt;line-height:2}
table{border-collapse:collapse;width:100%;margin:2mm 0 5mm;font-size:9.5pt;line-height:1.4}th{text-align:left;border-bottom:1.2pt solid #888}td{border-bottom:.5pt solid #d5d5d9}th,td{padding:1.6mm 2.5mm 1.6mm 0;vertical-align:top}tr{break-inside:avoid}thead{display:table-header-group}
td:first-child{min-width:33mm}
code{font:.88em Menlo,monospace;background:#f1f1f4;padding:.2mm 1mm;border-radius:1mm;overflow-wrap:anywhere}pre{background:#f1f1f4;padding:3mm 4mm;border-radius:1.5mm;font-size:8.8pt;line-height:1.45;white-space:pre-wrap;break-inside:avoid;margin:2mm 0 4mm}pre code{background:none;padding:0;font-size:1em}
blockquote{margin:3mm 0 4mm;padding:3mm 4mm;background:#fff6dd;border-radius:1.5mm;break-inside:avoid}blockquote p{margin:0}
ol,table{break-inside:avoid}p:has(+ol),p:has(+ul),p:has(+table),p:has(+pre),p:has(+figure){break-after:avoid}h2[id^="7-"]{break-before:auto;margin-top:14mm}
figure{margin:3mm 0 5mm;break-inside:avoid;text-align:center}img{width:100%;max-width:160mm}figcaption{font-size:8.5pt;color:#666;margin-top:-2mm}
"""
page = work / 'guide.html'
page.write_text(f"""<!doctype html><html lang="en"><meta charset="utf-8"><title>File Tracker User Guide</title><style>{CSS}</style>
<section class="cover"><h1>File Tracker<br>User Guide</h1>{intro}<p class="v">Version {version} · {datetime.date.today():%B %Y}<br>
Copyright © 2026 Dennis Metzger. File Tracker is released under the MIT License.</p></section><h2 id="contents">{rest}</html>""")
out = work / 'guide.pdf'
subprocess.run([CHROME, '--headless=new', '--disable-gpu', f'--user-data-dir={work}/chrome', '--no-pdf-header-footer',
                '--generate-pdf-document-outline', f'--print-to-pdf={out}', page.as_uri()], check=True, capture_output=True)
target = GUIDE / 'file_tracker - User Guide.pdf'
target.write_bytes(out.read_bytes())
print(f'Saved {target}')
