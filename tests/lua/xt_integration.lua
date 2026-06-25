-- A realistic mixed program: class system + iterators + string processing + coroutines
-- 1. Class system with inheritance
local function class(parent)
  local c = {}
  c.__index = c
  if parent then setmetatable(c, {__index = parent}) end
  c.new = function(...)
    local obj = setmetatable({}, c)
    if obj.init then obj:init(...) end
    return obj
  end
  return c
end

local Shape = class()
function Shape:init(name) self.name = name end
function Shape:describe() return self.name .. " with area " .. string.format("%.2f", self:area()) end
function Shape:area() return 0 end

local Circle = class(Shape)
function Circle:init(r) Shape.init(self, "circle"); self.r = r end
function Circle:area() return math.pi * self.r^2 end

local Rect = class(Shape)
function Rect:init(w, h) Shape.init(self, "rect"); self.w, self.h = w, h end
function Rect:area() return self.w * self.h end

local shapes = {Circle.new(2), Rect.new(3, 4), Circle.new(1)}
for _, s in ipairs(shapes) do print(s:describe()) end

-- 2. sort by area
table.sort(shapes, function(a, b) return a:area() < b:area() end)
local areas = {}
for _, s in ipairs(shapes) do areas[#areas+1] = string.format("%.2f", s:area()) end
print("sorted areas:", table.concat(areas, ", "))

-- 3. string processing: word frequency (canonical output)
local text = "the quick brown fox the lazy dog the fox"
local freq = {}
for word in text:gmatch("%a+") do freq[word] = (freq[word] or 0) + 1 end
local words = {}
for w in pairs(freq) do words[#words+1] = w end
table.sort(words)
for _, w in ipairs(words) do print(w, freq[w]) end

-- 4. coroutine-based fibonacci generator
local function fibgen()
  local a, b = 0, 1
  while true do coroutine.yield(a); a, b = b, a + b end
end
local fib = coroutine.wrap(fibgen)
local fibs = {}
for i = 1, 10 do fibs[i] = fib() end
print("fibs:", table.concat(fibs, ","))

-- 5. recursive table serializer
local function serialize(v, indent)
  indent = indent or ""
  if type(v) == "table" then
    local keys = {}
    for k in pairs(v) do keys[#keys+1] = k end
    table.sort(keys, function(a,b) return tostring(a) < tostring(b) end)
    local parts = {}
    for _, k in ipairs(keys) do
      parts[#parts+1] = indent .. "  " .. tostring(k) .. " = " .. serialize(v[k], indent .. "  ")
    end
    return "{\n" .. table.concat(parts, ",\n") .. "\n" .. indent .. "}"
  else
    return type(v) == "string" and string.format("%q", v) or tostring(v)
  end
end
print(serialize({name="lua", version=5.4, tags={"fast","small"}, nested={a=1,b=2}}))

-- 6. pcall-based error recovery
local function safe_div(a, b)
  local ok, result = pcall(function()
    if b == 0 then error("division by zero") end
    return a / b
  end)
  return ok and result or "error"
end
print(safe_div(10, 2), safe_div(5, 0))
