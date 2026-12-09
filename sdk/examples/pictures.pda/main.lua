-- Pictures: a picture view (pda.h revision 24) showing the pictures in this package,
-- fitted or zoomed with its own buttons, dragged with the pen.
local app = {}

local PIC, WHICH, INFO = 1, 2, 3
local FILES = {"pkg:images/hills.png", "pkg:images/still_life.jpg"}

local function info()
  local file = FILES[pda.get(WHICH)]
  local w, h = pda.picture_size(file)
  local zoom = pda.get(PIC)
  pda.set(INFO, string.format("%d x %d, %s", w, h, zoom == 0 and "fitted" or zoom .. " %"))
end

local function show(n)
  -- ANCHOR: load
  if not pda.set(PIC, FILES[n]) then
    pda.status("This picture cannot be shown")
  end
  -- ANCHOR_END: load
  info()
end

function app.start()
  pda.title("Pictures")
  -- ANCHOR: picture
  pda.picture{id = PIC, x = 0, y = 18, w = 240, h = 198, style = "frame"}
  -- ANCHOR_END: picture
  pda.popup{id = WHICH, x = 4, y = 222, w = 100, items = {"Hills", "Still life"}, value = 1}
  pda.label{id = INFO, x = 108, y = 224, w = 128, text = "", font = "small", align = "right"}
  pda.draw_controls()
  show(1)
end

function app.control(id, value)
  if id == WHICH then
    show(value)
  elseif id == PIC then -- a zoom button: value is the new zoom (0 = fitted)
    info()
  end
end

return app
