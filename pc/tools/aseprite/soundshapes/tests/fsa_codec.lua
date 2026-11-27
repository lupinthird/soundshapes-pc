package.path = (... and (...):match("^(.*[/\\])") or "") .. "../?.lua;" .. package.path
local codec = dofile((... and (...):match("^(.*[/\\])") or "") .. "../fsa.lua")

local function put16(n)
  return string.char(n % 256, math.floor(n / 256) % 256)
end

local function put32(n)
  return string.char(n % 256, math.floor(n / 256) % 256,
                     math.floor(n / 65536) % 256, math.floor(n / 16777216) % 256)
end

local function rle(data)
  local out = {}
  local i = 1
  while i <= #data do
    local value, run = data:byte(i), 1
    while i + run <= #data and data:byte(i + run) == value do run = run + 1 end
    while run >= 255 do
      local n = math.min(math.floor(run / 255), 255)
      out[#out + 1] = string.char(value, 255, n)
      run = run - 255 * n
    end
    if run > 0 then out[#out + 1] = string.char(value, run) end
    i = i + (data:byte(i) == value and 1 or 1)
    while i <= #data and data:byte(i) == value do i = i + 1 end
  end
  return table.concat(out)
end

local function bci(width, height, pixels, compressed, name)
  local body = compressed and rle(pixels) or pixels
  local blob = "BCI " .. put16(width) .. put16(height) .. put32(#pixels) ..
               put32(compressed and 1 or 0) .. body
  local entry = put32(0) .. put32(#blob) .. put32(0) .. name .. string.rep("\0", 116 - #name)
  return entry, blob
end

local firstPixels = string.char(0x10, 0x21, 0x32, 0x43, 0x54, 0x65)
local secondPixels = string.rep(string.char(0x77), 300)
local e1, b1 = bci(3, 2, firstPixels, false, "raw0000.bci")
local e2, b2 = bci(10, 30, secondPixels, true, "rle0000.bci")
local header = string.char(0xa7, 0xf5, 0xbf, 0) .. put32(0x00800001) .. put32(2) .. string.rep("\0", 52)
local dir = put32(0) .. put32(#b1) .. e1:sub(9) ..
            put32(#b1) .. put32(#b2) .. e2:sub(9)
local source = header .. dir .. b1 .. b2 .. "TAIL"
local lone = codec.parse(b1)
assert(lone.loneBci and codec.encode(lone, {firstPixels}) == b1)
local parsed = codec.parse(source)
assert(#parsed.frames == 2)
assert(parsed.frames[1].pixels == firstPixels)
assert(parsed.frames[2].pixels == secondPixels)
assert(codec.encode(parsed, { firstPixels, secondPixels }) == source, "unchanged FSA must remain byte-identical")

local edited = string.char(0xf0) .. firstPixels:sub(2)
local rebuilt = codec.encode(parsed, { edited, secondPixels })
local roundtrip = codec.parse(rebuilt)
assert(roundtrip.frames[1].pixels == edited)
assert(roundtrip.frames[2].pixels == secondPixels)
assert(roundtrip.trailer == "TAIL")
assert(roundtrip.frames[2].flags == 1)

local roles = codec.rampRoles({255, 255, 255}, {0, 0, 0})
local palette = codec.blendedPalette(roles)
assert(#palette == 256 and palette[1][4] == 0)
assert(palette[17][4] == 127)
assert(palette[35][4] == 212 and palette[52][4] == 169)
assert(#codec.authoringRoles() == 16)
local pngEntry = put32(0) .. put32(8) .. put32(0) .. "frame.png" .. string.rep("\0", 107)
local pngFsa = string.char(0xa7, 0xf5, 0xbf, 0) .. put32(0x00800001) .. put32(1) ..
               string.rep("\0", 52) .. pngEntry .. string.char(0x89) .. "PNG\r\n\26\n"
local ok, err = pcall(codec.parse, pngFsa)
assert(not ok and tostring(err):find("embedded PNG frames", 1, true))
print("fsa codec: PASS")
