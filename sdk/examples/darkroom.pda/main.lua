-- Darkroom: a picture decoded to shades of grey, changed by the app and drawn by it
-- (pda.h revision 47): pda.picture_size, pda.decode_picture and pda.gray.
local app = {}

local NORMAL, NEGATIVE, POSTER, INFO = 1, 2, 3, 4
local W, H, original, shown -- the decoded picture, and what is drawn

-- ANCHOR: decode
local function load()
  local w, h, bytes = pda.decode_picture("pkg:images/hills.png", 224, 150)
  if not w then
    pda.set(INFO, "Can't read the picture: " .. h .. ".")
    return
  end
  W, H, original, shown = w, h, bytes, bytes
  local iw, ih = pda.picture_size("pkg:images/hills.png")
  pda.set(INFO, string.format("%d x %d, shown at %d x %d", iw, ih, w, h))
end
-- ANCHOR_END: decode

-- Every grey through a function, a row at a time.
local function remap(f)
  local map = {}
  for v = 0, 255 do
    map[v] = string.char(f(v))
  end
  local rows = {}
  for y = 0, H - 1 do
    local row = {original:byte(y * W + 1, y * W + W)}
    for x = 1, W do
      row[x] = map[row[x]]
    end
    rows[#rows + 1] = table.concat(row)
  end
  return table.concat(rows)
end

-- ANCHOR: draw
function app.draw()
  if shown then
    pda.gray(8, 28, W, H, shown)
  end
end
-- ANCHOR_END: draw

function app.start()
  pda.title("Darkroom")
  pda.push {id = NORMAL, x = 8, y = 186, w = 70, text = "Print", group = 1, on = true,
            style = "segment"}
  pda.push {id = NEGATIVE, x = 77, y = 186, w = 70, text = "Negative", group = 1, style = "segment"}
  pda.push {id = POSTER, x = 146, y = 186, w = 70, text = "Poster", group = 1, style = "segment"}
  pda.label {id = INFO, x = 8, y = 210, w = 224, text = ""}
  load()
end

function app.control(id)
  if not original then
    return
  end
  if id == NORMAL then
    shown = original
  elseif id == NEGATIVE then
    shown = remap(function(v) return 255 - v end)
  elseif id == POSTER then
    shown = remap(function(v) return (v // 64) * 85 end)
  end
  app.draw()
end

return app
