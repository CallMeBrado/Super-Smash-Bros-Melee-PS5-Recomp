"""Embed the shared browser setup UI as portable UTF-8 C strings."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Reject stale generated content")
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[1] / "src/setup/page.html"
    html = source.read_text(encoding="utf-8")
    if html.count("@MODE@") != 1 or html.count("@DISC@") != 1 or html.count("@GAME@") != 2:
        raise SystemExit("Missing or duplicate setup page fields")
    body = "".join(json.dumps(line, ensure_ascii=False) + "\n"
                   for line in html.splitlines(keepends=True))
    header = ('/* Generated from page.html by tools/embed_setup.py. */\n'
              '#pragma once\nstatic const char setup_page[] =\n' + body + ';\n')
    output = source.with_suffix(".h")
    if not output.exists() or output.read_text(encoding="utf-8") != header:
        if args.check:
            raise SystemExit("Run python -B tools/embed_setup.py to refresh src/setup/page.h")
        output.write_text(header, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
