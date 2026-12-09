-- Crypt Test (tests/ui/crypto.txt): pda.h revision 21's cryptography from Lua. Opens a
-- box sealed on a PC (Python's cryptography package), seals and opens its own, and shows
-- that a changed byte, a wrong key or other associated data are refused. The results go
-- on the screen and into result.txt for the script's filehas.
local app = {}

local PC_KEY = "a3578d7c341bee3e32a0aca10aa8b842dea32df30882820c782655cae8617735"
local PC_BOX = "000102030405060708090a0b47c50103e262e15bfae69253d5b071e1796159fa829415e4008be905a5b8"

local function report()
  local out = {}
  local function add(s) out[#out + 1] = s end
  add(pda.API_REVISION >= 21 and "revision 21 or later" or "revision " .. pda.API_REVISION)
  add("sha256(abc) " .. pda.hex(pda.sha256("abc")):sub(1, 16))
  add("hmac " .. pda.hex(pda.hmac("key", "The quick brown fox jumps over the lazy dog")):sub(1, 16))
  local key = pda.pbkdf2("hunter2", "almanac-salt-16b", 1000)
  add("pbkdf2 " .. (pda.hex(key) == PC_KEY and "matches PC" or "DIFFERS"))
  local text, err = pda.decrypt(key, pda.unhex(PC_BOX), "v1")
  add("PC box: " .. tostring(text or err))
  local mine = pda.encrypt(key, "Sealed here", "v1")
  add(string.format("sealed %d bytes", #mine))
  add("opened: " .. tostring(pda.decrypt(key, mine, "v1")))
  local again = pda.encrypt(key, "Sealed here", "v1")
  add("new IV each time: " .. tostring(again:sub(1, 12) ~= mine:sub(1, 12)))
  local bad = mine:sub(1, 15) .. string.char(mine:byte(16) ~ 1) .. mine:sub(17)
  add("changed byte: " .. select(2, pda.decrypt(key, bad, "v1")))
  local other = pda.pbkdf2("hunter3", "almanac-salt-16b", 1000)
  add("wrong key: " .. select(2, pda.decrypt(other, mine, "v1")))
  add("other aad: " .. select(2, pda.decrypt(key, mine, "v2")))
  add("short: " .. select(2, pda.decrypt(key, "abc")))
  add("random " .. #pda.random_bytes(16) .. " bytes, differ: " ..
      tostring(pda.random_bytes(16) ~= pda.random_bytes(16)))
  add("unhex(zz): " .. tostring(pda.unhex("zz")))
  add("bad key: " .. (select(2, pcall(pda.encrypt, "short", "x")) or ""):match("a key is 32 bytes") or "?")
  return table.concat(out, "\n")
end

function app.start()
  pda.title("Crypt Test")
  local text = report()
  pda.field{id = 1, x = 2, y = 18, w = 236, h = 220, style = "view", max = 2000, text = text,
            font = "small"}
  pda.write("result.txt", text .. "\n")
end

return app
