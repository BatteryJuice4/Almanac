-- Crash Test: misbehaves on purpose so tests can check that the OS survives.
-- Each button breaks the app a different way.
local app = {}

local tests = {
  {"Error",     function() error("boom") end},
  {"Nil call",  function() local t = nil; t.x() end},
  {"Loop",      function() while true do end end},
  {"Memory",    function() local t = {} for i = 1, 1e9 do t[i] = string.rep("x", 1000) .. i end end},
  {"Recursion", function() local function f() return 1 + f() end f() end},
  {"Bytecode",  function() assert(load(string.dump or "\27Lua", "x", "b"))() end},
}

function app.start()
  pda.title("Crash Test")
  for i, t in ipairs(tests) do
    pda.button{id = i, x = 8 + ((i - 1) % 2) * 116, y = 30 + ((i - 1) // 2) * 26,
               w = 108, text = t[1]}
  end
end

function app.control(id)
  tests[id][2]()
end

return app
