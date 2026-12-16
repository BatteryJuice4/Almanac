-- Invitation: the text-view markup of pda.h revision 43: {i|...} italic and blocks
-- starting {c| centred line by line, with the older marks beside them.
local app = {}

local VIEW = 1

-- ANCHOR: page
local PAGE = table.concat({
    "# {c|You Are Invited}",
    "",
    "{c|{i|to a picnic by the river}}\\",
    "Saturday the 9th of January\\",
    "at noon",
    "",
    "---",
    "",
    "Bring a blanket and {i|something to share}. If it rains we meet in the " ..
        "{i|old boathouse} instead; **{i|bold italic}** works too.",
    "",
    "{c|{r|{i|Please reply by Thursday.}}}",
}, "\n")
-- ANCHOR_END: page

function app.start()
    pda.title("Invitation")
    if (pda.API_REVISION or 0) < 43 then
        pda.label{id = 2, x = 4, y = 30, w = 232, text = "Needs system revision 43."}
        return
    end
    local s = pda.screen()
    pda.textview{id = VIEW, x = 0, y = 18, w = s.width, h = s.height - 18, text = PAGE,
                 anchor = "fill"}
    pda.draw_controls()
end

return app
