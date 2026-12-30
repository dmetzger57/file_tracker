#!/bin/bash
# Rebuilds "file_tracker - User Guide.pdf" from the Markdown guide and docs/screenshots.
# Needs python3, Google Chrome and an internet connection (it installs python-markdown in a temporary folder).
#
# Copyright (c) 2026 Dennis Metzger
# SPDX-License-Identifier: MIT
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
python3 -m venv "$WORK/venv"
"$WORK/venv/bin/pip" -q install markdown
"$WORK/venv/bin/python" "$HERE/build_pdf.py" "$WORK"
