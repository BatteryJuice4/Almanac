-- scene.lua: scenes for a game or any app (docs/games.md). Copy this file into the package beside
-- main.lua (Almanac Studio's game starters have it already). A scene is a file scenes/<name>.lua
-- that returns a table with any of the app's callbacks (draw, frame, key, pen_down, menu, ...) plus
--   enter(...)  when the scene starts, with what scene.go was given
--   leave(to)   before the next one starts, with its name
-- The app's main.lua:
--   local scene = require("scene")
--   return scene.app{first = "title"}      -- or a table of the app's own callbacks, used first
-- and in a scene:
--   scene.go("play", {level = 2})          -- the next scene; its draw runs at once
--   scene.back()                           -- the scene before, entered again with what it had
--   scene.data                             -- a table every scene shares (scores, settings ...)
-- A scene is loaded once (require) and kept: its file-level locals live on between visits.
-- Changing scene stops frames and takes the controls away: the next scene's enter sets its own.
-- As in any app, draw runs after the controls are drawn: a scene with controls clears around them.
--
-- Part of the Almanac SDK: an app may copy it whatever the app's licence (EXCEPTIONS.md).
local scene = {data = {}}

local current, current_name, current_args
local history = {} -- {name, args} of the scenes gone through, for back()
local base = {}    -- the app's own callbacks

local function load(name)
  local ok, s = pcall(require, "scenes." .. name)
  if not ok then
    error("scene '" .. name .. "': " .. tostring(s), 3)
  end
  if type(s) ~= "table" then
    error("scenes/" .. name .. ".lua must return a table", 3)
  end
  return s
end

local function switch(name, args, remember)
  local s = load(name)
  if current and current.leave then
    current.leave(name)
  end
  if remember and current_name then
    history[#history + 1] = {current_name, current_args}
  end
  current, current_name, current_args = s, name, args
  pda.frames(0) -- a scene that wants frames asks again in enter
  pda.clear_controls() -- and makes its own controls there (the menus stay)
  if s.enter then
    s.enter(table.unpack(args, 1, args.n))
  end
  if current == s then -- as the OS redraws: the controls, then the scene's drawing
    pda.draw_controls()
    if s.draw then
      s.draw()
    end
  end
end

-- The next scene; anything after the name goes to its enter.
function scene.go(name, ...)
  switch(name, table.pack(...), true)
end

-- The scene before this one (false when there is none).
function scene.back()
  local last = table.remove(history)
  if not last then
    return false
  end
  switch(last[1], last[2], false)
  return true
end

-- The name of the scene running now.
function scene.name()
  return current_name
end

-- Forget the scenes gone through (scene.back then has nothing to go back to).
function scene.forget()
  history = {}
end

-- The app's table: its own callbacks first, then the scene's. `own.first` names the first scene
-- (default "title"), entered after own.start if there is one.
function scene.app(own)
  base = own or {}
  local app = {}
  app.start = function(...)
    if base.start then
      base.start(...)
    end
    if not current then
      -- Almanac Studio's Run from Scene puts scene_start.lua (return "<name>") into the copy it
      -- installs on the simulated device, never into the package
      local ok, chosen = pcall(require, "scene_start")
      scene.go(ok and type(chosen) == "string" and chosen or base.first or "title")
    end
  end
  app.stop = function(...)
    if current and current.leave then
      current.leave(nil)
    end
    if base.stop then
      base.stop(...)
    end
  end
  return setmetatable(app, {
    __index = function(_, name)
      local f = base[name]
      if f ~= nil then
        return f
      end
      return current and current[name]
    end,
  })
end

return scene
