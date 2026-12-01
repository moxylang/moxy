// The order and grouping of the sidebar. A page that isn't listed here still
// gets built; it lands in "More" so nothing is silently dropped.

export type Group = { title: string; pages: string[] };

export const groups: Group[] = [
  { title: "Start", pages: ["README.md", "docs/tutorial/start.md", "docs/guide/adoption.md", "docs/port.md"] },
  { title: "Reference", pages: ["docs/book/reference.md", "docs/book/memory.md", "docs/benchmarks.md", "docs/errors.md", "docs/grammar.ebnf"] },
  { title: "Internals", pages: ["docs/book/architecture.md", "docs/api/index.md"] },
  { title: "Design", pages: ["docs/design/language.md", "docs/design/memory.md"] },
  {
    title: "Project",
    pages: [
      "CONTRIBUTING.md",
      "docs/starter.md",
      "docs/proposals/README.md",
      "docs/proposals/template.md",
      "docs/stability.md",
      "ROADMAP.md",
      "docs/changes.md",
    ],
  },
];

export const labels: Record<string, string> = {
  "README.md": "Overview",
  "docs/tutorial/start.md": "Tutorial",
  "docs/guide/adoption.md": "Adopting Moxy in C projects",
  "docs/port.md": "Porting cJSON",
  "docs/book/reference.md": "Language reference",
  "docs/book/memory.md": "Memory management",
  "docs/benchmarks.md": "Benchmarks",
  "docs/errors.md": "Diagnostics",
  "docs/grammar.ebnf": "Grammar",
  "docs/book/architecture.md": "Architecture",
  "docs/api/index.md": "Compiler internals",
  "docs/design/language.md": "Language additions",
  "docs/design/memory.md": "Memory model",
  "CONTRIBUTING.md": "Contributing",
  "docs/starter.md": "Starter tasks",
  "docs/proposals/README.md": "Change process",
  "docs/proposals/template.md": "Proposal template",
  "docs/stability.md": "Stability and 1.0",
  "ROADMAP.md": "Roadmap",
  "docs/changes.md": "Changes",
};
