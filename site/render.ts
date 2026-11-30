import { Marked, type Tokens } from "marked";
import { highlight } from "./highlight.ts";

export type Heading = { depth: number; text: string; id: string };

export const slug = (text: string): string =>
  text
    .toLowerCase()
    .replace(/<[^>]*>/g, "")
    .replace(/[^\p{L}\p{N} _-]/gu, "")
    .trim()
    .replace(/ /g, "-");

const stripMarks = (s: string) => s.replace(/[`*_]/g, "").replace(/\[([^\]]*)\]\([^)]*\)/g, "$1");

export type Rendered = { html: string; headings: Heading[]; title: string };

// resolve maps a link target found in markdown to the href the page should use
export function render(source: string, resolve: (href: string) => string): Rendered {
  const headings: Heading[] = [];
  const seen = new Map<string, number>();
  const marked = new Marked({ gfm: true });

  marked.use({
    renderer: {
      heading(this, { tokens, depth }: Tokens.Heading) {
        const inner = this.parser.parseInline(tokens);
        const text = stripMarks(tokens.map((t) => ("text" in t ? String(t.text) : t.raw)).join(""));
        let id = slug(text);
        const n = seen.get(id) ?? 0;
        seen.set(id, n + 1);
        if (n > 0) id = `${id}-${n}`;
        headings.push({ depth, text, id });
        return `<h${depth} id="${id}"><a class="anchor" href="#${id}">${inner}</a></h${depth}>\n`;
      },
      code({ text, lang }: Tokens.Code) {
        const l = (lang ?? "").split(/\s/)[0];
        const cls = l ? ` class="lang-${l}"` : "";
        return `<pre><code${cls}>${highlight(l, text)}</code></pre>\n`;
      },
      link(this, { href, title, tokens }: Tokens.Link) {
        const inner = this.parser.parseInline(tokens);
        const to = resolve(href);
        const external = /^[a-z][a-z0-9+.-]*:/i.test(to);
        const t = title ? ` title="${title.replace(/"/g, "&quot;")}"` : "";
        return `<a href="${to}"${t}${external ? ' rel="noopener"' : ""}>${inner}</a>`;
      },
    },
  });

  const html = marked.parse(source, { async: false }) as string;
  const first = headings.find((h) => h.depth === 1);
  return { html, headings, title: first?.text ?? "" };
}
