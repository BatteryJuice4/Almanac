-- Tiles: slide the numbered tiles into order, 1 at the top left and the gap at the
-- bottom right. Tap a tile in the same row or column as the gap to slide it (and any
-- between) into the gap, or use the arrow buttons. A traditional puzzle; this version is
-- an SDK example: controls, drawing, menus, keys and files.
--
-- Files (the app's own folder): game.txt (the board in play), best.txt (fewest moves for
-- each size).

local ID_NEW, ID_SMALL, ID_BIG, ID_MOVES, ID_BEST = 1, 2, 3, 4, 5
local MENU_NEW, MENU_ABOUT = 10, 11

local AREA = {x = 30, y = 22, size = 180}   -- the board, square
local size = 4                               -- 3 or 4 tiles a side
local board = {}                             -- board[i] = tile number, 0 = the gap
local moves = 0
local best = {}                              -- best[3], best[4]: fewest moves, or nil
local solved = false

local function index(r, c) return r * size + c + 1 end   -- r, c from 0

local function gap()
  for i = 1, size * size do
    if board[i] == 0 then return (i - 1) // size, (i - 1) % size end
  end
end

local function is_solved()
  for i = 1, size * size - 1 do
    if board[i] ~= i then return false end
  end
  return true
end

-- ---- Saving --------------------------------------------------------------------------

local function save()
  pda.write("game.txt", size .. " " .. moves .. " " .. table.concat(board, ","))
  pda.write("best.txt", (best[3] or 0) .. " " .. (best[4] or 0))
end

local function load()
  local b3, b4 = (pda.read("best.txt") or ""):match("^(%d+) (%d+)")
  best[3] = tonumber(b3 or "0") ~= 0 and tonumber(b3) or nil
  best[4] = tonumber(b4 or "0") ~= 0 and tonumber(b4) or nil
  local s, m, list = (pda.read("game.txt") or ""):match("^(%d) (%d+) ([%d,]+)$")
  s = tonumber(s)
  if s ~= 3 and s ~= 4 then return false end
  local b = {}
  for n in list:gmatch("%d+") do b[#b + 1] = tonumber(n) end
  if #b ~= s * s then return false end
  size, moves, board = s, tonumber(m), b
  solved = is_solved()
  return true
end

-- ---- Drawing -------------------------------------------------------------------------

local function tile_rect(r, c)
  local step = AREA.size // size
  return AREA.x + c * step, AREA.y + r * step, step - 3
end

local function draw_tile(r, c)
  local x, y, w = tile_rect(r, c)
  pda.fill_rect(x, y, w + 3, w + 3, pda.BG)
  local n = board[index(r, c)]
  if n == 0 then return end
  local face = pda.color_mode() and (n % 2 == 0 and pda.BLUE or pda.GREEN) or pda.TEXT
  if solved then face = pda.ACCENT end
  pda.fill_round_rect(x, y, w, w, 4, face)
  local s = tostring(n)
  local tw, th = pda.text_width(s, "large"), pda.font_height("large")
  pda.text(x + (w - tw) // 2, y + (w - th) // 2, s, "large", pda.WHITE)
end

local function draw_board()
  pda.fill_rect(AREA.x - 4, AREA.y - 4, AREA.size + 6, AREA.size + 6, pda.BG)
  pda.rect(AREA.x - 4, AREA.y - 4, AREA.size + 6, AREA.size + 6, pda.FRAME)
  for r = 0, size - 1 do
    for c = 0, size - 1 do draw_tile(r, c) end
  end
  -- ANCHOR: key_spots
  if pda.key_spots then -- a device with keys and no pen: the arrows go from tile to tile
    local all = AREA.size // size * size
    pda.key_spots{{AREA.x - 2, AREA.y - 2, all, all, cols = size, rows = size}}
  end
  -- ANCHOR_END: key_spots
end

local function show_counts()
  pda.set(ID_MOVES, "Moves: " .. moves)
  pda.set(ID_BEST, best[size] and ("Best: " .. best[size]) or "Best: -")
end

-- ---- Play ----------------------------------------------------------------------------

local function new_game(s)
  size = s or size
  board = {}
  for i = 1, size * size - 1 do board[i] = i end
  board[size * size] = 0
  -- Shuffle with random legal slides, so the puzzle can always be solved.
  math.randomseed(pda.now(), pda.millis())
  local gr, gc = size - 1, size - 1
  local last
  for _ = 1, size * size * 20 do
    local opts = {}
    for _, d in ipairs({{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) do
      local r, c = gr + d[1], gc + d[2]
      if r >= 0 and c >= 0 and r < size and c < size and index(r, c) ~= last then
        opts[#opts + 1] = {r, c}
      end
    end
    local p = opts[math.random(#opts)]
    last = index(gr, gc)
    board[last], board[index(p[1], p[2])] = board[index(p[1], p[2])], 0
    gr, gc = p[1], p[2]
  end
  moves, solved = 0, is_solved()
  pda.set(ID_SMALL, size == 3)
  pda.set(ID_BIG, size == 4)
  show_counts()
  draw_board()
end

local function check_solved()
  if not is_solved() then return end
  solved = true
  draw_board()
  local msg = "Solved in " .. moves .. " moves."
  if not best[size] or moves < best[size] then
    best[size] = moves
    msg = msg .. " That is your best yet."
  end
  show_counts()
  save()
  if pda.alert("Tiles", msg, "New Game|OK") == 1 then new_game() end
end

-- Slides the tile at r, c (and those between it and the gap) into the gap.
local function slide(r, c)
  if solved then return end
  local gr, gc = gap()
  if (r ~= gr and c ~= gc) or (r == gr and c == gc) then return end
  local dr = r == gr and 0 or (r > gr and 1 or -1)
  local dc = c == gc and 0 or (c > gc and 1 or -1)
  while gr ~= r or gc ~= c do
    local nr, nc = gr + dr, gc + dc
    board[index(gr, gc)], board[index(nr, nc)] = board[index(nr, nc)], 0
    draw_tile(gr, gc)
    draw_tile(nr, nc)
    gr, gc = nr, nc
  end
  moves = moves + 1
  show_counts()
  check_solved()
end

-- ---- The app -------------------------------------------------------------------------

local app = {}

function app.start()
  pda.title("Tiles")
  pda.push{id = ID_SMALL, x = 4, y = 220, w = 30, text = "3x3", group = 1}
  pda.push{id = ID_BIG, x = 33, y = 220, w = 30, text = "4x4", group = 1}
  pda.button{id = ID_NEW, x = 70, y = 220, w = 40, text = "New"}
  pda.label{id = ID_MOVES, x = 116, y = 214, w = 120, text = "", align = "right",
            font = "small"}
  pda.label{id = ID_BEST, x = 116, y = 226, w = 120, text = "", align = "right",
            font = "small"}
  pda.menu{
    {"Game", {MENU_NEW, "New Game", "N"}},
    {"Options", {MENU_ABOUT, "About Tiles"}},
  }
  if load() then
    pda.set(ID_SMALL, size == 3)
    pda.set(ID_BIG, size == 4)
    show_counts()
  else
    new_game(4)
  end
end

function app.draw()
  draw_board()
end

function app.pen_down(x, y)
  local step = AREA.size // size
  if x < AREA.x or y < AREA.y or x >= AREA.x + step * size or y >= AREA.y + step * size then
    return
  end
  slide((y - AREA.y) // step, (x - AREA.x) // step)
end

-- Arrow buttons move a tile into the gap: "up" slides the tile below the gap up, etc.
function app.key(name)
  local gr, gc = gap()
  local d = ({up = {1, 0}, down = {-1, 0}, left = {0, 1}, right = {0, -1}})[name]
  if d then
    local r, c = gr + d[1], gc + d[2]
    if r >= 0 and c >= 0 and r < size and c < size then slide(r, c) end
  end
end

function app.control(id, value)
  if id == ID_NEW then
    new_game()
  elseif (id == ID_SMALL or id == ID_BIG) and value then
    new_game(id == ID_SMALL and 3 or 4)
  end
end

function app.menu(id)
  if id == MENU_NEW then
    new_game()
  elseif id == MENU_ABOUT then
    pda.alert("About Tiles", "Slide the tiles into order: 1 at the top left, the gap at "
              .. "the bottom right. An example app for the Almanac SDK.")
  end
end

function app.stop()
  save()
end

return app
