// Line counts for docs/port.md and README.md.
//   CJSON=/path/to/cJSON bun examples/cjson/count.ts
//
// code: lines left after removing comments and blank lines.
// code without braces: code, minus lines that are only "{" or "}" (with an
//   optional ";" or ","); cJSON puts every brace on its own line, the port
//   doesn't, so this is the fairer comparison.
// allocates / frees: code lines that call an allocator or a release:
//   malloc, realloc, allocate, reallocate, cJSON_malloc, cJSON_strdup,
//   cJSON_New_Item, ensure (cJSON's print buffer), and the port's copy_* and
//   new_item helpers; free, deallocate, cJSON_free, cJSON_Delete.
// goto fail: "goto fail" / "goto cleanup" lines and their labels.
// cJSON.c is split by function: "core" is what json/ reimplements (parse,
// print, minify, compare and their buffers), "api" is what capi/ keeps.

import { readFileSync, readdirSync } from "node:fs";
import { join } from "node:path";

const here = import.meta.dir;
const cjson = process.env.CJSON;
if (!cjson) throw new Error("set CJSON to a cJSON 1.7.19 checkout");

const CORE = new Set([
  "get_decimal_point", "parse_number", "ensure", "update_offset", "compare_double", "print_number",
  "parse_hex4", "utf16_literal_to_utf8", "parse_string", "print_string_ptr", "print_string",
  "buffer_skip_whitespace", "skip_utf8_bom", "parse_value", "print_value", "parse_array", "print_array",
  "parse_object", "print_object", "print", "skip_oneline_comment", "skip_multiline_comment",
  "minify_string", "cJSON_Minify", "cJSON_Compare",
]);

// comments become spaces; string and char literals are kept
const strip = (src: string): string => {
  let out = "";
  let i = 0;
  while (i < src.length) {
    const c = src[i], d = src[i + 1];
    if (c === "/" && d === "/") {
      while (i < src.length && src[i] !== "\n") i++;
    } else if (c === "/" && d === "*") {
      i += 2;
      while (i < src.length && !(src[i] === "*" && src[i + 1] === "/")) out += src[i++] === "\n" ? "\n" : "";
      i += 2;
    } else if (c === '"' || c === "'") {
      out += src[i++];
      while (i < src.length && src[i] !== c) {
        if (src[i] === "\\") out += src[i++];
        out += src[i++];
      }
      out += src[i++] ?? "";
    } else out += src[i++];
  }
  return out;
};

const ALLOC = /\b(malloc|realloc|allocate|reallocate|cJSON_malloc|cJSON_strdup|cJSON_New_Item|ensure|copy_bytes|copy_cstr|copy_string|new_item)\s*\(/;
const FREE = /\b(free|deallocate|cJSON_free|cJSON_Delete)\s*\(/;
const GOTO = /\bgoto\s+(fail|cleanup)\b|^\s*(fail|cleanup)\s*:/;
const BRACE = /^\s*[{}][;,]?\s*$/;

type Count = { code: number; nobrace: number; alloc: number; free: number; goto: number };
const zero = (): Count => ({ code: 0, nobrace: 0, alloc: 0, free: 0, goto: 0 });

const add = (c: Count, line: string) => {
  if (!line.trim()) return;
  c.code++;
  if (!BRACE.test(line)) c.nobrace++;
  if (ALLOC.test(line)) c.alloc++;
  if (FREE.test(line)) c.free++;
  if (GOTO.test(line)) c.goto++;
};

// cJSON.c, split into core and api by the function each line belongs to
const splitC = (path: string): { core: Count; api: Count } => {
  const lines = strip(readFileSync(path, "utf8")).split("\n");
  const core = zero(), api = zero();
  let depth = 0;
  let name = "";
  let pending: string[] = [];
  for (const line of lines) {
    if (depth === 0) {
      const m = line.match(/(\w+)\s*\([^;]*$/);
      if (m && !line.trim().startsWith("#")) name = m[1] === "CJSON_PUBLIC" ? (line.match(/\)\s*(\w+)\s*\(/)?.[1] ?? m[1]) : m[1];
      pending.push(line);
    }
    for (const ch of line) depth += ch === "{" ? 1 : ch === "}" ? -1 : 0;
    if (depth > 0 || pending.length === 0) {
      if (pending.length) {
        for (const p of pending) add(CORE.has(name) ? core : api, p);
        pending = [];
      } else add(CORE.has(name) ? core : api, line);
    } else if (/[;}]\s*$/.test(line) || line.trim().startsWith("#")) {
      for (const p of pending) add(CORE.has(name) && /}\s*$/.test(line) ? core : api, p);
      pending = [];
      name = "";
    }
  }
  for (const p of pending) add(api, p);
  return { core, api };
};

const countDir = (dir: string): Count => {
  const c = zero();
  for (const f of readdirSync(dir).filter((f) => f.endsWith(".mxy"))) {
    for (const line of strip(readFileSync(join(dir, f), "utf8")).split("\n")) add(c, line);
  }
  return c;
};

const sum = (a: Count, b: Count): Count => ({
  code: a.code + b.code, nobrace: a.nobrace + b.nobrace, alloc: a.alloc + b.alloc, free: a.free + b.free, goto: a.goto + b.goto,
});

const c = splitC(join(cjson, "cJSON.c"));
const core = countDir(join(here, "json"));
const capi = countDir(join(here, "capi"));
const row = (name: string, x: Count) =>
  `| ${name} | ${x.code} | ${x.nobrace} | ${x.alloc} | ${x.free} | ${x.goto} |`;
console.log("| | code | code without braces | allocates | frees | goto fail |");
console.log("|---|---:|---:|---:|---:|---:|");
console.log(row("cJSON.c, core (parse, print, minify, compare)", c.core));
console.log(row("json/ (Moxy)", core));
console.log(row("cJSON.c, api (nodes, tree, create)", c.api));
console.log(row("capi/ (Moxy, C-style)", capi));
console.log(row("cJSON.c, total", sum(c.core, c.api)));
console.log(row("port, total", sum(core, capi)));
