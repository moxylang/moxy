-- headless checks: nvim --headless -u NONE -l test/run.lua
local root = vim.fn.fnamemodify(debug.getinfo(1, "S").source:sub(2), ":p:h:h")
vim.opt.runtimepath:prepend(root)
vim.cmd("filetype plugin on | syntax on")

local failures = 0
local function check(cond, what)
  if not cond then
    failures = failures + 1
    print("FAIL " .. what)
  end
end

-- filetype detection
vim.cmd("runtime! ftdetect/*.lua")
vim.cmd("edit /tmp/moxytest.mxy")
vim.cmd("filetype detect")
check(vim.bo.filetype == "moxy", "filetype detected as moxy, got " .. vim.bo.filetype)
check(vim.bo.commentstring == "// %s", "commentstring")

-- syntax groups
vim.api.nvim_buf_set_lines(0, 0, -1, false, {
  '#include "a.mxy"',
  "enum Color { Red, Blue(int shade) }",
  'auto s = "x \\(f(1, 2) + 3) y %d";',
  "match c { Blue(v) => print(v) }",
  "// note",
  'test "adds" {',
  "int test = 1;",
  "  Some(Point{ .x = 0 }) | None if ok => go(),",
  "actor Counter {",
  "parallel for i in 0..n { f = spawn { g(); }; }",
  "int actor = parallel + spawn;",
})
vim.cmd("syntax sync fromstart")
local function group(line, col)
  return vim.fn.synIDattr(vim.fn.synID(line, col, 1), "name")
end
check(group(1, 3) == "moxyInclude" or group(1, 3) == "moxyIncludeFile", "include directive " .. group(1, 3))
check(group(2, 1) == "moxyStructure", "enum keyword " .. group(2, 1))
check(group(2, 6) == "moxyTypeName", "enum name " .. group(2, 6))
check(group(3, 15) == "moxyFunction", "call inside interpolation " .. group(3, 15))
check(group(3, 27) == "moxyString", "string continues after interpolation " .. group(3, 27))
check(group(4, 1) == "moxyKeyword", "match keyword " .. group(4, 1))
check(group(4, 19) == "moxyOperator", "arrow " .. group(4, 19))
check(group(5, 4) == "moxyComment", "comment " .. group(5, 4))
check(group(6, 1) == "moxyKeyword", "test block keyword " .. group(6, 1))
check(group(6, 7) == "moxyString", "test block name " .. group(6, 7))
check(group(7, 5) ~= "moxyKeyword", "a variable named test " .. group(7, 5))
check(group(8, 32) == "moxyKeyword" or group(8, 32) == "moxyConditional", "guard keyword " .. group(8, 32))
check(group(8, 38) == "moxyOperator", "arrow after a guard " .. group(8, 38))
check(group(9, 1) == "moxyStructure", "actor keyword " .. group(9, 1))
check(group(9, 7) == "moxyTypeName", "actor name " .. group(9, 7))
check(group(10, 1) == "moxyKeyword", "parallel keyword " .. group(10, 1))
check(group(10, 30) == "moxyKeyword", "spawn keyword " .. group(10, 30))
check(group(11, 5) ~= "moxyStructure" and group(11, 5) ~= "moxyKeyword", "a variable named actor " .. group(11, 5))
check(group(11, 14) ~= "moxyKeyword", "a variable named parallel " .. group(11, 14))
check(group(11, 25) ~= "moxyKeyword", "a variable named spawn " .. group(11, 25))

-- setup builds a server config
local server = require("moxy").config({ compiler = "/opt/moxy" })
check(server.cmd[1] == "moxylsp", "server command")
check(server.cmd_env.MOXY_PATH == "/opt/moxy", "compiler passed via MOXY_PATH")
check(server.filetypes[1] == "moxy", "server filetypes")

print(failures == 0 and "nvim checks passed" or (failures .. " nvim checks failed"))
vim.cmd(failures == 0 and "qa!" or "cq!")
