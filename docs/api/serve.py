#!/usr/bin/env python3
"""Show this directory's API reference in a web browser, from this machine only.

Run `python3 docs/api/serve.py`, then open the address it prints. It needs
Python 3.9 or later and nothing else. Generated beside the pages; do not edit.
"""

import argparse
import html
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import re
from urllib.parse import unquote, urlsplit

PAGES = Path(__file__).resolve().parent
# An escaped character, a code span, a link, or bold text.
INLINE = re.compile(r"\\(.)|`([^`]*)`|\[((?:\\.|[^\]\\])*)\]\(([\w.-]+)\)|\*\*(.+?)\*\*")
STYLE = """body{max-width:60rem;margin:2rem auto;padding:0 1rem;font:16px/1.5 system-ui,sans-serif}
pre{background:#8881;padding:.75rem;overflow-x:auto}code{font-family:ui-monospace,monospace}
h3{margin-top:2rem;border-top:1px solid #8884;padding-top:1rem}:root{color-scheme:light dark}"""


def inline(text):
    """One line of the generated Markdown as HTML."""
    parts, end = [], 0

    for match in INLINE.finditer(text):
        escaped, code, label, target, bold = match.groups()
        parts.append(html.escape(text[end:match.start()]))
        end = match.end()

        if escaped is not None:
            parts.append(html.escape(escaped))
        elif code is not None:
            parts.append(f"<code>{html.escape(code)}</code>")
        elif target is not None:
            parts.append(f'<a href="{target}">{inline(label)}</a>')
        else:
            parts.append(f"<strong>{inline(bold)}</strong>")

    parts.append(html.escape(text[end:]))
    return "".join(parts)


def render(markdown):
    """The subset of Markdown the generator writes: headings, fences, lists and paragraphs."""
    output, block, kind, fence = [], [], None, None

    def close():
        if kind == "p":
            output.append(f"<p>{inline(' '.join(block))}</p>")
        elif kind == "ul":
            output.append("<ul>" + "".join(f"<li>{inline(item)}</li>" for item in block) + "</ul>")

        block.clear()

    for line in markdown.split("\n"):
        if fence is not None:
            if line == fence:
                output.append("<pre><code>" + html.escape("\n".join(block)) + "</code></pre>")
                block.clear()
                fence = None
            else:
                block.append(line)

            continue

        heading = re.match(r"(#{1,4}) (.*)", line)

        if line.startswith("```"):
            close()
            kind, fence = None, re.match(r"`+", line)[0]
        elif heading:
            close()
            kind = None
            level = len(heading[1])
            output.append(f"<h{level}>{inline(heading[2])}</h{level}>")
        elif line.startswith("- "):
            if kind != "ul":
                close()
                kind = "ul"

            block.append(line[2:])
        elif not line.strip():
            close()
            kind = None
        elif kind == "ul" and line.startswith("  "):
            block[-1] += " " + line.strip()
        else:
            if kind != "p":
                close()
                kind = "p"

            block.append(line.strip())

    close()
    return "\n".join(output)


class Handler(BaseHTTPRequestHandler):
    timeout = 30

    def do_GET(self):
        name = unquote(urlsplit(self.path).path).removeprefix("/") or "README.md"
        # Only a page listed in this directory is served, so no path reaches outside it.
        pages = {path.name: path for path in PAGES.glob("*.md") if path.is_file() and not path.is_symlink()}

        if name not in pages:
            self.send_error(404)
            return

        body = (f'<!doctype html><meta charset="utf-8"><title>{html.escape(name)}</title><style>{STYLE}</style>\n'
                f'<p><a href="README.md">Index</a></p>\n{render(pages[name].read_text(encoding="utf-8"))}\n').encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()

        if self.command != "HEAD":
            self.wfile.write(body)

    do_HEAD = do_GET

    def log_message(self, *arguments):
        pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=0, help="loopback port (default: any free one)")
    server = ThreadingHTTPServer(("127.0.0.1", parser.parse_args().port), Handler)
    print(f"API reference at http://127.0.0.1:{server.server_port}/", flush=True)

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
