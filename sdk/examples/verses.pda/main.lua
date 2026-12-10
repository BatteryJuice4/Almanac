-- Verses: the text-view markup of pda.h revision 35: indented lines whose wrapped lines
-- hang (poetry), line breaks inside a paragraph, small raised verse numbers, the
-- emphasis colour and three marks. A tap on a verse number marks the verse, in turn
-- with each of the three marks and none.
local app = {}

local VIEW = 1

-- ANCHOR: page
-- Psalm 23 and Matthew 5:3-5 (King James Version, public domain).
local VERSES = {
    {": ", "The LORD is my shepherd; I shall not want."},
    {":: ", "He maketh me to lie down in green pastures: he leadeth me beside the still waters."},
    {": ", "He restoreth my soul: he leadeth me in the paths of righteousness for his name's sake."},
}
local SAYING = {
    "Blessed are the poor in spirit: for theirs is the kingdom of heaven.",
    "Blessed are they that mourn: for they shall be comforted.",
    "Blessed are the meek: for they shall inherit the earth.",
}
-- ANCHOR_END: page

local marks = {0, 0, 0, 0, 0, 0}

local function verse(n, text)
    local num = "[{s|" .. n .. "}](v" .. n .. ") "
    if marks[n] > 0 then
        return num .. "{" .. marks[n] .. "|" .. text .. "}"
    end
    return num .. text
end

local function page()
    local t = {"## Psalm 23", ""}
    for i, v in ipairs(VERSES) do
        t[#t + 1] = v[1] .. verse(i, v[2])
    end
    t[#t + 1] = ""
    t[#t + 1] = "## Matthew 5"
    t[#t + 1] = ""
    t[#t + 1] = "And he opened his mouth, and taught them, saying,\\"
    for i, s in ipairs(SAYING) do
        local n = i + 3
        local text = marks[n] > 0 and ("{" .. marks[n] .. "|{r|" .. s .. "}}") or ("{r|" .. s .. "}")
        t[#t + 1] = "[{s|" .. n .. "}](v" .. n .. ") " .. text .. (i < #SAYING and "\\" or "")
    end
    t[#t + 1] = ""
    t[#t + 1] = "Tap a verse number to mark it. Braces in plain text are escaped: \\{like this\\}."
    return table.concat(t, "\n")
end

function app.start()
    pda.title("Verses")
    if (pda.API_REVISION or 0) < 35 then
        pda.label{id = 2, x = 4, y = 30, w = 232, text = "Needs system revision 35."}
        return
    end
    local s = pda.screen()
    pda.textview{id = VIEW, x = 0, y = 18, w = s.width, h = s.height - 18, text = page(),
                 anchor = "fill"}
    pda.draw_controls()
end

function app.control(id, value)
    local n = type(value) == "string" and tonumber(value:match("^v(%d+)$"))
    if id == VIEW and n then
        local top = pda.get(VIEW)
        marks[n] = (marks[n] + 1) % 4
        pda.set(VIEW, page())
        pda.set(VIEW, top)
        pda.draw_controls()
    end
end

return app
