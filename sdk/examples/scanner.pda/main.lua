-- Scanner: reading codes with the camera (pda.h revision 68). Scan Barcode reads a product
-- barcode (EAN-13, UPC-A, EAN-8), Scan Code a QR code; what was read is listed, newest first.
-- Without a camera the buttons say so.
local app = {}

local BARCODE, CODE, LIST, SAID = 1, 2, 3, 4
local read = {}

local NAMES = {ean13 = "EAN-13", ean8 = "EAN-8", qr = "QR"}

local function show()
  local rows = {}
  for i, r in ipairs(read) do
    rows[i] = r.text:sub(1, 40) .. "\t" .. NAMES[r.kind]
  end
  pda.items(LIST, rows)
end

function app.start()
  pda.title("Scanner")
  pda.button{id = BARCODE, x = 4, y = 20, text = "Scan Barcode"}
  pda.button{id = CODE, x = 110, y = 20, text = "Scan Code"}
  pda.list{id = LIST, x = 0, y = 44, w = 240, h = 172, style = "columns"}
  pda.label{id = SAID, x = 4, y = 222, w = 232, text = "Read a barcode or a QR code."}
end

-- ANCHOR: scan
function app.control(id)
  if id ~= BARCODE and id ~= CODE then
    return
  end
  local text, kind = pda.scan_code(id == BARCODE and "Scan Barcode" or "Scan Code",
                                   id == BARCODE and "product" or "qr")
  if not text then
    -- kind says why: "cancelled", "no camera" or "no memory"
    pda.set(SAID, kind == "no camera" and "There is no camera here." or "Nothing read.")
    return
  end
  table.insert(read, 1, {text = text, kind = kind})
  show()
  pda.set(SAID, NAMES[kind] .. ": " .. text:sub(1, 30))
end
-- ANCHOR_END: scan

return app
