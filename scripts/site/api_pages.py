#!/usr/bin/env python3
"""The site's developer pages (site/api.html, site/tr/api.html) from docs/api/README.md and
README.tr.md: run after changing them. Knows only the Markdown those use: headings, paragraphs,
lists (one level, and code blocks inside), tables, fenced code, `code`, **bold**, *italic*, links."""

import html
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
GITHUB = "https://github.com/kasimtmc/AirLink/blob/main/docs/"


def inline(text, lang):
    codes = []  # (code first, so that **bold** may hold `code`)

    def keep(m):
        codes.append("<code>" + html.escape(m.group(1)) + "</code>")
        return f"\x00{len(codes) - 1}\x00"

    s = html.escape(re.sub(r"`([^`]+)`", keep, text), quote=False)
    s = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", s)
    s = re.sub(r"(?<![*\w])\*(?!\s)(.+?)(?<!\s)\*(?!\w)", r"<em>\1</em>", s)

    def link(m):
        label, href = m.group(1), m.group(2)
        if href in ("README.md", "README.tr.md"):  # (the other language's page)
            href = "tr/api.html" if lang == "en" else "../api.html"
        elif not href.startswith("http"):
            href = GITHUB + "api/" + href
        return f'<a href="{html.escape(href)}">{label}</a>'

    s = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", link, s)
    return re.sub(r"\x00(\d+)\x00", lambda m: codes[int(m.group(1))], s)


def slug(text):
    text = re.sub(r"<[^>]+>", "", text).lower()
    return re.sub(r"[^\w]+", "-", text).strip("-")


def convert(md, lang):
    lines = md.split("\n")
    out, i, title = [], 0, ""
    while i < len(lines):
        line = lines[i]
        if line.startswith("```"):
            code = []
            i += 1
            while i < len(lines) and not lines[i].startswith("```"):
                code.append(lines[i])
                i += 1
            out.append("<pre><code>" + html.escape("\n".join(code)) + "</code></pre>")
            i += 1
            continue
        m = re.match(r"(#{1,4}) (.*)", line)
        if m:
            level, text = len(m.group(1)), inline(m.group(2), lang)
            if level == 1:
                title = m.group(2)
                out.append(f"<h1>{text}</h1>")
            else:
                out.append(f'<h{level} id="{slug(text)}">{text}</h{level}>')
            i += 1
            continue
        if line.startswith("|"):
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                cells = [c.strip() for c in re.split(r"(?<!\\)\|", lines[i].strip())[1:-1]]
                if not all(re.fullmatch(r":?-+:?", c) for c in cells):
                    rows.append(cells)
                i += 1
            t = ["<table>", "<thead><tr>" + "".join(f"<th>{inline(c, lang)}</th>" for c in rows[0]) + "</tr></thead>", "<tbody>"]
            for r in rows[1:]:
                t.append("<tr>" + "".join(f"<td>{inline(c, lang)}</td>" for c in r) + "</tr>")
            out.append("\n".join(t + ["</tbody></table>"]))
            continue
        m = re.match(r"(- |\d+\. )(.*)", line)
        if m:
            tag = "ul" if m.group(1) == "- " else "ol"
            items = []
            while i < len(lines):
                m = re.match(r"(- |\d+\. )(.*)", lines[i])
                if m:
                    items.append([inline(m.group(2), lang)])
                    i += 1
                elif lines[i].startswith("  ") and items:
                    sub = lines[i].strip()
                    if sub.startswith("```"):  # (a code block in the item)
                        code = []
                        i += 1
                        while i < len(lines) and not lines[i].strip().startswith("```"):
                            code.append(lines[i][2:] if lines[i].startswith("  ") else lines[i])
                            i += 1
                        items[-1].append("<pre><code>" + html.escape("\n".join(code)) + "</code></pre>")
                        i += 1
                    elif re.match(r"(- |\d+\. )", sub):  # (a nested list item)
                        items[-1].append("<ul><li>" + inline(sub[2:] if sub.startswith("- ") else sub.split(" ", 1)[1], lang) + "</li></ul>")
                        i += 1
                    elif sub:
                        items[-1].append(inline(sub, lang))
                        i += 1
                    else:
                        i += 1
                else:
                    break
            body = "".join("<li>" + " ".join(parts).replace("</ul> <ul>", "") + "</li>" for parts in items)
            out.append(f"<{tag}>{body}</{tag}>")
            continue
        if not line.strip():
            i += 1
            continue
        para = []
        while i < len(lines) and lines[i].strip() and not re.match(r"(#|\||```|- |\d+\. )", lines[i]):
            para.append(lines[i].strip())
            i += 1
        out.append("<p>" + inline(" ".join(para), lang) + "</p>")
    return title, "\n".join(out)


def page(lang):
    src = ROOT / "docs/api" / ("README.md" if lang == "en" else "README.tr.md")
    title, body = convert(src.read_text(encoding="utf-8"), lang)
    up = "" if lang == "en" else "../"
    other = "tr/api.html" if lang == "en" else "../api.html"
    switch = (f'<a href="{other}" hreflang="tr" lang="tr">TR</a><span aria-current="true">EN</span>' if lang == "en"
              else f'<span aria-current="true">TR</span><a href="{other}" hreflang="en" lang="en">EN</a>')
    alt = "tr/api.html" if lang == "en" else "api.html"
    return f"""<!doctype html>
<html lang="{lang}">
<head>
<meta charset="utf-8">
<script>if (location.hostname.endsWith('github.io')) location.replace('https://plyground.org/airlink' + location.pathname.replace(/^\\/AirLink/i, '') + location.search + location.hash);</script>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{html.escape(title)} · AirLink</title>
<link rel="icon" href="{up}airlink.svg">
<link rel="stylesheet" href="{up}style.css">
<link rel="alternate" hreflang="{'tr' if lang == 'en' else 'en'}" href="https://plyground.org/airlink/{alt}">
</head>
<body>
<header>
  <img src="{up}airlink.svg" alt="">
  <a href="./">AirLink</a>
  <nav><a href="https://github.com/kasimtmc/AirLink/tree/main/docs/api">GitHub</a><span class="lang">{switch}</span></nav>
</header>
<main class="doc">
<!-- Made from docs/api/{src.name} by scripts/site/api_pages.py: edit that, not this. -->
{body}
</main>
</body>
</html>
"""


if __name__ == "__main__":
    (ROOT / "site/api.html").write_text(page("en"), encoding="utf-8")
    (ROOT / "site/tr/api.html").write_text(page("tr"), encoding="utf-8")
    print("site/api.html, site/tr/api.html")
