-- Order: a form to fill in from a keyboard (pda.h revision 28). Tab and Shift+Tab move
-- the focus from control to control in the order they are made below; Enter or Space
-- works the one with the focus; the arrows choose in the list, change the size and the
-- strength. Everything works with the pen as before. An SDK example.

local app = {}

local ID_NAME_L, ID_NAME, ID_S, ID_M, ID_L, ID_OAT, ID_COUNT_L, ID_COUNT = 1, 2, 3, 4, 5, 6, 7, 8
local ID_DRINK, ID_STRONG_L, ID_STRONG, ID_ORDER, ID_CLEAR, ID_SAID = 9, 10, 11, 12, 13, 14

local DRINKS = {"Tea", "Coffee", "Hot chocolate", "Chai", "Mint tea"}

local function said(text)
  pda.set(ID_SAID, text)
end

function app.start()
  pda.title("Order")
  -- ANCHOR: form
  -- The focus goes through the controls in the order they are made.
  pda.label{id = ID_NAME_L, x = 4, y = 22, text = "Name:", font = "bold"}
  pda.field{id = ID_NAME, x = 60, y = 22, w = 170, max = 30, style = "boxed",
            words = false} -- a name: no word suggestions
  pda.push{id = ID_S, x = 60, y = 44, w = 30, text = "S", group = 1}
  pda.push{id = ID_M, x = 91, y = 44, w = 30, text = "M", group = 1, on = true}
  pda.push{id = ID_L, x = 122, y = 44, w = 30, text = "L", group = 1}
  pda.checkbox{id = ID_OAT, x = 160, y = 45, text = "Oat milk"}
  pda.list{id = ID_DRINK, x = 60, y = 68, w = 170, h = 70, items = DRINKS}
  pda.label{id = ID_COUNT_L, x = 4, y = 146, text = "How many:"}
  pda.stepper{id = ID_COUNT, x = 80, y = 144, w = 50, min = 1, max = 9, value = 1}
  pda.label{id = ID_STRONG_L, x = 4, y = 170, text = "Strength:"}
  pda.slider{id = ID_STRONG, x = 80, y = 170, w = 150, min = 1, max = 5, value = 3,
             style = "ticks"}
  pda.button{id = ID_ORDER, x = 4, y = 196, text = "Order", style = "default"}
  pda.button{id = ID_CLEAR, x = 60, y = 196, text = "Clear"}
  -- ANCHOR_END: form
  pda.label{id = ID_SAID, x = 4, y = 222, w = 232, text = "", font = "small"}
  pda.focus(ID_NAME)
  pda.draw_controls()
end

local function size()
  return pda.get(ID_S) and "small" or pda.get(ID_L) and "large" or "medium"
end

function app.control(id, value)
  if id == ID_DRINK then
    said("Chose " .. DRINKS[value] .. ".")
  elseif id == ID_OAT then
    said(value and "With oat milk." or "No oat milk.")
  elseif id == ID_COUNT then
    said(value .. " wanted.")
  elseif id == ID_STRONG then
    said("Strength " .. value .. ".")
  elseif id == ID_S or id == ID_M or id == ID_L then
    said("Size " .. size() .. ".")
  elseif id == ID_ORDER then
    local d = pda.get(ID_DRINK)
    local name = pda.get(ID_NAME)
    said(string.format("%d %s %s for %s.", pda.get(ID_COUNT), size(),
                       d and DRINKS[d] or "drink", name ~= "" and name or "you"))
  elseif id == ID_CLEAR then
    pda.set(ID_NAME, "")
    pda.set(ID_DRINK, nil)
    pda.focus(ID_NAME)
    said("Cleared.")
    pda.draw_controls()
  end
end

return app
