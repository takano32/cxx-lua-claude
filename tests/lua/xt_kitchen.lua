-- Everything together: a tiny CSV processor with OOP, coroutines, files, patterns
-- 1. write a CSV file
local csv = io.open("/tmp/_kitchen.csv", "w")
csv:write("name,score\n")
csv:write("alice,90\n")
csv:write("bob,75\n")
csv:write("carol,85\n")
csv:close()

-- 2. a Record "class"
local Record = {}
Record.__index = Record
Record.__tostring = function(r) return r.name .. ":" .. r.score end
function Record.new(name, score) return setmetatable({name=name, score=tonumber(score)}, Record) end

-- 3. coroutine that parses CSV lines lazily
local function parser(path)
  return coroutine.wrap(function()
    local first = true
    for line in io.lines(path) do
      if first then first = false  -- skip header
      else
        local name, score = line:match("([^,]+),([^,]+)")
        coroutine.yield(Record.new(name, score))
      end
    end
  end)
end

-- 4. collect, sort, summarize
local records = {}
for rec in parser("/tmp/_kitchen.csv") do records[#records+1] = rec end
table.sort(records, function(a, b) return a.score > b.score end)
local strs = {}
for _, r in ipairs(records) do strs[#strs+1] = tostring(r) end
print("ranked:", table.concat(strs, " "))

local total, n = 0, #records
for _, r in ipairs(records) do total = total + r.score end
print(string.format("average: %.2f over %d records", total / n, n))

-- 5. error handling with pcall
local function get_top(recs)
  assert(#recs > 0, "no records")
  return recs[1]
end
local ok, top = pcall(get_top, records)
print("top:", ok, tostring(top))
print("empty:", pcall(get_top, {}))

os.remove("/tmp/_kitchen.csv")
print("done")
