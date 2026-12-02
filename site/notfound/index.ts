// 404.html, written as a compiler diagnostic, because that is how Moxy tells
// you something is missing. client/site.ts fills in the path.

import type { Assets } from "../assets/index.ts"
import { shell } from "../layout/index.ts"
import { write } from "../util/write.ts"

const main = `<div class="wrap notfound">
<h1 class="visually-hidden">Page not found</h1>
<figure class="panel out">
<figcaption class="panel-head"><span class="label path">moxy.codes</span><span class="label">exit 404</span></figcaption>
<pre><code><span class="err">error</span>: no page at this address
  --&gt; <span data-path>this URL</span>
   |
   = help: try one of these instead</code></pre>
</figure>
<ul class="notfound-links">
<li><a href="/">The home page</a></li>
<li><a href="/docs/">Documentation</a></li>
<li><a href="/docs/book/reference.html">Language reference</a></li>
<li><a href="/playground/">Playground</a></li>
</ul>
</div>`

export const buildNotFound = (a: Assets): void =>
  write("404.html", shell(a, { path: "/404.html", title: "Page not found", description: "There is no page at this address.", main }))
