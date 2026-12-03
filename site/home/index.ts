// The home page: the pitch, then the evidence, in the order a C programmer
// asks: what is it, what does it replace, can I adopt it, what does memory
// cost, how fast is it, how do I get it.

import type { Assets } from "../assets/index.ts"
import { shell } from "../layout/index.ts"
import { write } from "../util/write.ts"
import { adopt } from "./adopt.ts"
import { factStrip } from "./facts.ts"
import { hero } from "./hero.ts"
import { install } from "./install.ts"
import { memory } from "./memory.ts"
import { speed } from "./speed.ts"
import { tour } from "./tour.ts"

export const buildHome = (a: Assets): void =>
  write(
    "/index.html",
    shell(a, {
      path: "/",
      title: "Giving C Super Powers",
      description: "Moxy is C11 with strings, lists, maps, match, Result, closures and automatic memory management. It compiles to readable C, one file at a time.",
      section: "home",
      bodyClass: "home",
      main: [hero(), factStrip(), tour(), adopt(), memory(), speed(), install()].join("\n"),
    }),
  )
