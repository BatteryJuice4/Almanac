-- A QR code of bytes with zeros in them (pda.h revision 70, pda_ctl_set_qr_bytes): laid out
-- like a Matrix verification code. tests/ui/qrbytes.txt reads it back.
local app = {}
local CODE, INFO = 1, 2

local function payload()
  local keys = {}
  for i = 0, 63 do
    keys[#keys + 1] = string.char((i * 7) % 256) -- zeros among them
  end
  local id = "$req"
  return "MATRIX" .. string.pack(">BBI2", 2, 0, #id) .. id .. table.concat(keys)
      .. string.rep("\0", 16)
end

function app.start()
  pda.title("QR Bytes")
  pda.qr{id = CODE, x = 30, y = 30, w = 180, h = 170, text = "placeholder"}
  pda.label{id = INFO, x = 4, y = 210, w = 232, text = "", align = "center"}
  pda.set(CODE, payload()) -- the binary code replaces the text one
  local p = payload()
  pda.set(INFO, string.format("%d bytes, %d modules", #p, pda.get(CODE)))
  pda.draw_controls()
end

return app
