// Tokenises sample lines with the TextMate grammar and checks scopes.  Run: bun test/grammar.test.ts
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { INITIAL, Registry, parseRawGrammar } from "vscode-textmate";
import { createOnigScanner, createOnigString, loadWASM } from "vscode-oniguruma";

const root = join(import.meta.dir, "..");
const wasm = readFileSync(join(root, "node_modules", "vscode-oniguruma", "release", "onig.wasm"));
await loadWASM(wasm.buffer.slice(wasm.byteOffset, wasm.byteOffset + wasm.byteLength) as ArrayBuffer);

const registry = new Registry({
  onigLib: Promise.resolve({ createOnigScanner, createOnigString }),
  loadGrammar: async (scope) =>
    scope === "source.moxy" ? parseRawGrammar(readFileSync(join(root, "syntaxes", "moxy.json"), "utf8"), "moxy.json") : null,
});
const grammar = (await registry.loadGrammar("source.moxy"))!;

type Tok = { text: string; scopes: string[] };
function tokenize(lines: string[]): Tok[][] {
  let state = INITIAL;
  return lines.map((line) => {
    const r = grammar.tokenizeLine(line, state);
    state = r.ruleStack;
    return r.tokens.map((t) => ({ text: line.slice(t.startIndex, t.endIndex), scopes: t.scopes }));
  });
}

let failures = 0;
let checks = 0;
/** the token with exactly this text on the line must carry the scope (a prefix match, as themes do) */
function has(lines: string[], row: number, text: string, scope: string) {
  checks++;
  const toks = tokenize(lines)[row];
  const t = toks.find((x) => x.text === text);
  if (t && t.scopes.some((s) => s === scope || s.startsWith(scope + "."))) return;
  failures++;
  console.log(`FAIL line ${row} "${text}" want ${scope}\n     got ${JSON.stringify(t?.scopes ?? toks.map((x) => x.text))}`);
}
function not(lines: string[], row: number, text: string, scope: string) {
  checks++;
  const t = tokenize(lines)[row].find((x) => x.text === text);
  if (!t || !t.scopes.some((s) => s.startsWith(scope))) return;
  failures++;
  console.log(`FAIL line ${row} "${text}" must not be ${scope}`);
}

const src = [
  '#include "shapes.mxy"', // 0
  "// comment with if and \\(x)", // 1
  "enum Color { Red, Green, Blue(int shade) }", // 2
  "ref struct Node { string name; weak Node parent; }", // 3
  "Result<int> half(int x) { return x % 2 == 0 ? Ok(x / 2) : Err(\"odd\"); }", // 4
  'auto s = "total \\(f(items.len, 2) + 3) of %d\\n";', // 5
  "for i, x in 0..10 { defer cleanup(); }", // 6
  "match c { Blue(shade) => print(shade), _ => print(0) }", // 7
  "map[string, int] m = {\"a\": 1}; double d = 0x1F + 1.5e3;", // 8
  "Color c = Color::Blue(2);", // 9
  "auto sq = (int v) => v * v;", // 10
  "/* block", // 11
  "   still comment if */ int after;", // 12
  "@type FILE;", // 13
  'test "adds" {', // 14
  "int test = test2(test);", // 15
  "  Some(Point{ .x = 0 }) | None if ok => go(),", // 16
  "actor Counter {", // 17
  "parallel for i in 0..n { f = spawn { g(); }; }", // 18
  "int actor = parallel + spawn;", // 19
];

has(src, 0, "include", "keyword.control.directive");
has(src, 0, '"shapes.mxy"', "string.quoted.other");
has(src, 1, "// comment with if and \\(x)", "comment.line");
has(src, 2, "enum", "storage.type");
has(src, 2, "Color", "entity.name.type");
has(src, 3, "ref", "storage.modifier");
has(src, 3, "Node", "entity.name.type");
has(src, 3, "weak", "storage.modifier");
has(src, 4, "Result", "support.type");
has(src, 4, "half", "entity.name.function");
has(src, 4, "return", "keyword.control");
has(src, 4, "Ok", "support.function.constructor");
has(src, 4, "Err", "support.function.constructor");
not(src, 4, "int", "support.type");
// interpolation: code inside \( ) is highlighted as code, nested parens close properly
has(src, 5, "\\(", "punctuation.section.interpolation.begin");
has(src, 5, "items.", "meta.interpolation");
has(src, 5, "f", "entity.name.function");
has(src, 5, "len", "variable.other.member");
has(src, 5, " of ", "string.quoted.double");
has(src, 5, "%d", "constant.character.format");
has(src, 5, "\\n", "constant.character.escape");
has(src, 6, "in", "keyword.control");
has(src, 6, "defer", "keyword.control");
has(src, 6, "..", "keyword.operator.range");
has(src, 7, "match", "keyword.control");
has(src, 7, "=>", "keyword.operator.arrow");
has(src, 7, "print", "support.function.builtin");
has(src, 8, "map", "support.type");
has(src, 8, "0x1F", "constant.numeric.hex");
has(src, 8, "1.5e3", "constant.numeric.float");
has(src, 9, "Color", "entity.name.type");
has(src, 9, "::", "punctuation.accessor");
has(src, 9, "Blue", "entity.name.function");
has(src, 10, "int", "storage.type.builtin");
has(src, 11, " block", "comment.block");
has(src, 12, "   still comment if ", "comment.block");
not(src, 12, "int", "comment");
has(src, 12, "int", "storage.type.builtin");
has(src, 13, "type", "storage.type.annotation");
has(src, 14, "test", "keyword.other.test");
has(src, 14, "adds", "string.quoted.double");
not(src, 15, "test", "keyword");
has(src, 16, "if", "keyword.control");
has(src, 17, "actor", "storage.type.actor");
has(src, 17, "Counter", "entity.name.type");
has(src, 18, "parallel", "keyword.control.parallel");
has(src, 18, "spawn", "keyword.control.spawn");
not(src, 19, "actor", "storage.type.actor");
not(src, 19, "parallel", "keyword");
has(src, 16, "=>", "keyword.operator.arrow");
not(src, 16, "Point", "comment");

console.log(`${checks - failures}/${checks} grammar checks passed`);
process.exit(failures ? 1 : 0);
