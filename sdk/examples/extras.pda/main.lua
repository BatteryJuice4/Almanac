-- Extras: the styles of pda.h revision 13, on three tabs, all made at once (an app may
-- have 256 controls since revision 12). An SDK example: list icons, a button popup, a
-- field that suggests, segmented and bottom tabs, inline, page and wheel steppers, a
-- meter, a busy bar, heart and dot ratings, labels cut short, a text view, an arrow
-- scroll bar and the number dialog.

local app = {}

local ID_TABS, ID_SAID = 1, 2
-- Choose tab
local ID_INBOX, ID_SORT_L, ID_SORT, ID_TOWN_L, ID_TOWN, ID_VIEW = 10, 11, 12, 13, 14, 15
-- Numbers tab
local ID_COPIES_L, ID_COPIES, ID_PAGE_L, ID_PAGE, ID_MINUTE, ID_METER, ID_LEVEL = 20, 21, 22, 23, 24, 25, 26
local ID_BUSY, ID_STEP, ID_LOVE, ID_DOTS = 27, 28, 29, 30
-- Text tab
local ID_PATH, ID_WRAP, ID_READ, ID_ITEM, ID_ARROWS, ID_NUMBER = 40, 41, 42, 43, 44, 45

local INBOX = {
  "mail\tInbox\t12", "flag\tFlagged\t3", "note\tDrafts\t1", "folder\tArchive\t240",
  "trash\tBin\t0",
}
local SORT = {"By name", "By date", "By size"}
local TOWNS = {
  "Aberdeen", "Abingdon", "Bath", "Bristol", "Cambridge", "Canterbury", "Durham", "Exeter",
  "Oxford", "York",
}
local VIEWS = {"Day", "Week", "Month"}
local STORY = "The hedgerow runs the length of the lane, hawthorn and hazel woven " ..
  "together over many years. In spring it fills with blossom; by autumn there are " ..
  "sloes, hips and haws, and the birds come for them all winter.\n\nA hedge like " ..
  "this is laid every few years: the stems are cut almost through, bent over and " ..
  "woven between stakes, so that it grows thick from the bottom again. Tap the " ..
  "arrows or drag the bar to read on."

local st = {busy = 0, copies = 2, item = 3}

local function said(text)
  pda.set(ID_SAID, text)
end

local function on(tab, spec)
  spec.tabs, spec.tab = ID_TABS, tab
  return spec
end

function app.start()
  pda.title("Extras")
  -- ANCHOR: tabs
  pda.tabs{id = ID_TABS, x = 4, y = 19, w = 232, h = 17, items = {"Choose", "Numbers", "Text"},
           style = "segment"}
  -- ANCHOR_END: tabs

  -- Choose: icons in a list, a button popup, a field that suggests, tabs underneath.
  -- ANCHOR: choose
  pda.list(on(1, {id = ID_INBOX, x = 4, y = 40, w = 232, h = 92, items = INBOX,
                  style = "icons columns"}))
  pda.label(on(1, {id = ID_SORT_L, x = 8, y = 141, text = "Sort:"}))
  pda.popup(on(1, {id = ID_SORT, x = 60, y = 138, w = 110, h = 18, items = SORT, sel = 2,
                   style = "button"}))
  pda.label(on(1, {id = ID_TOWN_L, x = 8, y = 165, text = "Town:"}))
  pda.field(on(1, {id = ID_TOWN, x = 60, y = 162, w = 172, h = 18, max = 30, items = TOWNS,
                   style = "suggest"}))
  pda.tabs(on(1, {id = ID_VIEW, x = 4, y = 192, w = 232, h = 18, items = VIEWS,
                  style = "bottom"}))
  -- ANCHOR_END: choose

  -- Numbers: three steppers, a meter a slider drives, a busy bar, two ratings.
  -- ANCHOR: numbers
  pda.label(on(2, {id = ID_COPIES_L, x = 8, y = 45, text = "Copies:"}))
  pda.stepper(on(2, {id = ID_COPIES, x = 64, y = 42, w = 90, h = 20, min = 1, max = 9,
                     value = st.copies, style = "inline"}))
  pda.label(on(2, {id = ID_PAGE_L, x = 8, y = 71, text = "Page:"}))
  pda.stepper(on(2, {id = ID_PAGE, x = 64, y = 68, w = 110, h = 20, min = 1, max = 5,
                     value = 2, style = "pages"}))
  pda.stepper(on(2, {id = ID_MINUTE, x = 186, y = 40, w = 46, h = 54, min = 0, max = 59,
                     value = 30, step = 5, style = "wheel"}))
  pda.progress(on(2, {id = ID_METER, x = 8, y = 98, w = 22, h = 90, value = 70,
                      style = "meter"}))
  pda.slider(on(2, {id = ID_LEVEL, x = 40, y = 104, w = 120, value = 70, step = 5}))
  pda.progress(on(2, {id = ID_BUSY, x = 40, y = 130, w = 120, h = 12, value = 0,
                      style = "busy"}))
  pda.button(on(2, {id = ID_STEP, x = 168, y = 126, w = 64, h = 20, text = "Work"}))
  pda.slider(on(2, {id = ID_LOVE, x = 40, y = 152, w = 120, h = 18, min = 0, max = 5,
                    value = 3, style = "hearts"}))
  pda.slider(on(2, {id = ID_DOTS, x = 40, y = 176, w = 120, h = 14, min = 0, max = 5,
                    value = 2, style = "dots"}))
  -- ANCHOR_END: numbers

  -- Text: labels cut short, a text view with its own bar, an arrow bar, a number dialog.
  -- ANCHOR: text
  pda.label(on(3, {id = ID_PATH, x = 8, y = 38, w = 224,
                   text = "/sd/PDA/books/A Long Book About Laying Hedges.txt", style = "middle"}))
  pda.label(on(3, {id = ID_WRAP, x = 8, y = 55, w = 150, h = 32, style = "wrap",
                   text = "A wrapped label with more to say than fits ends in three dots."}))
  pda.field(on(3, {id = ID_READ, x = 8, y = 88, w = 224, h = 82, max = 600, text = STORY,
                   style = "view"}))
  pda.label(on(3, {id = ID_ITEM, x = 8, y = 182, text = "Item 3 of 10"}))
  pda.scrollbar(on(3, {id = ID_ARROWS, x = 96, y = 176, w = 12, h = 26, min = 1, max = 10,
                       value = st.item, style = "arrows"}))
  pda.button(on(3, {id = ID_NUMBER, x = 132, y = 180, w = 100, h = 20, text = "Copies..."}))
  -- ANCHOR_END: text

  pda.label{id = ID_SAID, x = 4, y = 218, w = 232, h = 18, text = "Tap a control.", style = "reversed"}
end

function app.control(id, value)
  if id == ID_INBOX then said("Open " .. INBOX[value]:match("\t(.-)\t") .. ".")
  elseif id == ID_SORT then said("Sorted " .. SORT[value]:lower() .. ".")
  elseif id == ID_TOWN then said("Town: " .. pda.get(ID_TOWN))
  elseif id == ID_VIEW then said(VIEWS[value] .. " view.")
  elseif id == ID_COPIES then
    st.copies = value
    said(value .. (value == 1 and " copy." or " copies."))
  elseif id == ID_PAGE then said("Page " .. value .. " of 5.")
  elseif id == ID_MINUTE then said(string.format("At :%02d.", value))
  elseif id == ID_LEVEL then pda.set(ID_METER, value)
  elseif id == ID_STEP then
    -- ANCHOR: busy
    st.busy = st.busy + 1
    pda.set(ID_BUSY, st.busy) -- each new value moves the stripes on a step
    -- ANCHOR_END: busy
    said("Worked " .. st.busy .. (st.busy == 1 and " step." or " steps."))
  elseif id == ID_LOVE then said("Loved " .. value .. " of 5.")
  elseif id == ID_DOTS then said("Dots: " .. value .. " of 5.")
  elseif id == ID_ARROWS then
    st.item = value
    pda.set(ID_ITEM, "Item " .. value .. " of 10")
  elseif id == ID_NUMBER then
    -- ANCHOR: number
    local n = pda.prompt_number("Copies", "How many:", st.copies, 1, 99)
    -- ANCHOR_END: number
    if n then
      st.copies = math.min(n, 9)
      pda.set(ID_COPIES, st.copies)
      said(n .. (n == 1 and " copy." or " copies."))
    else
      said("Cancelled.")
    end
  end
end

return app
