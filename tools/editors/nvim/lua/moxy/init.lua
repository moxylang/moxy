-- Moxy for Neovim: filetype, syntax and moxylsp setup.
local M = {}

local defaults = {
  -- the language server and the compiler it shells out to
  cmd = { "moxylsp" },
  compiler = "moxy",
  root_markers = { "moxy.yaml", ".git" },
  inlay_hints = true,
  -- passed through to lspconfig / vim.lsp.config (on_attach, capabilities, ...)
  server = {},
}

local function root_dir(markers)
  return function(bufnr, on_dir)
    local name = vim.api.nvim_buf_get_name(bufnr)
    local root = vim.fs.root(name, markers) or vim.fs.dirname(name)
    if on_dir then
      on_dir(root)
    end
    return root
  end
end

function M.config(opts)
  opts = vim.tbl_deep_extend("force", defaults, opts or {})
  local server = vim.tbl_deep_extend("force", {
    cmd = opts.cmd,
    cmd_env = { MOXY_PATH = opts.compiler },
    filetypes = { "moxy" },
    single_file_support = true,
  }, opts.server)

  local user_attach = server.on_attach
  server.on_attach = function(client, bufnr)
    if opts.inlay_hints and client.server_capabilities.inlayHintProvider and vim.lsp.inlay_hint then
      vim.lsp.inlay_hint.enable(true, { bufnr = bufnr })
    end
    if user_attach then
      user_attach(client, bufnr)
    end
  end
  return server, opts
end

function M.setup(opts)
  local server, o = M.config(opts)

  -- Neovim 0.11+: the built-in client
  if vim.lsp and vim.lsp.config and vim.lsp.enable then
    server.root_dir = server.root_dir or root_dir(o.root_markers)
    vim.lsp.config("moxylsp", server)
    vim.lsp.enable("moxylsp")
    return
  end

  -- older Neovim: nvim-lspconfig
  local ok, lspconfig = pcall(require, "lspconfig")
  if not ok then
    vim.notify("moxy: needs Neovim 0.11+ or nvim-lspconfig", vim.log.levels.WARN)
    return
  end
  local configs = require("lspconfig.configs")
  local util = require("lspconfig.util")
  if not configs.moxylsp then
    configs.moxylsp = {
      default_config = {
        cmd = server.cmd,
        cmd_env = server.cmd_env,
        filetypes = server.filetypes,
        root_dir = util.root_pattern(unpack(o.root_markers)),
        single_file_support = true,
      },
      docs = { description = "moxylsp, the Moxy language server (https://github.com/moxylang/moxy)" },
    }
  end
  lspconfig.moxylsp.setup(server)
end

return M
