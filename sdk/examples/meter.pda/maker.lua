-- maker.lua: the Maker module's two chips (docs/maker.md), driven over its I2C with
-- pda.i2c() (pda.h revision 7). A small driver an app can copy: no waiting, no globals.
--
--   ADS1115 (TI SBAS444)  4-input 16-bit ADC. start(ch, range) begins a single-shot
--                         conversion; result() reads it once it is done.
--   TCA9534 (TI SCPS197)  8 I/O pins. pins_in(), pins_set(dir, out).
--
-- The module's ID data (pda.module_data()) gives the chips' addresses, each input's
-- scale (a divider on the module) and its label.

local M = {}

M.VENDOR, M.PRODUCT = 0x0001, 0x0009

-- The ADS1115's full-scale ranges, volts at the pin, by PGA setting.
M.RANGES = {6.144, 4.096, 2.048, 1.024, 0.512, 0.256}

local ads, tca = 0x49, 0x20
local scale = {1, 1, 1, 1}
local labels = {"A0", "A1", "A2", "A3"}

local function u32(s, i)
  local a, b, c, d = s:byte(i, i + 3)
  return a | b << 8 | c << 16 | d << 24
end

-- ANCHOR: find
-- True when the plugged-in module is a Maker module; reads its ID data.
function M.find()
  local m = pda.module and pda.module()
  if not m or m.vendor ~= M.VENDOR or m.product ~= M.PRODUCT then
    return false
  end
  local d = pda.module_data()
  if d and #d >= 52 and d:byte(1) == 1 then -- layout 1
    ads, tca = d:byte(2), d:byte(3)
    for ch = 1, 4 do
      local k = u32(d, 5 + 4 * (ch - 1))
      scale[ch] = (k == 0 and 1000 or k) / 1000
      local name = d:sub(21 + 8 * (ch - 1), 28 + 8 * (ch - 1)):gsub("%z.*", "")
      labels[ch] = name ~= "" and name or ("A" .. (ch - 1))
    end
  end
  return true
end
-- ANCHOR_END: find

function M.label(ch) return labels[ch] end
function M.scale(ch) return scale[ch] end

-- ANCHOR: adc
-- Starts a single-shot conversion of input ch (1..4) against ground on range r (an index
-- into M.RANGES), 860 samples/s. True if the chip took it.
function M.start(ch, r)
  local mux = 4 + (ch - 1)               -- AINx against GND
  local cfg = 0x8000 | mux << 12 | (r - 1) << 9 | 0x0100 | 7 << 5 | 3
  return pda.i2c(ads, string.char(1, cfg >> 8, cfg & 0xFF)) ~= nil
end

-- The finished conversion as volts at the pin and the raw code; nil while it is still
-- converting or if the chip does not answer.
function M.result(r)
  local c = pda.i2c(ads, "\1", 2)
  if not c or c:byte(1) & 0x80 == 0 then -- OS = 0: still converting
    return nil
  end
  local v = pda.i2c(ads, "\0", 2)
  if not v then return nil end
  local code = v:byte(1) << 8 | v:byte(2)
  if code >= 0x8000 then code = code - 0x10000 end
  return code * M.RANGES[r] / 32768, code
end
-- ANCHOR_END: adc

-- The eight pins' levels as a number (bit n = pin n), or nil. Reading also lets go of
-- the chip's interrupt line.
function M.pins_in()
  local v = pda.i2c(tca, "\0", 1)
  return v and v:byte(1)
end

-- Directions (bit set = input) and output levels.
function M.pins_set(dir, out)
  return pda.i2c(tca, string.char(1, out)) ~= nil and pda.i2c(tca, string.char(3, dir)) ~= nil
end

return M
