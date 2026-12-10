-- Fetch: the network for card apps (pda.h revision 29). Type an address and tap Go: web
-- pages come with pda.fetch, Gemini capsules over a connection (pda.connect, trusting
-- the capsule's certificate on first use). Links in Gemini pages can be followed; Post
-- sends a small form to show request bodies. The manifest says "net": true, and the
-- first request asks the user whether Fetch may go online.
local app = {}

local URL, GO, POST, BACK, VIEW = 1, 2, 3, 4, 5
local M_COOKIES, M_ABOUT, M_SAVE = 1, 2, 3

local history = {}
local current = ""
local shown = "" -- the text view's text, for Save for Reader
local gemini -- the Gemini page being received: {id, url, data}

local function show(text)
  shown = text
  pda.set(VIEW, text)
  pda.show(BACK, #history > 0)
  pda.draw_controls()
end

-- Plain text in the text view: its marks shown as they are, each line its own.
local function plain(body)
  local out = {}
  for line in (body .. "\n"):gmatch("(.-)\r?\n") do
    line = line:gsub("([\\%*%[%]])", "\\%1"):gsub("^([#>%-%d])", "\\%1")
    out[#out + 1] = line
  end
  return table.concat(out, "\n\n")
end

-- ANCHOR: fetched
function app.fetched(id, a)
  if a.error then
    show("# Not loaded\nThe request failed: **" .. a.error .. "**.")
    return
  end
  current = a.url
  pda.set(URL, a.url)
  show("**" .. a.status .. "** " .. (a.type ~= "" and a.type or "no type") .. ", " ..
       #a.body .. " bytes\n\n" .. plain(a.body))
end
-- ANCHOR_END: fetched

-- A link in a Gemini page, against the page it is on.
local function resolve(base, link)
  if link:find("^%a[%w+.-]*://") then return link end
  local root = base:match("^(%a+://[^/]+)")
  if link:sub(1, 1) == "/" then return root .. link end
  return base:gsub("[^/]*$", "") .. link
end

-- Gemtext to the text view's light Markdown: link lines become links.
local function gemtext(base, body)
  local out = {}
  for line in (body .. "\n"):gmatch("(.-)\r?\n") do
    local target, label = line:match("^=>%s*(%S+)%s*(.*)$")
    if target then
      out[#out + 1] = "- [" .. (label ~= "" and label or target) .. "](" ..
                      resolve(base, target) .. ")"
    else
      out[#out + 1] = line
    end
  end
  return table.concat(out, "\n")
end

-- ANCHOR: connect
local function open_gemini(url)
  local host, port = url:match("^gemini://([^/:]+):?(%d*)")
  if not host then return show("# Not loaded\nThat is not a Gemini address.") end
  local id, why = pda.connect(host, tonumber(port) or 1965, {tofu = true})
  if not id then return show("# Not loaded\n**" .. why .. "**") end
  gemini = {id = id, url = url, data = {}}
end

function app.net(id, what, err)
  if not gemini or id ~= gemini.id then return end
  if what == "open" and not err then
    pda.send(id, gemini.url .. "\r\n") -- a Gemini request is just the address
  elseif what == "data" then
    gemini.data[#gemini.data + 1] = pda.receive(id)
  elseif err or what == "closed" then
    local text = table.concat(gemini.data)
    pda.disconnect(id)
    local g = gemini
    gemini = nil
    if err then
      return show("# Not loaded\nThe capsule could not be reached: **" .. err .. "**.")
    end
    local status, meta, body = text:match("^(%d%d) ?([^\r\n]*)\r?\n(.*)$")
    if status == "20" then
      current = g.url
      show(meta:find("^text/gemini") and gemtext(g.url, body) or body)
    else
      show("# Not loaded\nThe capsule answered **" .. (status or "?") .. "** " ..
           (meta or ""))
    end
  end
end
-- ANCHOR_END: connect

local function go(url, remember)
  if remember and current ~= "" then history[#history + 1] = current end
  pda.set(URL, url)
  show("Loading...")
  if url:find("^gemini://") then
    open_gemini(url)
    return
  end
  -- ANCHOR: fetch
  local id, why = pda.fetch(url)
  if not id then show("# Not loaded\n**" .. why .. "**") end
  -- ANCHOR_END: fetch
end

function app.start()
  pda.title("Fetch")
  local s = pda.screen()
  pda.menu{{"Page", {M_SAVE, "Save for Reader"}},
           {"Options", {M_COOKIES, "Forget Cookies"}, {M_ABOUT, "About Fetch"}}}
  pda.field{id = URL, x = 2, y = 18, w = s.width - 36, text = "https://", max = 300,
            anchor = "top_fill"}
  pda.button{id = GO, x = s.width - 30, y = 17, text = "Go", anchor = "right"}
  pda.textview{id = VIEW, x = 0, y = 34, w = s.width, h = s.height - 56,
               text = "Type a web (https://) or Gemini (gemini://) address and tap Go.",
               anchor = "fill"}
  pda.button{id = BACK, x = 4, y = s.height - 18, text = "Back", anchor = "bottom"}
  pda.button{id = POST, x = 50, y = s.height - 18, text = "Post", anchor = "bottom"}
  pda.show(BACK, false)
  pda.draw_controls()
end

function app.control(id, value)
  if id == GO then
    go(pda.get(URL), true)
  elseif id == VIEW then -- a link
    go(value, true)
  elseif id == BACK and #history > 0 then
    go(table.remove(history), false)
  elseif id == POST then
    -- ANCHOR: post
    local id2, why = pda.fetch{url = pda.get(URL), method = "POST",
                               headers = {["Content-Type"] = "application/x-www-form-urlencoded"},
                               body = "name=Almanac&kind=pda"}
    -- ANCHOR_END: post
    if not id2 then show("# Not sent\n**" .. why .. "**") end
  end
end

function app.menu(id)
  if id == M_SAVE then
    if current == "" then return pda.status("Nothing to save yet") end
    -- ANCHOR: save
    local name, why = pda.save_document("book", current:gsub("^%a+://", ""),
                                        "# " .. current .. "\n\n" .. shown)
    pda.status(name and ("Saved as " .. name) or ("Not saved: " .. why))
    -- ANCHOR_END: save
  elseif id == M_COOKIES then
    pda.clear_cookies()
    pda.status("Cookies forgotten")
  elseif id == M_ABOUT then
    pda.alert("About Fetch", "An example of the network for card apps: web pages and " ..
              "Gemini capsules.")
  end
end

return app
