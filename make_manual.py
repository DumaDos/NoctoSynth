"""make_manual.py - make NoctoSynth-Manual.pdf from README.md.

The README is the one source of the manual. This script turns its Markdown (the small subset the README
uses: headings, paragraphs, lists, tables, pictures, one code block) into HTML and lays it out as an A4
PDF with PyMuPDF, with a cover, the page pictures, bookmarks and page numbers.

Needs:  pip install pymupdf pillow
Usage, from the SDK folder:  python plugins/NoctoSynth/make_manual.py
SPDX-License-Identifier: MIT
"""
import html
import io
import json
import os
import re
import sys

import pymupdf
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "NoctoSynth-Manual.pdf")
PAGE = pymupdf.paper_rect("a4")
MARGIN = 46
PICTURE_WIDTH = int((PAGE.width - 2 * MARGIN) * 0.72)   # so that two pages of the synth fit on one sheet
SKIP_SECTIONS = {"Contents"}          # the PDF has its own contents page and bookmarks

CSS = """
body { margin: 0; font-family: sans-serif; font-size: 9.6pt; line-height: 1.36; color: #1c2022; }
h1 { font-size: 21pt; margin: 0 0 6pt 0; color: #10181a; }
h2 { font-size: 15pt; margin: 0 0 5pt 0; color: #0f4d57; }
h3 { font-size: 11.5pt; margin: 0 0 4pt 0; color: #10181a; }
p { margin: 0 0 6pt 0; }
ul, ol { margin: 0 0 6pt 0; padding-left: 16pt; }
li { margin: 0 0 2.5pt 0; }
code { font-family: monospace; font-size: 8.8pt; color: #5a2a0c; }
pre { font-family: monospace; font-size: 8.6pt; line-height: 1.3; margin: 2pt 0 8pt 0; color: #1c2022; }
table { margin: 2pt 0 8pt 0; }
th { font-weight: bold; text-align: left; padding: 3pt 5pt; color: #0f4d57; font-size: 9pt; }
td { padding: 3pt 5pt; font-size: 9pt; }
img { margin: 0; }
.cover-title { font-size: 44pt; text-align: center; margin: 70pt 0 4pt 0; color: #10181a; }
.cover-sub { font-size: 14pt; text-align: center; color: #0f4d57; margin: 0 0 4pt 0; }
.cover-by { font-size: 11pt; text-align: center; color: #50585a; margin: 0 0 26pt 0; }
.cover-note { font-size: 10pt; text-align: center; color: #50585a; margin: 22pt 0 0 0; }
.lead { font-size: 10.6pt; }
"""


def inline(text):
    """Bold, code spans and links of one piece of Markdown text, as HTML."""
    out = []
    for i, part in enumerate(text.split("`")):
        if i % 2:                                  # inside a code span
            out.append("<code>%s</code>" % html.escape(part, quote=False))
            continue
        part = html.escape(part, quote=False)
        part = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", part)
        part = re.sub(r"(?<![\w*])\*([^*\s][^*]*?)\*(?![\w*])", r"<i>\1</i>", part)

        def link(m):
            label, url = m.group(1), m.group(2)
            if url.startswith("http"):
                return '<a href="%s">%s</a>' % (url, label)
            return label                           # links inside the repository mean nothing in a PDF
        part = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", link, part)
        out.append(part)
    return "".join(out)


def table_html(rows):
    cells = [[c.strip() for c in r.strip().strip("|").split("|")] for r in rows]
    head, body = cells[0], cells[2:]
    n = len(head)
    first = max(len(r[0]) for r in cells if r)
    w0 = 9 if first <= 8 else (22 if first <= 26 else 34)          # width of the first column, %
    rest = (100 - w0) / max(1, n - 1)
    widths = [w0] + [rest] * (n - 1)
    h = ['<table width="100%">', "<tr>"]
    for c, w in zip(head, widths):
        h.append('<th width="%d%%" style="border-bottom: 1pt solid #0f4d57;">%s</th>' % (w, inline(c)))
    h.append("</tr>")
    for r in body:
        h.append("<tr>")
        for c in r:
            h.append('<td style="border-bottom: 0.5pt solid #c9cfd0;">%s</td>' % inline(c))
        h.append("</tr>")
    h.append("</table>")
    return "".join(h)


def to_html(md, pictures):
    """The README's Markdown as a list of blocks: (kind, html, heading or None). kind is 'h2', 'h3' or 'x'."""
    md = re.sub(r"<!-- web-only -->.*?<!-- /web-only -->", "", md, flags=re.S)   # lines for the web page only
    md = re.sub(r"<!--.*?-->", "", md, flags=re.S)
    lines = md.split("\n")
    out, toc, i, skipping = [], [], 0, False
    while i < len(lines):
        ln = lines[i]
        if not ln.strip():
            i += 1
            continue
        m = re.match(r"(#{1,3}) (.+)", ln)
        if m:
            level, title = len(m.group(1)), m.group(2).strip()
            skipping = title in SKIP_SECTIONS
            i += 1
            if skipping or level == 1:             # the cover carries the title
                continue
            toc.append((level - 1, title))
            out.append(("h%d" % level, "<h%d>%s</h%d>" % (level, inline(title), level), (level - 1, title)))
            continue
        if skipping:
            i += 1
            continue
        if ln.startswith("```"):
            j = i + 1
            while not lines[j].startswith("```"):
                j += 1
            out.append(("x", "<pre>%s</pre>" % html.escape("\n".join(lines[i + 1:j]), quote=False), None))
            i = j + 1
            continue
        m = re.match(r"!\[([^\]]*)\]\(([^)]+)\)\s*$", ln)
        if m:
            name = pictures(m.group(2))
            if name:
                out.append(("x", '<p><img src="%s" width="%d"/></p>' % (name, PICTURE_WIDTH), None))
            i += 1
            continue
        if ln.startswith("|"):
            j = i
            while j < len(lines) and lines[j].startswith("|"):
                j += 1
            out.append(("x", table_html(lines[i:j]), None))
            i = j
            continue
        m = re.match(r"(\s*)([-*]|\d+\.) ", ln)
        if m:                                      # a list; nested lists by indentation
            stack, buf = [], []                    # (indent, tag)
            while i < len(lines):
                m = re.match(r"(\s*)([-*]|\d+\.) (.*)", lines[i])
                if not m:
                    break
                indent, tag, text = len(m.group(1)), ("ul" if m.group(2) in "-*" else "ol"), m.group(3)
                i += 1
                while i < len(lines) and lines[i].strip() and not re.match(r"\s*([-*]|\d+\.) ", lines[i]) \
                        and lines[i].startswith(" "):
                    text += " " + lines[i].strip()
                    i += 1
                while stack and indent < stack[-1][0]:
                    buf.append("</li></%s>" % stack.pop()[1])
                if not stack or indent > stack[-1][0]:
                    stack.append((indent, tag))
                    buf.append("<%s>" % tag)
                else:
                    buf.append("</li>")
                buf.append("<li>%s" % inline(text))
            while stack:
                buf.append("</li></%s>" % stack.pop()[1])
            out.append(("x", "".join(buf), None))
            continue
        j = i                                      # a paragraph
        while j < len(lines) and lines[j].strip() and not re.match(r"(#{1,3} |```|\||!\[|\s*([-*]|\d+\.) )", lines[j]):
            j += 1
        text = " ".join(x.strip() for x in lines[i:j])
        out.append(("x", "<p>%s</p>" % inline(text), None))
        i = max(j, i + 1)
    return out


def main():
    md = open(os.path.join(HERE, "README.md"), encoding="utf-8").read()
    version = json.load(open(os.path.join(HERE, "plugin.json"), encoding="utf-8"))["version"]
    archive = pymupdf.Archive()

    def pictures(path):
        """A picture of the README as a JPEG in the archive (smaller than the PNG)."""
        full = os.path.join(HERE, path.replace("/", os.sep))
        if not os.path.isfile(full):
            print("WARNING: picture not found:", path)
            return None
        name = os.path.splitext(os.path.basename(path))[0] + ".jpg"
        if not archive.has_entry(name):
            buf = io.BytesIO()
            Image.open(full).convert("RGB").save(buf, "JPEG", quality=88, optimize=True)
            archive.add(buf.getvalue(), name)
        return name

    blocks = to_html(md, pictures)
    first_h2 = next(k for k, b in enumerate(blocks) if b[0] == "h2")
    titles = [b[2][1] for b in blocks if b[0] == "h2"]

    # Chunks that stay together on a page: (html, [headings], gap above). A heading keeps what follows it:
    # an "h3" section whole, an "h2" its first block.
    cover = ('<p class="cover-title">NoctoSynth</p><p class="cover-sub">User manual</p>'
             '<p class="cover-by">Version %s · by DumaDos</p>' % version
             + "".join(b[1] for b in blocks[:first_h2]).replace("<p>", '<p class="lead">')
                  .replace('width="%d"' % PICTURE_WIDTH, 'width="%d"' % int(PAGE.width - 2 * MARGIN))
             + '<p class="cover-note">Tested on the MPC Live III.</p>')
    contents = "<h2>Contents</h2><ol>%s</ol>" % "".join(
        "<li>%s</li>" % html.escape(t, quote=False) for t in titles)
    chunks = [(cover, [], 0, True), (contents, [], 0, False)]
    k = first_h2
    while k < len(blocks):
        kind, text, head = blocks[k]
        heads, gap = ([head] if head else []), (16 if kind == "h2" else 12 if kind == "h3" else 0)
        k += 1
        if kind == "h2" and k < len(blocks) and blocks[k][0] == "h3":
            text += '<p style="font-size: 3pt;"> </p>' + blocks[k][1]
            heads.append(blocks[k][2])
            kind = "h3"
            k += 1
        if kind == "h3":
            while k < len(blocks) and blocks[k][0] == "x":
                text += blocks[k][1]
                k += 1
        else:                                      # a heading keeps its first block; "…:" keeps what it announces
            if kind == "h2" and k < len(blocks) and blocks[k][0] == "x":
                text += blocks[k][1]
                k += 1
                if k < len(blocks) and blocks[k][1].startswith(("<table", "<p><img")):
                    text += blocks[k][1]           # a short introduction keeps its table or picture
                    k += 1
            while text.rstrip().endswith(":</p>") and k < len(blocks) and blocks[k][0] == "x":
                text += blocks[k][1]
                k += 1
        chunks.append((text, heads, gap, False))

    top, bottom = 40, PAGE.height - 44
    tmp = io.BytesIO()
    writer = pymupdf.DocumentWriter(tmp)
    state = {"page": 1, "dev": writer.begin_page(PAGE), "y": top}

    def new_page():
        writer.end_page()
        state["page"] += 1
        state["dev"] = writer.begin_page(PAGE)
        state["y"] = top

    marks = []
    for text, heads, gap, page_after in chunks:
        story = pymupdf.Story(html="<html><body>%s</body></html>" % text, user_css=CSS, archive=archive)
        y = state["y"] + (gap if state["y"] > top else 0)
        more, filled = story.place(pymupdf.Rect(MARGIN, y, PAGE.width - MARGIN, bottom))
        # (a table that runs over the bottom is not reported as "more": look at where it ended, too)
        if (more or filled[3] > bottom + 0.5) and state["y"] > top:   # no room below what is there
            new_page()
            story.reset()
            more, filled = story.place(pymupdf.Rect(MARGIN, top, PAGE.width - MARGIN, bottom))
        if not more and filled[3] > bottom + 0.5:
            print("WARNING: a table is taller than a page and is cut off on page", state["page"])
        marks += [[lv, t, state["page"]] for lv, t in heads]
        story.draw(state["dev"])
        while more:                                # longer than a page: carry on over the next ones
            new_page()
            more, filled = story.place(pymupdf.Rect(MARGIN, top, PAGE.width - MARGIN, bottom))
            story.draw(state["dev"])
        state["y"] = filled[3] + 2
        if page_after:
            new_page()
    writer.end_page()
    writer.close()

    doc = pymupdf.open("pdf", tmp.getvalue())
    for n, page in enumerate(doc):
        if n == 0:
            continue
        page.insert_text((MARGIN, PAGE.height - 26), "NoctoSynth %s · User manual" % version,
                         fontsize=8, color=(0.4, 0.43, 0.44))
        label = str(n + 1)
        page.insert_text((PAGE.width - MARGIN - pymupdf.get_text_length(label, fontsize=8), PAGE.height - 26),
                         label, fontsize=8, color=(0.4, 0.43, 0.44))
    doc.set_toc(marks)
    doc.set_metadata({"title": "NoctoSynth %s: User manual" % version, "author": "DumaDos",
                      "subject": "An additive synthesizer for Akai MPC standalone hardware"})
    doc.save(OUT, garbage=4, deflate=True)
    print("Wrote %s (%d pages, %.1f MB)" % (OUT, len(doc), os.path.getsize(OUT) / 1e6))
    doc.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
