// Install: the commands the README documents, and an honest note about which
// features the release has.

import { github, version } from "../config.ts"
import { panel } from "./panel.ts"

const release = `# macOS and Linux: the release binary
curl -fsSL ${github}/releases/latest/download/install.sh \\
  | sh

# Homebrew
brew tap wess/moxy https://github.com/wess/moxy
brew install moxy`

const source = `git clone --recursive ${github}.git
cd moxy
make           # needs only cc and make
make test
make install   # or PREFIX=~/.local`

const first = `moxy run hello.mxy    # build and run
moxy hello.mxy        # print the C
moxy new app          # a project
cd app && moxy test`

export const install = (): string => `<section class="install" id="install" aria-labelledby="install-title">
<div class="wrap">
<h2 id="install-title">Install</h2>
<div class="install-grid">
${panel({ label: `Release ${version}`, lang: "sh", code: release, cls: "src" })}
${panel({ label: "From source (main)", lang: "sh", code: source, cls: "src" })}
${panel({ label: "Then", lang: "sh", code: first, cls: "src" })}
</div>
<p class="note">This site documents the <code>main</code> branch. <code>moxy fix</code>, gates, generics, methods, interfaces, async functions and actors are on <code>main</code> and not in ${version} yet; build from source to use them. Debian, Fedora and Arch packages are attached to each <a href="${github}/releases">release</a>, and the <a href="/docs/overview.html#install">README</a> also covers asdf and Windows.</p>
</div>
</section>`
