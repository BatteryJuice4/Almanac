-- Key Test (tests/ui/appkey.txt): pda.app_key (pda.h revision 64). Writes its key, seals a
-- text the first time and opens it each time after. keytwo.pda is the same file.
local app = {}

function app.start()
  pda.title("Key Test")
  local key, err = pda.app_key()
  local out = {key and pda.hex(key) or err}
  out[#out + 1] = "same twice: " .. tostring(key == pda.app_key())
  local box = pda.read("box.bin")
  if box then
    out[#out + 1] = "box: " .. (pda.decrypt(key, box) or "shut")
  else
    pda.write("box.bin", pda.encrypt(key, "a token"))
    out[#out + 1] = "sealed"
  end
  pda.write("result.txt", table.concat(out, "\n") .. "\n")
end

return app
