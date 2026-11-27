local extensionPath = app.params.extension
local inputPath = app.params.input
local exactPath = app.params.exact
local editedPath = app.params.edited
local rejectedPath = app.params.rejected
local asePath = app.params.ase
assert(extensionPath and inputPath and exactPath and editedPath and rejectedPath and asePath,
       "missing script parameters")

local codec = dofile(app.fs.joinPath(extensionPath, "fsa.lua"))
local formats, commands = {}, {}
local plugin = {
  path = extensionPath,
  newFileFormat = function(_, def) formats[#formats + 1] = def end,
  newCommand = function(_, def) commands[#commands + 1] = def end,
}
dofile(app.fs.joinPath(extensionPath, "plugin.lua"))
init(plugin)
assert(#formats == 1 and #formats[1].extensions == 2)
local format = formats[1]

local source
if app.params.fixture == "1" then
  local pixels1 = string.char(0x10, 0x21, 0x32, 0x43, 0x54, 0x65)
  local pixels2 = string.rep(string.char(0x77), 6)
  local function u16(n) return string.char(n % 256, math.floor(n / 256) % 256) end
  local function u32(n)
    return string.char(n % 256, math.floor(n / 256) % 256,
                       math.floor(n / 65536) % 256, math.floor(n / 16777216) % 256)
  end
  local function makeBci(bytes)
    return "BCI " .. u16(3) .. u16(2) .. u32(#bytes) .. u32(0) .. bytes
  end
  local b1, b2 = makeBci(pixels1), makeBci(pixels2)
  local header = string.char(0xa7, 0xf5, 0xbf, 0) .. u32(0x00800001) .. u32(2) .. string.rep("\0", 52)
  local e1 = u32(0) .. u32(#b1) .. u32(0) .. "raw0000.bci" .. string.rep("\0", 105)
  local e2 = u32(#b1) .. u32(#b2) .. u32(0) .. "raw0001.bci" .. string.rep("\0", 105)
  source = header .. e1 .. e2 .. b1 .. b2
  local file = assert(io.open(inputPath, "wb"))
  assert(file:write(source)); file:close()
else
  local file = assert(io.open(inputPath, "rb"))
  source = file:read("*a")
  file:close()
end
local original = codec.parse(source)
local maxWidth, maxHeight = 1, 1
for _, frame in ipairs(original.frames) do
  maxWidth = math.max(maxWidth, frame.width * 2)
  maxHeight = math.max(maxHeight, frame.height)
end

file = assert(io.open(inputPath, "rb"))
local sprite = format.onload{ file=file, filename=inputPath }
file:close()
assert(sprite.colorMode == ColorMode.INDEXED)
assert(sprite.width == maxWidth and sprite.height == maxHeight)
assert(#sprite.frames == #original.frames and sprite.frames[1].duration > 0)
assert(sprite.data:sub(1, 13) == "SS_FSA_BCI_2\n")
assert(sprite.layers[1]:cel(1).image.width == original.frames[1].width * 2)
local firstByte = original.frames[1].pixels:byte(1)
assert(sprite.layers[1]:cel(1).image:getPixel(0, 0) == firstByte % 16)
assert(sprite.layers[1]:cel(1).image:getPixel(1, 0) == math.floor(firstByte / 16))
if app.params.fixture == "1" then
  assert(sprite.layers[1]:cel(1).image:getPixel(2, 0) == 1)
  assert(sprite.layers[1]:cel(1).image:getPixel(3, 0) == 2)
end
assert(sprite.palettes[1]:getColor(0).alpha == 0)
assert(sprite.palettes[1]:getColor(1).red == 255 and sprite.palettes[1]:getColor(1).alpha == 255)
assert(sprite.palettes[1]:getColor(2).red == 255 and sprite.palettes[1]:getColor(2).alpha == 212)
assert(sprite.palettes[1]:getColor(5).red == 255 and sprite.palettes[1]:getColor(5).alpha == 84)
sprite:saveCopyAs(asePath)
assert(app.fs.isFile(asePath))
sprite = app.open(asePath)
assert(sprite and sprite.data:sub(1, 13) == "SS_FSA_BCI_2\n")
assert(sprite.width == maxWidth and sprite.height == maxHeight)

if app.params.fixture == "1" then
  local schemePath = inputPath .. ".schemes.json"
  local schemeFile = assert(io.open(schemePath, "w"))
  assert(schemeFile:write('{"schemes":{"100":{"creature_fill":[158,172,103],"creature_out":[87,37,10]}}}'))
  schemeFile:close()
  Dialog = function()
    local dialog = {}
    function dialog:entry() return self end
    function dialog:number() return self end
    function dialog:button() return self end
    function dialog:show()
      return { data={preview=true, schemes=schemePath, scheme="100", role="creature"} }
    end
    return dialog
  end
  commands[1].onclick()
  local fill = sprite.palettes[1]:getColor(1)
  assert(fill.red == 158 and fill.green == 172 and fill.blue == 103,
         "scheme RGB byte values must not be multiplied by 255")
  local edge = sprite.palettes[1]:getColor(2)
  assert(edge.red == 158 and edge.green == 172 and edge.blue == 103 and edge.alpha == 212,
         "scheme coverage roles must preserve their fill colour and alpha")
end

local function save(path, target)
  local out = assert(io.open(path, "wb"))
  local ok = format.onsave{ file=out, filename=path, sprite=target }
  out:close()
  assert(ok)
end
save(exactPath)
local exact = assert(io.open(exactPath, "rb")):read("*a")
assert(exact == source, "Aseprite import/export must preserve the untouched FSA exactly")

local initial = sprite.layers[1]:cel(1).image:getPixel(0, 0)
local changed = (initial + 1) % 16
sprite.layers[1]:cel(1).image:putPixel(0, 0, changed)
save(editedPath, sprite)
local edited = assert(io.open(editedPath, "rb")):read("*a")
local parsed = codec.parse(edited)
assert(parsed.frames[1].pixels:byte(1) == changed + math.floor(firstByte / 16) * 16)
for i = 2, #parsed.frames do
  assert(parsed.frames[i].pixels == original.frames[i].pixels)
end
local roleCel = sprite.layers[1]:cel(1)
local originalRole = roleCel.image:getPixel(0, 0)
roleCel.image:putPixel(0, 0, 16)
local invalid = assert(io.open(rejectedPath .. ".index", "wb"))
local validIndex, indexMessage = pcall(format.onsave, {
  file=invalid, filename=rejectedPath .. ".index", sprite=sprite
})
invalid:close()
assert(not validIndex and tostring(indexMessage):find("outside the 4-bit BCI range", 1, true))
roleCel.image:putPixel(0, 0, originalRole)
local extra = sprite:newLayer()
local extraImage = Image(1, 1, ColorMode.INDEXED)
extraImage:putPixel(0, 0, 1)
sprite:newCel(extra, 1, extraImage, Point(0, 0))
local rejected = assert(io.open(rejectedPath, "wb"))
local ok, message = pcall(format.onsave, { file=rejected, filename=rejectedPath, sprite=sprite })
rejected:close()
assert(not ok and tostring(message):find("additional layers", 1, true))

local legacy = Sprite(math.ceil(maxWidth / 2), maxHeight, ColorMode.INDEXED)
legacy:setPalette(Palette(256))
local legacyLayer = legacy.layers[1]
legacyLayer.name = "BCI packed bytes (one pixel = two art pixels)"
for index, frame in ipairs(original.frames) do
  if index > 1 then legacy:newEmptyFrame(index) end
  local image = Image(frame.width, frame.height, ColorMode.INDEXED)
  for y = 0, frame.height - 1 do
    for x = 0, frame.width - 1 do
      image:putPixel(x, y, frame.pixels:byte(y * frame.width + x + 1))
    end
  end
  legacy:newCel(legacyLayer, index, image, Point(0, 0))
end
legacy.data = "SS_FSA_BCI_1\n" .. codec.hex(source)
local legacyPath = rejectedPath .. ".legacy"
save(legacyPath, legacy)
assert(assert(io.open(legacyPath, "rb")):read("*a") == source,
       "legacy packed-byte Aseprite documents must remain exportable")
print("aseprite FSA smoke: PASS")
