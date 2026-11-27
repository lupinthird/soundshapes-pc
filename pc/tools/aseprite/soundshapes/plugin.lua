local codec
local metadataPrefix = "SS_FSA_BCI_2\n"
local legacyMetadataPrefix = "SS_FSA_BCI_1\n"
local layerName = "BCI palette roles (one pixel = one art pixel)"
local legacyLayerName = "BCI packed bytes (one pixel = two art pixels)"

local function fail(message)
  error("Sound Shapes FSA: " .. message, 0)
end

local function paletteFromRoles(roles)
  local palette = Palette(16)
  for index, rgba in ipairs(roles) do
    palette:setColor(index - 1, Color{ r=rgba[1], g=rgba[2], b=rgba[3], a=rgba[4] })
  end
  return palette
end

local function neutralRoles()
  return codec.rampRoles({255, 255, 255}, {0, 0, 0})
end

local function readAll(file)
  local data = file:read("*a")
  if not data then fail("could not read file") end
  return data
end

local function newSprite(container, original)
  local width, height = 1, 1
  for _, frame in ipairs(container.frames) do
    width = math.max(width, frame.width * 2)
    height = math.max(height, frame.height)
  end
  local sprite = Sprite(width, height, ColorMode.INDEXED)
  sprite:setPalette(paletteFromRoles(neutralRoles()))
  local layer = sprite.layers[1] or sprite:newLayer()
  layer.name = layerName
  for index, packed in ipairs(container.frames) do
    if index > 1 then sprite:newEmptyFrame(index) end
    local image = Image(packed.width * 2, packed.height, ColorMode.INDEXED)
    for y = 0, packed.height - 1 do
      for x = 0, packed.width - 1 do
        local position = y * packed.width + x + 1
        local value = packed.pixels:byte(position)
        image:putPixel(x * 2, y, value % 16)
        image:putPixel(x * 2 + 1, y, math.floor(value / 16))
      end
    end
    sprite:newCel(layer, index, image, Point(0, 0))
    sprite.frames[index].duration = 1 / 30
  end
  sprite.data = metadataPrefix .. codec.hex(original)
  return sprite
end

local function loadFsa(event)
  local original = readAll(event.file)
  local ok, container = pcall(codec.parse, original)
  if not ok then fail(container) end
  for index, frame in ipairs(container.frames) do
    if not frame.originalBlob then fail("frame " .. index .. " is not BCI") end
  end
  if #container.frames == 0 then fail("the file has no frames") end
  return newSprite(container, original)
end

local function saveFsa(event)
  local sprite = event.sprite or app.sprite
  if not sprite then fail("there is no active sprite") end
  local data = sprite.data or ""
  local prefix, packedPixels
  if data:sub(1, #metadataPrefix) == metadataPrefix then
    prefix, packedPixels = metadataPrefix, false
  elseif data:sub(1, #legacyMetadataPrefix) == legacyMetadataPrefix then
    prefix, packedPixels = legacyMetadataPrefix, true
  else
    fail("this sprite was not imported from an FSA/BCI; use File > Save As on the imported document")
  end
  local ok, container = pcall(codec.parse, codec.unhex(data:sub(#prefix + 1)))
  if not ok then fail(container) end
  if #sprite.frames ~= #container.frames then fail("adding or removing frames is not supported") end
  local layer
  local expectedLayerName = packedPixels and legacyLayerName or layerName
  for _, candidate in ipairs(sprite.layers) do
    if candidate.name == expectedLayerName then layer = candidate; break end
  end
  if not layer then fail("the BCI pixel layer was renamed or removed") end
  local function hasCels(candidate)
    if candidate.isGroup then
      for _, child in ipairs(candidate.layers) do
        if hasCels(child) then return true end
      end
      return false
    end
    return #candidate.cels > 0
  end
  for _, candidate in ipairs(sprite.layers) do
    if candidate ~= layer and hasCels(candidate) then
      fail("additional layers contain art; merge edits into the packed BCI layer before exporting")
    end
  end
  local pixels = {}
  for index, frame in ipairs(container.frames) do
    local cel = layer:cel(index)
    if not cel then fail("frame " .. index .. " has no BCI pixel cel") end
    if cel.position.x ~= 0 or cel.position.y ~= 0 or
       cel.image.width ~= frame.width * (packedPixels and 1 or 2) or
       cel.image.height ~= frame.height then
      fail("frame " .. index .. " changed size or position; keep imported frame bounds")
    end
    local bytes = {}
    for y = 0, frame.height - 1 do
      if packedPixels then
        for x = 0, frame.width - 1 do
          bytes[#bytes + 1] = string.char(cel.image:getPixel(x, y))
        end
      else
        for x = 0, frame.width - 1 do
          local left, right = cel.image:getPixel(x * 2, y), cel.image:getPixel(x * 2 + 1, y)
          if left > 15 or right > 15 then
            fail("frame " .. index .. " contains a palette index outside the 4-bit BCI range")
          end
          bytes[#bytes + 1] = string.char(left + right * 16)
        end
      end
    end
    pixels[index] = table.concat(bytes)
  end
  local output = codec.encode(container, pixels)
  local written, err = event.file:write(output)
  if not written then fail(err or "could not write output") end
  return true
end

local function previewScheme()
  local sprite = app.sprite
  if not sprite then fail("open an imported FSA/BCI sprite first") end
  local dialog = Dialog("Preview Sound Shapes palette")
  if not dialog then fail("scheme preview requires Aseprite's UI") end
  dialog:entry{ id="schemes", label="schemes.json", text="" }
  dialog:number{ id="scheme", label="Scheme ID", text="0", decimals=0 }
  dialog:entry{ id="role", label="Role pair", text="creature" }
  dialog:button{ id="preview", text="Preview" }
  dialog:button{ id="cancel", text="Cancel" }
  local shown = dialog:show()
  if not shown then return end
  local values = shown.data
  if not values.preview then return end
  local file, err = io.open(values.schemes, "r")
  if not file then fail(err or "could not open schemes.json") end
  local text = file:read("*a")
  file:close()
  local ok, index = pcall(json.decode, text)
  if not ok then fail("invalid schemes.json: " .. tostring(index)) end
  local scheme = index.schemes[tostring(values.scheme)]
  local fill, outline = scheme and scheme[values.role .. "_fill"], scheme and scheme[values.role .. "_out"]
  if not fill or not outline then
    fail("scheme " .. tostring(values.scheme) .. " has no " .. values.role .. "_fill/_out pair")
  end
  local function bytes(rgb)
    local out = {}
    for i = 1, 3 do out[i] = math.max(0, math.min(255, math.floor(rgb[i] + 0.5))) end
    return out
  end
  sprite:setPalette(paletteFromRoles(codec.rampRoles(bytes(fill), bytes(outline))))
end

function init(plugin)
  codec = dofile(app.fs.joinPath(plugin.path, "fsa.lua"))
  plugin:newFileFormat{
    name = "Sound Shapes BCI/FSA",
    binary = true,
    extensions = { "bci", "fsa" },
    onload = loadFsa,
    onsave = saveFsa,
  }
  plugin:newCommand{
    id = "SoundShapesPreviewPalette",
    title = "Preview Sound Shapes Scheme...",
    group = "file_import",
    onclick = previewScheme,
  }
  plugin:newCommand{
    id = "SoundShapesAuthoringPalette",
    title = "Use Neutral Editing Palette",
    group = "file_import",
    onclick = function()
      if not app.sprite then fail("open an imported FSA/BCI sprite first") end
      app.sprite:setPalette(paletteFromRoles(neutralRoles()))
    end,
  }
end
