// Drives moxylsp over stdio with JSON-RPC and checks the responses.
// Run from tools/moxylsp after `make`:  bun tests/lsp.test.ts
import { mkdtempSync, mkdirSync, writeFileSync, rmSync, readFileSync, existsSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";

const here = import.meta.dir;
const server = process.env.LSP_SERVER ?? resolve(here, "..", "moxylsp");
const moxy = process.env.MOXY_PATH ?? resolve(here, "..", "..", "..", "build", "moxy");
if (!existsSync(server)) throw new Error(`build the server first: ${server}`);
if (!existsSync(moxy)) throw new Error(`moxy compiler not found: ${moxy}`);

const dir = mkdtempSync(join(tmpdir(), "moxylsp-"));
const uriOf = (p: string) => "file://" + p;

// ---- client ----

const proc = Bun.spawn([server], {
  stdin: "pipe",
  stdout: "pipe",
  stderr: "inherit",
  env: { ...process.env, MOXY_PATH: moxy },
});

type Msg = { id?: number; method?: string; params?: any; result?: any; error?: any };
const pending = new Map<number, (m: Msg) => void>();
const notes: Msg[] = [];
const waiters: (() => void)[] = [];
let nextId = 1;

(async () => {
  const dec = new TextDecoder();
  let buf = new Uint8Array(0);
  for await (const chunk of proc.stdout as any as AsyncIterable<Uint8Array>) {
    const merged = new Uint8Array(buf.length + chunk.length);
    merged.set(buf);
    merged.set(chunk, buf.length);
    buf = merged;
    for (;;) {
      const head = dec.decode(buf.slice(0, Math.min(buf.length, 200)));
      const end = head.indexOf("\r\n\r\n");
      if (end < 0) break;
      const m = /Content-Length: (\d+)/i.exec(head.slice(0, end));
      if (!m) throw new Error("bad frame: " + head);
      const len = Number(m[1]);
      const start = end + 4;
      if (buf.length < start + len) break;
      const msg: Msg = JSON.parse(dec.decode(buf.slice(start, start + len)));
      if (process.env.LSPTRACE) console.error("<<", JSON.stringify(msg).slice(0, 160));
      buf = buf.slice(start + len);
      if (msg.id !== undefined && !msg.method) pending.get(msg.id)?.(msg);
      else {
        notes.push(msg);
        waiters.splice(0).forEach((w) => w());
      }
    }
  }
})();

function send(msg: object) {
  if (process.env.LSPTRACE) console.error(">>", JSON.stringify(msg).slice(0, 160));
  const body = new TextEncoder().encode(JSON.stringify(msg));
  proc.stdin.write(`Content-Length: ${body.length}\r\n\r\n`);
  proc.stdin.write(body);
  proc.stdin.flush();
}

function request(method: string, params: any): Promise<Msg> {
  const id = nextId++;
  return new Promise((res, rej) => {
    const t = setTimeout(() => rej(new Error(`timeout waiting for ${method}`)), 20000);
    pending.set(id, (m) => {
      clearTimeout(t);
      res(m);
    });
    send({ jsonrpc: "2.0", id, method, params });
  });
}

const notify = (method: string, params: any) => send({ jsonrpc: "2.0", method, params });

async function diagnosticsFor(uri: string, after: number): Promise<any[]> {
  for (let i = 0; i < 400; i++) {
    for (let k = notes.length - 1; k >= after; k--) {
      const n = notes[k];
      if (n.method === "textDocument/publishDiagnostics" && n.params.uri === uri) return n.params.diagnostics;
    }
    await new Promise<void>((r) => {
      waiters.push(r);
      setTimeout(r, 50);
    });
  }
  throw new Error("no diagnostics for " + uri);
}

// ---- helpers ----

let failures = 0;
let checks = 0;
function ok(cond: boolean, what: string, detail?: unknown) {
  checks++;
  if (cond) return;
  failures++;
  console.log(`FAIL ${what}` + (detail === undefined ? "" : "\n     " + JSON.stringify(detail)));
}
function eq(got: unknown, want: unknown, what: string) {
  ok(JSON.stringify(got) === JSON.stringify(want), what, { got, want });
}

type Pos = { line: number; character: number };
function offsetOf(text: string, p: Pos): number {
  const lines = text.split("\n");
  let off = 0;
  for (let i = 0; i < p.line; i++) off += lines[i].length + 1;
  // positions count UTF-16 units, as JS strings do
  return off + p.character;
}
function applyEdits(text: string, edits: { range: { start: Pos; end: Pos }; newText: string }[]): string {
  const sorted = [...edits].sort((a, b) => offsetOf(text, b.range.start) - offsetOf(text, a.range.start));
  let out = text;
  for (const e of sorted) out = out.slice(0, offsetOf(text, e.range.start)) + e.newText + out.slice(offsetOf(text, e.range.end));
  return out;
}
/** position of the nth (0-based) occurrence of `needle`, offset into it by `into` characters */
function at(text: string, needle: string, nth = 0, into = 0): Pos {
  let idx = -1;
  for (let i = 0; i <= nth; i++) idx = text.indexOf(needle, idx + 1);
  if (idx < 0) throw new Error(`no ${needle} #${nth}`);
  const before = text.slice(0, idx + into);
  const line = before.split("\n").length - 1;
  return { line, character: before.length - (before.lastIndexOf("\n") + 1) };
}

async function open(path: string, text: string) {
  writeFileSync(path, text);
  const mark = notes.length;
  notify("textDocument/didOpen", { textDocument: { uri: uriOf(path), languageId: "moxy", version: 1, text } });
  return { uri: uriOf(path), diags: await diagnosticsFor(uriOf(path), mark) };
}

// ---- fixtures ----

const header = `struct Shape {
    int sides;
    string name;
}

int twice(int n) {
    return n * 2;
}
`;

const main = `#include "shapes.mxy"

enum Color { Red, Green, Blue(int shade) }

int add(int a, int b) {
    int total = a + b;
    return total;
}

int count = 7;

void main() {
    int total = add(1, 2);
    auto label = "total \\(total)";
    auto items = [1, 2, 3];
    for item in items {
        int total = item * 2;
        print(total);
    }
    Shape s = Shape{ .sides = 3, .name = "tri" };
    print(s.sides, twice(count), label);
    Color c = Color::Blue(2);
    match c {
        Blue(shade) => print(shade),
        _ => print(0)
    }
    auto sq = (int v) => v * v;
    print(sq(add(total, 1)));
    match sq(3) {
        big if big > 9 => print(big),
        _ => print(0)
    }
    match s {
        Shape{ .sides = 3, .name = nm } if nm != "" => print(nm),
        _ => print(1)
    }
}
`;

try {
  const init = await request("initialize", { processId: null, rootUri: uriOf(dir), capabilities: {} });
  const caps = init.result.capabilities;
  for (const c of ["definitionProvider", "referencesProvider", "renameProvider", "documentFormattingProvider", "inlayHintProvider", "codeActionProvider", "hoverProvider"])
    ok(!!caps[c], `capability ${c}`);
  notify("initialized", {});

  writeFileSync(join(dir, "shapes.mxy"), header);
  const mainPath = join(dir, "main.mxy");
  const doc = await open(mainPath, main);
  eq(doc.diags.filter((d) => d.severity === 1), [], "sample program has no errors");

  // ---- definition ----
  const def = async (p: Pos, uri = doc.uri) => (await request("textDocument/definition", { textDocument: { uri }, position: p })).result;

  let r = await def(at(main, "add(1", 0));
  eq([r.uri, r.range.start.line], [doc.uri, 4], "definition of a function call");

  r = await def(at(main, "total;", 0));
  eq(r.range.start, { line: 5, character: 8 }, "definition of a local in the same function");

  r = await def(at(main, "a + b", 0));
  eq(r.range.start, { line: 4, character: 12 }, "definition of a parameter");

  r = await def(at(main, "print(total)", 0, 6));
  eq(r.range.start, { line: 16, character: 12 }, "inner declaration shadows the outer one");

  r = await def(at(main, "total)", 0)); // add(total, 1) inside print(sq(...))
  eq(r.range.start, { line: 12, character: 8 }, "outer local is found again after the inner block ends");

  r = await def(at(main, "twice(count)", 0));
  eq([r.uri, r.range.start.line], [uriOf(join(dir, "shapes.mxy")), 5], "definition across #include");

  r = await def(at(main, "Shape{", 0));
  eq([r.uri, r.range.start.line], [uriOf(join(dir, "shapes.mxy")), 0], "type defined in an included file");

  r = await def(at(main, ".sides", 1, 1));
  eq([r.uri, r.range.start], [uriOf(join(dir, "shapes.mxy")), { line: 1, character: 8 }], "field through member access");

  r = await def(at(main, "Blue(shade)", 0));
  eq(r.range.start.line, 2, "enum variant in a match arm");

  r = await def(at(main, "shade)", 1));
  eq(r.range.start, { line: 23, character: 13 }, "match binding");

  r = await def(at(main, "big)", 0));
  eq(r.range.start, { line: 29, character: 8 }, "match binding with a guard");

  r = await def(at(main, "big >", 0));
  eq(r.range.start, { line: 29, character: 8 }, "binding read in the guard");

  r = await def(at(main, "nm)", 0));
  eq(r.range.start, { line: 33, character: 35 }, "binding in a struct pattern");

  r = await def(at(main, "v * v", 0, 4));
  eq(r.range.start, { line: 26, character: 19 }, "lambda parameter");

  r = await def(at(main, "total)\";", 0));
  eq(r.range.start.line, 12, "name inside string interpolation");

  r = await def(at(main, "print(", 0));
  eq(r, null, "unknown (builtin) name has no definition");

  // ---- references ----
  const refs = async (p: Pos, includeDeclaration = true, uri = doc.uri) =>
    (await request("textDocument/references", { textDocument: { uri }, position: p, context: { includeDeclaration } })).result;

  let list = await refs(at(main, "add(int", 0));
  eq(list.map((l: any) => l.range.start.line), [4, 12, 27], "references of a function");
  list = await refs(at(main, "add(int", 0), false);
  eq(list.map((l: any) => l.range.start.line), [12, 27], "references without the declaration");

  list = await refs(at(main, "total = a", 0));
  eq(list.map((l: any) => l.range.start.line), [5, 6], "references stay inside the function scope");

  list = await refs(at(main, "int total = item", 0, 4));
  eq(list.map((l: any) => l.range.start.line), [16, 17], "shadowing local has its own references");

  list = await refs(at(main, "count", 0, 1));
  eq(list.length, 2, "global variable references");

  list = await refs(at(header, "twice(int", 0, 1), true, uriOf(join(dir, "shapes.mxy")));
  ok(list.some((l: any) => l.uri === doc.uri), "references from a header reach the open document that uses it", list);

  // ---- rename ----
  let pr = (await request("textDocument/prepareRename", { textDocument: { uri: doc.uri }, position: at(main, "add(1", 0, 1) })).result;
  eq([pr.placeholder, pr.range.start.line], ["add", 12], "prepareRename");

  let rn = (await request("textDocument/rename", { textDocument: { uri: doc.uri }, position: at(main, "total = a", 0), newName: "sum" })).result;
  let renamed = applyEdits(main, rn.changes[doc.uri]);
  ok(renamed.includes("int sum = a + b;") && renamed.includes("return sum;"), "rename a local", renamed.split("\n").slice(4, 8));
  ok(renamed.includes("int total = add(1, 2);") && renamed.includes("int total = item * 2;"), "rename leaves other scopes alone");

  rn = (await request("textDocument/rename", { textDocument: { uri: doc.uri }, position: at(main, "add(int", 0, 1), newName: "plus" })).result;
  renamed = applyEdits(main, rn.changes[doc.uri]);
  eq(renamed.split("plus").length - 1, 3, "rename a function everywhere in the file");

  rn = (await request("textDocument/rename", { textDocument: { uri: doc.uri }, position: at(main, "twice(count", 0), newName: "doubled" })).result;
  const files = Object.keys(rn.changes).sort();
  eq(files, [doc.uri, uriOf(join(dir, "shapes.mxy"))].sort(), "rename edits the included file too");

  let bad = await request("textDocument/rename", { textDocument: { uri: doc.uri }, position: at(main, "add(1", 0), newName: "not valid" });
  ok(!!bad.error, "rename to an invalid name is an error", bad);
  bad = await request("textDocument/rename", { textDocument: { uri: doc.uri }, position: at(main, "add(1", 0), newName: "while" });
  ok(!!bad.error, "rename to a keyword is an error", bad);
  bad = await request("textDocument/prepareRename", { textDocument: { uri: doc.uri }, position: at(main, "print(", 0) });
  ok(!!bad.error, "prepareRename on a builtin is an error", bad);

  // ---- hover on a user symbol ----
  let hv = (await request("textDocument/hover", { textDocument: { uri: doc.uri }, position: at(main, "add(1", 0, 1) })).result;
  ok(hv && hv.contents.value.includes("int add(int a, int b)"), "hover shows the declaration", hv);
  hv = (await request("textDocument/hover", { textDocument: { uri: doc.uri }, position: at(main, "int add", 0, 1) })).result;
  ok(hv !== null && hv.contents.value.includes("32-bit"), "builtin hover still works", hv);

  // ---- inlay hints ----
  const hints = (await request("textDocument/inlayHint", { textDocument: { uri: doc.uri }, range: { start: { line: 0, character: 0 }, end: { line: 40, character: 0 } } })).result;
  const labels = hints.map((h: any) => [h.position.line, h.position.character, h.label]);
  eq(labels, [[13, 14, ": string"], [14, 14, ": int[]"], [26, 11, ": fn(int) -> int"]], "inlay hints for auto");
  const narrow = (await request("textDocument/inlayHint", { textDocument: { uri: doc.uri }, range: { start: { line: 14, character: 0 }, end: { line: 14, character: 80 } } })).result;
  eq(narrow.length, 1, "inlay hints respect the requested range");

  // ---- formatting ----
  const ugly = "void main() {\nint x=1;\n    if (x>0) {\n  print(x);\n        }\n}\n";
  const fdoc = await open(join(dir, "ugly.mxy"), ugly);
  const fm = (await request("textDocument/formatting", { textDocument: { uri: fdoc.uri }, options: { tabSize: 4, insertSpaces: true } })).result;
  eq(applyEdits(ugly, fm), "void main() {\n    int x = 1;\n    if (x > 0) {\n        print(x);\n    }\n}\n", "formatting applies the compiler's formatter");
  const again = await request("textDocument/formatting", { textDocument: { uri: fdoc.uri }, options: {} });
  ok(Array.isArray(again.result) && applyEdits(ugly, again.result).startsWith("void main() {\n    int x"), "formatting is repeatable");

  notify("textDocument/didChange", { textDocument: { uri: fdoc.uri, version: 2 }, contentChanges: [{ text: "void main( {\n" }] });
  const broken = await request("textDocument/formatting", { textDocument: { uri: fdoc.uri }, options: {} });
  ok(!!broken.error, "formatting refuses source with a syntax error", broken);

  const clean = await open(join(dir, "clean.mxy"), "void main() {\n    int x = 1;\n    print(x);\n}\n");
  const nothing = (await request("textDocument/formatting", { textDocument: { uri: clean.uri }, options: {} })).result;
  eq(nothing, [], "already formatted source needs no edits");

  // ---- diagnostics and code actions ----
  // a .mxys buffer is checked as a script: top-level statements are fine, errors keep their lines
  const script = '#!/usr/bin/env moxy\nprint("hi")\nint n = "x";\n';
  const scdoc = await open(join(dir, "tool.mxys"), script);
  ok(scdoc.diags.length === 1 && scdoc.diags[0].range.start.line === 2, "a script's error is on its own line", scdoc.diags);
  eq(scdoc.diags[0].code, "E0403", "a script's diagnostic carries its code");

  const semi = "void main() {\n    int y = 1 + 2\n    print(y);\n}\n";
  const sdoc = await open(join(dir, "semi.mxy"), semi);
  ok(sdoc.diags.length === 1 && sdoc.diags[0].severity === 1, "syntax error is one diagnostic", sdoc.diags);
  ok(/help: add ';'/.test(sdoc.diags[0].message), "the compiler's help line is kept in the message", sdoc.diags[0]);
  eq(sdoc.diags[0].code, "E0224", "the diagnostic carries its code");
  ok(/docs\/errors\.md#e0224$/.test(sdoc.diags[0].codeDescription?.href ?? ""), "the code links to its docs entry", sdoc.diags[0]);
  ok(!/E0224/.test(sdoc.diags[0].message), "the code is not repeated in the message", sdoc.diags[0]);
  const acts = (await request("textDocument/codeAction", { textDocument: { uri: sdoc.uri }, range: sdoc.diags[0].range, context: { diagnostics: sdoc.diags } })).result;
  eq(acts.map((a: any) => a.title), ["Add ';'"], "code action for a missing semicolon");
  const fixed = applyEdits(semi, acts[0].edit.changes[sdoc.uri]);
  eq(fixed, "void main() {\n    int y = 1 + 2;\n    print(y);\n}\n", "the semicolon is inserted after the statement");
  const mark = notes.length;
  notify("textDocument/didChange", { textDocument: { uri: sdoc.uri, version: 2 }, contentChanges: [{ text: fixed }] });
  eq(await diagnosticsFor(sdoc.uri, mark), [], "the fixed file is clean");

  const paren = "void main() {\n    print(1 + 2;\n}\n";
  const pdoc = await open(join(dir, "paren.mxy"), paren);
  const pacts = (await request("textDocument/codeAction", { textDocument: { uri: pdoc.uri }, range: pdoc.diags[0].range, context: { diagnostics: pdoc.diags } })).result;
  eq(pacts.map((a: any) => a.title), ["Add ')'"], "code action for an unclosed parenthesis");
  eq(applyEdits(paren, pacts[0].edit.changes[pdoc.uri]), "void main() {\n    print(1 + 2);\n}\n", "the parenthesis is closed before the semicolon");

  const conv = "void main() {\n    int count = 1;\n    string s = count;\n    print(s);\n}\n";
  const cdoc = await open(join(dir, "conv.mxy"), conv);
  const cacts = (await request("textDocument/codeAction", { textDocument: { uri: cdoc.uri }, range: cdoc.diags[0].range, context: { diagnostics: cdoc.diags } })).result;
  eq(cacts.map((a: any) => a.title), ["Wrap in string(...)"], "code action for a type mismatch");
  eq(applyEdits(conv, cacts[0].edit.changes[cdoc.uri]).split("\n")[2], "    string s = string(count);", "the value is wrapped");

  const typo = "void main() {\n    int counter = 1;\n    print(counte);\n}\n";
  const tdoc = await open(join(dir, "typo.mxy"), typo);
  const warn = tdoc.diags.find((d: any) => /did you mean/.test(d.message));
  ok(!!warn && warn.severity === 2, "a warning with a did-you-mean help", tdoc.diags);
  if (warn) {
    const tacts = (await request("textDocument/codeAction", { textDocument: { uri: tdoc.uri }, range: warn.range, context: { diagnostics: [warn] } })).result;
    eq(tacts.map((a: any) => a.title), ["Change to 'counter'"], "code action for a misspelled name");
    eq(applyEdits(typo, tacts[0].edit.changes[tdoc.uri]).split("\n")[2], "    print(counter);", "the name is replaced");
  }

  // actors: a clean file has no diagnostics; a field read from outside is an error
  const actor = "actor Counter {\n    long n;\n    long get() { return self.n; }\n}\nvoid main() {\n    Counter c = Counter{};\n    print(await c.get());\n}\n";
  const adoc = await open(join(dir, "actor.mxy"), actor);
  eq(adoc.diags, [], "an actor program is clean");
  const adef = (await request("textDocument/definition", { textDocument: { uri: adoc.uri }, position: at(actor, "get()", 1, 1) })).result;
  ok(adef && adef.range.start.line === 2, "go to an actor's method from a message", adef);
  const amark = notes.length;
  notify("textDocument/didChange", { textDocument: { uri: adoc.uri, version: 2 }, contentChanges: [{ text: actor.replace("await c.get()", "c.n") }] });
  const afield = await diagnosticsFor(adoc.uri, amark);
  ok(afield.some((d: any) => d.severity === 1 && /reached only by its own methods/.test(d.message)), "reading an actor's field from outside is an error", afield);

  const ring = "ref struct Dir {\n    Dir[] subdirs;\n    Dir up;\n}\nvoid main() {}\n";
  const rdoc = await open(join(dir, "ring.mxy"), ring);
  const cycle = rdoc.diags.find((d: any) => /strong reference cycle/.test(d.message));
  ok(!!cycle && cycle.severity === 2, "a warning for a strong reference cycle", rdoc.diags);
  if (cycle) {
    const racts = (await request("textDocument/codeAction", { textDocument: { uri: rdoc.uri }, range: cycle.range, context: { diagnostics: [cycle] } })).result;
    eq(racts.map((a: any) => a.title), ["Make the field weak", "Keep the field strong"], "code actions for a cycle");
    eq(applyEdits(ring, racts[0].edit.changes[rdoc.uri]).split("\n")[2], "    weak Dir up;", "the field becomes weak");
  }

  const nul = "ref struct Node { string name; }\nvoid main() {\n    Node n = null;\n    print(n == null);\n}\n";
  const ndoc = await open(join(dir, "nul.mxy"), nul);
  const maybe = ndoc.diags.find((d: any) => /may be null/.test(d.message));
  ok(!!maybe && maybe.severity === 2, "a warning for a non-optional ref struct that may be null", ndoc.diags);
  if (maybe) {
    const nacts = (await request("textDocument/codeAction", { textDocument: { uri: ndoc.uri }, range: maybe.range, context: { diagnostics: [maybe] } })).result;
    eq(nacts.map((a: any) => a.title), ["Make it optional"], "code action for a ref struct that may be null");
    eq(applyEdits(nul, nacts[0].edit.changes[ndoc.uri]).split("\n")[2], "    Node? n = null;", "the declaration becomes optional");
  }

  const weak = "ref struct App { bool stopping; }\nref struct Win { weak App app; }\nvoid show(Win w) {\n    print(w.app.stopping);\n}\nvoid main() {}\n";
  const wdoc = await open(join(dir, "weak.mxy"), weak);
  const through = wdoc.diags.find((d: any) => /weak field 'app' may be null/.test(d.message));
  ok(!!through && through.severity === 2, "a warning for reaching through a weak field", wdoc.diags);
  if (through) {
    const wacts = (await request("textDocument/codeAction", { textDocument: { uri: wdoc.uri }, range: through.range, context: { diagnostics: [through] } })).result;
    eq(wacts.map((a: any) => a.title), ["Unwrap with '!'"], "code action for a read through a weak field");
    eq(applyEdits(weak, wacts[0].edit.changes[wdoc.uri]).split("\n")[3], "    print(w.app!.stopping);", "the weak read is unwrapped");
  }

  const none = (await request("textDocument/codeAction", { textDocument: { uri: clean.uri }, range: { start: { line: 0, character: 0 }, end: { line: 0, character: 1 } }, context: { diagnostics: [] } })).result;
  eq(none, [], "no code actions without diagnostics");

  // ---- test blocks: listed as symbols, checked like functions ----
  const bsrc = 'int test(int x) { return x; }\n\ntest "adds (one)" {\n    string s = test(1);\n}\n';
  const bdoc = await open(join(dir, "blocks.mxy"), bsrc);
  ok(bdoc.diags.some((d: any) => d.range.start.line === 3), "an error inside a test block", bdoc.diags);
  const bsyms = (await request("textDocument/documentSymbol", { textDocument: { uri: bdoc.uri } })).result;
  eq(bsyms.map((s: any) => s.name), ["test", 'test "adds (one)"'], "a test block is a symbol");

  // ---- unicode positions are UTF-16 ----
  const uni = 'void main() {\n    string s = "héllo 🙂";\n    int zed = 1;\n    print(s, zed);\n}\n';
  const udoc = await open(join(dir, "uni.mxy"), uni);
  const ud = await def(at(uni, "zed);", 0), udoc.uri);
  eq(ud.range.start, { line: 2, character: 8 }, "definition on a line after multi-byte text");
  const ur = await refs({ line: 3, character: 14 }, true, udoc.uri);
  eq(ur.length, 2, "references with UTF-16 columns");

  // ---- shutdown ----
  const sd = await request("shutdown", null);
  eq(sd.result, null, "shutdown");
  // the server may already have closed its end after shutdown; a closed pipe here is fine
  try {
    notify("exit", null);
  } catch {}
} finally {
  proc.kill();
  rmSync(dir, { recursive: true, force: true });
}

console.log(`${checks - failures}/${checks} checks passed`);
process.exit(failures ? 1 : 0);
