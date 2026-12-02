// The order and grouping of the docs sidebar. A page that isn't listed here
// still gets built; it lands in "More" so nothing is silently dropped.

export type Group = { title: string; pages: string[] }

export const groups: Group[] = [
  { title: "Start", pages: ["README.md", "docs/tutorial/start.md", "docs/guide/adoption.md", "docs/port.md"] },
  {
    title: "Reference",
    pages: ["docs/book/reference.md", "docs/book/memory.md", "docs/errors.md", "docs/grammar.ebnf", "docs/benchmarks.md"],
  },
  { title: "Internals", pages: ["docs/book/architecture.md", "docs/api/index.md"] },
  { title: "Design", pages: ["docs/design/language.md", "docs/design/memory.md", "docs/design/packages.md"] },
  {
    title: "Project",
    pages: [
      "docs/changes.md",
      "docs/stability.md",
      "ROADMAP.md",
      "CONTRIBUTING.md",
      "docs/starter.md",
      "docs/proposals/README.md",
      "docs/proposals/template.md",
    ],
  },
]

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
  "docs/design/memory.md": "Memory model design",
  "docs/design/packages.md": "Package index design",
  "CONTRIBUTING.md": "Contributing",
  "docs/starter.md": "Starter tasks",
  "docs/proposals/README.md": "Change process",
  "docs/proposals/template.md": "Proposal template",
  "docs/stability.md": "Stability and 1.0",
  "ROADMAP.md": "Roadmap",
  "docs/changes.md": "Changelog",
}

// one line each for the docs landing page
export const blurbs: Record<string, string> = {
  "README.md": "What Moxy is, install, a tour of the language, projects, testing and tooling.",
  "docs/tutorial/start.md": "Learn Moxy step by step, from hello world to a project with tests.",
  "docs/guide/adoption.md": "Add Moxy to a Make, CMake or Meson build, one file at a time.",
  "docs/port.md": "A real C library moved to Moxy: what compiled, what got shorter, where it was worse.",
  "docs/book/reference.md": "Every feature in detail.",
  "docs/book/memory.md": "The ownership model, its rules, and how it compares to other languages.",
  "docs/errors.md": "Every diagnostic code, with a program that triggers it and the fix.",
  "docs/grammar.ebnf": "The formal syntax.",
  "docs/benchmarks.md": "C, Moxy, Rust and Zig on the same five programs.",
  "docs/book/architecture.md": "How the compiler works.",
  "docs/api/index.md": "The compiler's source layout, for contributors.",
  "docs/changes.md": "What changed between releases.",
  "docs/stability.md": "What the 1.0 compatibility promise will cover.",
}

// pages with their own section of the site instead of a place under /docs/
export const moved: Record<string, string> = {
  "docs/benchmarks.md": "benchmarks/index.html",
  "docs/changes.md": "changelog/index.html",
}
