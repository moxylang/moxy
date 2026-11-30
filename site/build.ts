// Renders the repository's markdown into a static site.
//   bun run build.ts [outdir]      (default: dist, next to this file)
// Environment: GITHUB_REPOSITORY (default moxylang/moxy) is used for "edit" and
// source links.
import { cpSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import { dirname, join, posix, relative, resolve } from "node:path";
import { groups, labels } from "./nav.ts";
import { page, type NavGroup } from "./page.ts";
import { highlightC } from "./highlight.ts";
import { render } from "./render.ts";

const here = import.meta.dir;
const repoRoot = resolve(here, "..");
const outDir = resolve(process.argv[2] ?? join(here, "dist"));
const site = "Moxy";
const repo = process.env.GITHUB_REPOSITORY ?? "moxylang/moxy";
const ghBlob = `https://github.com/${repo}/blob/main/`;
const ghTree = `https://github.com/${repo}/tree/main/`;

// repo-relative posix path of every source page
function collect(): string[] {
  const found = ["README.md", "CONTRIBUTING.md", "ROADMAP.md"].filter((p) => existsSync(join(repoRoot, p)));
  const walk = (dir: string) => {
    for (const name of readdirSync(join(repoRoot, dir)).sort()) {
      const rel = posix.join(dir, name);
      if (statSync(join(repoRoot, rel)).isDirectory()) walk(rel);
      else if (name.endsWith(".md") || name.endsWith(".ebnf")) found.push(rel);
    }
  };
  walk("docs");
  return found;
}

// where a source page is written, relative to the site root
function outPath(src: string): string {
  if (src === "README.md") return "index.html";
  if (src.endsWith("/README.md")) return src.slice(0, -"README.md".length) + "index.html";
  return src.replace(/\.(md|ebnf)$/, ".html").replace(/^(CONTRIBUTING|ROADMAP)\.html$/, (m) => m.toLowerCase());
}

const sources = collect();
const outs = new Map(sources.map((s) => [s, outPath(s)]));
const known = new Set(sources);

const rel = (from: string, to: string) => {
  const r = relative(posix.dirname(from), to).split("\\").join("/");
  return r === "" ? posix.basename(to) : r;
};

function linker(src: string, here: string) {
  return (href: string): string => {
    if (/^[a-z][a-z0-9+.-]*:/i.test(href) || href.startsWith("#") || href.startsWith("//")) return href;
    const [path, hash] = href.split("#");
    const target = posix.normalize(posix.join(posix.dirname(src), decodeURI(path)));
    const frag = hash ? `#${hash}` : "";
    if (known.has(target)) return rel(here, outs.get(target)!) + frag;
    const abs = join(repoRoot, target);
    if (existsSync(abs)) {
      const readme = posix.join(target, "README.md");
      if (statSync(abs).isDirectory()) return known.has(readme) ? rel(here, outs.get(readme)!) + frag : ghTree + target;
      return ghBlob + target;
    }
    console.warn(`  warning: ${src}: link target not found: ${href}`);
    return href;
  };
}

rmSync(outDir, { recursive: true, force: true });
mkdirSync(outDir, { recursive: true });

const titles = new Map<string, string>();
const rendered = new Map<string, ReturnType<typeof render>>();
for (const src of sources) {
  const text = readFileSync(join(repoRoot, src), "utf8");
  const r = src.endsWith(".ebnf")
    ? { html: `<h1 id="grammar">Grammar</h1>\n<pre><code class="lang-ebnf">${highlightC(text)}</code></pre>\n`, headings: [], title: "Grammar" }
    : render(text, linker(src, outs.get(src)!));
  rendered.set(src, r);
  titles.set(src, labels[src] ?? (r.title || src));
}

const listed = new Set(groups.flatMap((g) => g.pages));
const extra = sources.filter((s) => !listed.has(s));
const allGroups = extra.length ? [...groups, { title: "More", pages: extra }] : groups;

let count = 0;
for (const src of sources) {
  const here = outs.get(src)!;
  const r = rendered.get(src)!;
  const nav: NavGroup[] = allGroups.map((g) => ({
    title: g.title,
    items: g.pages
      .filter((p) => known.has(p))
      .map((p) => ({ label: titles.get(p)!, href: rel(here, outs.get(p)!), current: p === src })),
  }));
  const html = page({
    title: src === "README.md" ? site : titles.get(src)!,
    site,
    root: posix.dirname(here) === "." ? "" : relative(posix.dirname(here), ".").split("\\").join("/") + "/",
    body: r.html,
    nav,
    headings: r.headings,
    edit: ghBlob + src,
  });
  const file = join(outDir, here);
  mkdirSync(dirname(file), { recursive: true });
  writeFileSync(file, html);
  count++;
}

cpSync(join(here, "style.css"), join(outDir, "style.css"));
writeFileSync(join(outDir, ".nojekyll"), "");
// raw copies of non-markdown files under docs/, so links to them resolve on the site too
cpSync(join(repoRoot, "docs/grammar.ebnf"), join(outDir, "docs/grammar.ebnf"));

// size of everything written
const size = (dir: string): number =>
  readdirSync(dir).reduce((n, f) => {
    const p = join(dir, f);
    return n + (statSync(p).isDirectory() ? size(p) : statSync(p).size);
  }, 0);
console.log(`built ${count} pages into ${relative(process.cwd(), outDir) || "."}: ${(size(outDir) / 1024).toFixed(1)} KiB`);
