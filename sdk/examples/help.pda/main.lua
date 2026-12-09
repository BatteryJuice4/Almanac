-- Help Pages: a styled text view (pda.h revision 22) showing pages of light Markdown
-- that link to each other, with Back and the system's find bar (Options > Find).
local app = {}

local VIEW, BACK, HOME = 1, 2, 3
local M_FIND, M_ABOUT = 1, 2

-- ANCHOR: pages
local PAGES = {
  home = [[
# Help Pages
This is a **styled text view**. Tap a link to follow it, drag the text to scroll, and use
Options > Find to look for a word.
## Topics
- [Writing text](writing)
- [The silkscreen buttons](buttons)
- [Keeping the battery going](battery)
---
> Links can go anywhere the app likes: here they name other pages.]],
  writing = [[
# Writing text
Write letters in the box under the screen, one stroke each.
1. Letters go on the left half of the box.
2. Numbers go on the right half.
3. A dot before a stroke makes a capital.

Tap **Keyboard** in the Edit menu for keys instead. Back to [the start](home).]],
  buttons = [[
# The silkscreen buttons
- **Home** shows the apps.
- **Menu** opens the menus of the app you are in.
- **Calc** opens the calculator; **Find** looks through your notes and contacts.
Holding a button does nothing more; a tap is enough. See also [Writing text](writing).]],
  battery = [[
# Keeping the battery going
The screen keeps its picture without power, so the device sleeps between taps. A charge
lasts **weeks**, not hours.
## Saving more
- Turn Wi-Fi and Bluetooth off when you are not using them.
- Keep the front light low.
- Set Auto-off to one minute.
## When it runs low
A battery warning shows at 10%. Your notes are safe: they are on the card, not in memory.
Back to [the start](home).]],
}
-- ANCHOR_END: pages

local history = {}
local page = "home"

local function show(name)
  page = name
  pda.set(VIEW, PAGES[name])
  pda.show(BACK, #history > 0)
  pda.draw_controls()
end

function app.start()
  pda.title("Help Pages")
  local s = pda.screen()
  pda.menu{{"Options", {M_FIND, "Find...", "F"}, {M_ABOUT, "About Help Pages"}}}
  -- ANCHOR: textview
  pda.textview{id = VIEW, x = 0, y = 18, w = s.width, h = s.height - 40,
               text = PAGES.home, anchor = "fill"}
  -- ANCHOR_END: textview
  pda.button{id = BACK, x = 4, y = s.height - 18, text = "Back", anchor = "bottom"}
  pda.button{id = HOME, x = 50, y = s.height - 18, text = "Start", anchor = "bottom"}
  pda.show(BACK, false)
  pda.draw_controls()
end

-- ANCHOR: links
function app.control(id, value)
  if id == VIEW and PAGES[value] then -- a link: value is its target
    history[#history + 1] = page
    show(value)
  elseif id == BACK and #history > 0 then
    show(table.remove(history))
  elseif id == HOME then
    history = {}
    show("home")
  end
end
-- ANCHOR_END: links

function app.menu(id)
  if id == M_FIND then
    pda.find_bar(VIEW)
  elseif id == M_ABOUT then
    pda.alert("About Help Pages", "An example of styled text views, links and the find bar.")
  end
end

return app
