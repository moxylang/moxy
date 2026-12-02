// One line of facts and the links that exist. No columns to fill.

import { github, version } from "../config.ts"

export const footer = (): string => `<footer class="foot">
<div class="wrap">
<p>Moxy ${version}. MIT licensed. This site is built from the repository's <code>docs/</code>.</p>
<p class="links"><a href="${github}">Source</a><a href="${github}/releases">Releases</a><a href="${github}/issues">Issues</a><a href="${github}/blob/main/LICENSE">License</a></p>
</div>
</footer>`
