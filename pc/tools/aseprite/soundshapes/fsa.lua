local M = {}

local function u16(s, p)
  local a, b = s:byte(p, p + 1)
  assert(b, "truncated u16")
  return a + b * 256
end

local function u32(s, p)
  local a, b, c, d = s:byte(p, p + 3)
  assert(d, "truncated u32")
  return a + b * 256 + c * 65536 + d * 16777216
end

local function put16(n)
  return string.char(n % 256, math.floor(n / 256) % 256)
end

local function put32(n)
  return string.char(n % 256, math.floor(n / 256) % 256,
                     math.floor(n / 65536) % 256, math.floor(n / 16777216) % 256)
end

local function decodeBci(blob)
  if blob:sub(1, 8) == string.char(0x89) .. "PNG\r\n\26\n" then
    error("embedded PNG frames are not editable here; use ss_assets fsa export/import")
  end
  assert(#blob >= 16 and blob:sub(1, 4) == "BCI ", "not a BCI frame")
  local frame = {
    width = u16(blob, 5),
    height = u16(blob, 7),
    count = u32(blob, 9),
    flags = u32(blob, 13),
    originalBlob = blob,
  }
  assert(frame.width > 0 and frame.height > 0, "BCI frame has zero dimensions")
  local area = frame.width * frame.height
  assert(area <= 64 * 1024 * 1024, "BCI frame exceeds 64 MiB")
  local body = blob:sub(17)
  local decoded, tail = {}, ""
  if frame.flags % 2 == 0 then
    decoded[1] = body
  else
    local pos = 1
    local size = 0
    while pos <= #body do
      local runStart = pos
      if pos + 1 > #body then
        tail = body:sub(runStart)
        break
      end
      local value, count = body:byte(pos, pos + 1)
      pos = pos + 2
      local run = count
      if count == 255 then
        if pos > #body then
          tail = body:sub(runStart)
          break
        end
        run = 255 * body:byte(pos)
        pos = pos + 1
      end
      size = size + run
      assert(size <= 64 * 1024 * 1024, "BCI RLE data exceeds 64 MiB")
      if run > 0 then decoded[#decoded + 1] = string.rep(string.char(value), run) end
    end
  end
  frame.decoded = table.concat(decoded)
  frame.pixels = frame.decoded:sub(1, area)
  if #frame.pixels < area then frame.pixels = frame.pixels .. string.rep("\0", area - #frame.pixels) end
  frame.extra = frame.decoded:sub(area + 1)
  frame.rleTail = tail
  return frame
end

function M.parse(data)
  assert(type(data) == "string", "expected binary string")
  if data:sub(1, 4) == "BCI " then
    return { original = data, loneBci = true, frames = { decodeBci(data) } }
  end
  assert(data:sub(1, 4) == string.char(0xa7, 0xf5, 0xbf, 0), "not an FSA or BCI file")
  assert(#data >= 64, "truncated FSA header")
  local count = u32(data, 9)
  assert(count > 0 and count <= 65536, "invalid FSA frame count")
  local payload = 65 + count * 128
  assert(payload - 1 <= #data, "truncated FSA directory")
  local container = {
    original = data,
    header = data:sub(1, 64),
    entries = {},
    frames = {},
    trailer = "",
  }
  local endOffset = 0
  for i = 0, count - 1 do
    local entryStart = 65 + i * 128
    local entry = data:sub(entryStart, entryStart + 127)
    local offset, length = u32(entry, 1), u32(entry, 5)
    local start = payload + offset
    assert(start + length - 1 <= #data, "FSA frame exceeds file size")
    local blob = data:sub(start, start + length - 1)
    local frame = decodeBci(blob)
    local name = entry:sub(13):match("^[^\0]*") or ""
    frame.name = name
    frame.entry = entry
    container.entries[i + 1] = entry
    container.frames[i + 1] = frame
    endOffset = math.max(endOffset, offset + length)
  end
  container.trailer = data:sub(payload + endOffset)
  return container
end

local function encodeRle(data)
  local out = {}
  local i = 1
  while i <= #data do
    local value = data:byte(i)
    local j = i + 1
    while j <= #data and data:byte(j) == value do j = j + 1 end
    local run = j - i
    while run >= 255 do
      local multiplier = math.min(math.floor(run / 255), 255)
      out[#out + 1] = string.char(value, 255, multiplier)
      run = run - 255 * multiplier
    end
    if run > 0 then out[#out + 1] = string.char(value, run) end
    i = j
  end
  return table.concat(out)
end

local function encodeBci(frame, pixels)
  if pixels == frame.pixels then return frame.originalBlob end
  local data = pixels .. frame.extra
  local body
  if frame.flags % 2 == 1 then
    body = encodeRle(data) .. frame.rleTail
  else
    body = data
  end
  return "BCI " .. put16(frame.width) .. put16(frame.height) ..
         put32(#data) .. put32(frame.flags) .. body
end

function M.encode(container, pixels)
  assert(type(container) == "table" and type(pixels) == "table", "invalid FSA data")
  assert(#pixels == #container.frames, "frame count changed; FSA frame insertion/removal is unsupported")
  local blobs, changed = {}, false
  for i, frame in ipairs(container.frames) do
    assert(type(pixels[i]) == "string" and #pixels[i] == frame.width * frame.height,
           "frame " .. i .. " has the wrong packed-byte dimensions")
    blobs[i] = encodeBci(frame, pixels[i])
    changed = changed or blobs[i] ~= frame.originalBlob
  end
  if not changed then return container.original end
  if container.loneBci then return blobs[1] end

  local out, offset = { container.header }, 0
  for i, blob in ipairs(blobs) do
    local entry = container.entries[i]
    out[#out + 1] = put32(offset) .. put32(#blob) .. entry:sub(9)
    offset = offset + #blob
  end
  for _, blob in ipairs(blobs) do out[#out + 1] = blob end
  out[#out + 1] = container.trailer
  return table.concat(out)
end

function M.hex(data)
  return (data:gsub(".", function(c) return string.format("%02x", c:byte()) end))
end

function M.unhex(data)
  assert(#data % 2 == 0 and data:match("^[%da-fA-F]*$"), "invalid hexadecimal metadata")
  return (data:gsub("..", function(pair) return string.char(tonumber(pair, 16)) end))
end

local function blend(a, b)
  if a[4] == 0 and b[4] == 0 then return {0, 0, 0, 0} end
  if a == b then return {a[1], a[2], a[3], a[4]} end
  if a[4] == 0 then return {b[1], b[2], b[3], math.floor(b[4] / 2)} end
  if b[4] == 0 then return {a[1], a[2], a[3], math.floor(a[4] / 2)} end
  return {
    math.floor((a[1] + b[1]) / 2),
    math.floor((a[2] + b[2]) / 2),
    math.floor((a[3] + b[3]) / 2),
    math.floor((a[4] + b[4]) / 2),
  }
end

function M.authoringRoles()
  local rgb = {
    0x00ff00, 0xff0000, 0xcc3300, 0x996600, 0x669900, 0x33cc00, 0x0000ff, 0x0033cc,
    0x006699, 0x009966, 0x00cc33, 0xd5002b, 0xaa0055, 0x800080, 0x5500aa, 0x2b00d5,
  }
  local roles = {{0, 0, 0, 0}}
  for i = 2, 16 do
    local value = rgb[i]
    roles[i] = {math.floor(value / 65536), math.floor(value / 256) % 256, value % 256, 255}
  end
  return roles
end

function M.rampRoles(fill, outline)
  local coverage = {255, 212, 169, 127, 84}
  local roles = {{0, 0, 0, 0}}
  for i = 1, 5 do
    local alpha = coverage[i]
    roles[i + 1] = {fill[1], fill[2], fill[3], alpha}
    roles[i + 6] = {outline[1], outline[2], outline[3], alpha}
    local blend = i / 6
    roles[i + 11] = {
      math.floor(fill[1] + (outline[1] - fill[1]) * blend + 0.5),
      math.floor(fill[2] + (outline[2] - fill[2]) * blend + 0.5),
      math.floor(fill[3] + (outline[3] - fill[3]) * blend + 0.5),
      255,
    }
  end
  return roles
end

function M.blendedPalette(roles)
  local out = {}
  for value = 0, 255 do
    local lo, hi = value % 16 + 1, math.floor(value / 16) + 1
    out[value + 1] = blend(roles[lo], roles[hi])
  end
  return out
end

return M
