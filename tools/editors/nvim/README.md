# Moxy for Neovim

Filetype detection, a Vim syntax file (no Tree-sitter needed) and `moxylsp` setup for `.mxy` files.

- `ftdetect/` sets the filetype for `*.mxy` and `*.mxys`; `ftplugin/` sets comments and indentation.
- `syntax/moxy.vim` highlights C plus Moxy keywords, `Result` / `Ok` / `Err`, `Type::Variant`, `=>`, and string interpolation. Code inside `\(...)` is highlighted as code.
- `lua/moxy` registers the language server with Neovim's built-in client (0.11+) or with nvim-lspconfig on older versions, and turns on inlay hints for `auto`.

## Install

Build the compiler and the server and put them on your `PATH` (see the main README):

```sh
make
make -C tools/moxylsp
cp build/moxy tools/moxylsp/moxylsp ~/.local/bin/
```

Then add this directory to your runtime path. With lazy.nvim:

```lua
{
  dir = "/path/to/moxy/tools/editors/nvim",
  ft = "moxy",
  config = function()
    require("moxy").setup()
  end,
}
```

With a native package:

```sh
mkdir -p ~/.local/share/nvim/site/pack/moxy/start
ln -s /path/to/moxy/tools/editors/nvim ~/.local/share/nvim/site/pack/moxy/start/moxy
```

```lua
-- init.lua
require("moxy").setup()
```

## Options

```lua
require("moxy").setup({
  cmd = { "moxylsp" },                     -- the server
  compiler = "moxy",                       -- the compiler it runs (MOXY_PATH)
  root_markers = { "moxy.yaml", ".git" },
  inlay_hints = true,
  server = {                               -- passed to vim.lsp.config / lspconfig
    on_attach = function(client, bufnr) end,
  },
})
```

Keys you probably want, if you don't have them already: `vim.lsp.buf.definition`, `vim.lsp.buf.references`, `vim.lsp.buf.rename`, `vim.lsp.buf.format`, `vim.lsp.buf.code_action` (quick fixes for the compiler's `help:` suggestions).

## Test

```sh
nvim --headless -u NONE -l test/run.lua
```
