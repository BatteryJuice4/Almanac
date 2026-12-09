-- Birds: a two-sided screen (pda.h revision 27), a list of garden birds and the one
-- chosen. On a screen 320 pixels wide or more both sides show at once; on the 240-pixel
-- screen one at a time, with Back over the details. An SDK example.

local app = {}

local ID_SPLIT, ID_LIST, ID_NAME, ID_LATIN, ID_TEXT, ID_SEEN = 1, 2, 3, 4, 5, 6

local BIRDS = {
  {"Robin", "Erithacus rubecula",
   "A small, round bird with an **orange-red breast**. Sings through the winter, often " ..
   "at dusk, and follows gardeners for worms."},
  {"Wren", "Troglodytes troglodytes",
   "Tiny and brown, with a **cocked tail**. Its song is astonishingly loud for its size."},
  {"Blackbird", "Turdus merula",
   "The male is all black with a **yellow bill**; the female is brown. Turns over leaves " ..
   "on lawns."},
  {"Song thrush", "Turdus philomelos",
   "Brown above, **spotted below**. Repeats each phrase two or three times, and breaks " ..
   "snail shells on a favourite stone."},
  {"Blue tit", "Cyanistes caeruleus",
   "Blue cap, yellow breast. Hangs **upside down** from feeders and twigs."},
  {"Great tit", "Parus major",
   "Larger than the blue tit, with a **black stripe** down its yellow breast. Calls " ..
   "\"teacher, teacher\"."},
  {"Chaffinch", "Fringilla coelebs",
   "Pink-breasted male with **white wing bars**; feeds on the ground under tables."},
  {"Goldfinch", "Carduelis carduelis",
   "A **red face** and gold wing bars. Comes for thistle and teasel seed."},
  {"Starling", "Sturnus vulgaris",
   "Glossy, speckled, a **fine mimic**. Flocks wheel together over reed beds at dusk."},
  {"Magpie", "Pica pica",
   "Black and white with a **long tail**; bold, noisy, and curious about shiny things."},
}

local seen = {}
local shown = 1

local function show(i)
  shown = i
  local b = BIRDS[i]
  pda.set(ID_NAME, b[1])
  pda.set(ID_LATIN, b[2])
  pda.set(ID_TEXT, b[3])
  pda.set(ID_SEEN, seen[i] == true)
end

function app.start()
  pda.title("Birds")
  -- ANCHOR: split
  pda.split{id = ID_SPLIT, y = 18}  -- the app area under the title
  local w1, h1 = pda.side_size(ID_SPLIT, 1)
  local w2, h2 = pda.side_size(ID_SPLIT, 2)
  local names = {}
  for i, b in ipairs(BIRDS) do names[i] = b[1] end
  pda.list{id = ID_LIST, split = ID_SPLIT, side = 1, x = 2, y = 2, w = w1 - 4, h = h1 - 4,
           items = names}
  pda.label{id = ID_NAME, split = ID_SPLIT, side = 2, x = 4, y = 2, w = w2 - 8,
            font = "large", text = ""}
  pda.label{id = ID_LATIN, split = ID_SPLIT, side = 2, x = 4, y = 26, w = w2 - 8,
            font = "small", text = ""}
  pda.textview{id = ID_TEXT, split = ID_SPLIT, side = 2, x = 4, y = 40, w = w2 - 8,
               h = h2 - 64, text = ""}
  pda.checkbox{id = ID_SEEN, split = ID_SPLIT, side = 2, x = 4, y = h2 - 20,
               text = "Seen this year"}
  -- ANCHOR_END: split
  show(1)
  if pda.get(ID_SPLIT) == 3 then -- side by side: the first bird is chosen
    pda.set(ID_LIST, 1)
  end
  pda.draw_controls()
end

function app.control(id, value)
  -- ANCHOR: choose
  if id == ID_LIST then
    show(value)
    if pda.get(ID_SPLIT) ~= 3 then -- one side at a time: go to the details
      pda.set(ID_SPLIT, 2)
    end
    pda.draw_controls()
  -- ANCHOR_END: choose
  elseif id == ID_SEEN then
    seen[shown] = value
  elseif id == ID_SPLIT then -- Back: the list again (already drawn)
    pda.set(ID_LIST, shown)
    pda.draw_controls()
  end
end

return app
