-- error message format consistency (pcall captured)
local function cap(f) local ok, e = pcall(f); return ok, e end
print(cap(function() return nil + 1 end))
print(cap(function() return #nil end))
print(cap(function() return {} < {} end))
print(cap(function() return ("x"):bad() end))
print(cap(function() local t = nil; t.x = 1 end))
print(cap(function() return 1 .. {} end))
print(cap(function() error({code=42}) end))
print(cap(function() error("msg", 0) end))
-- assert
print(cap(function() assert(false) end))
print(cap(function() assert(nil, "custom") end))
print(cap(function() assert(1==1, "ok"); return "passed" end))
-- select negative
print(select(-1, "a", "b", "c"))
print(select(2, "a", "b", "c"))
-- numeric for edge cases
local s=0; for i=10,1,-2 do s=s+i end; print(s)
local c=0; for i=1,0 do c=c+1 end; print(c)
for i=1.0,3.0,0.5 do io.write(i," ") end print()
-- repeat sees locals
local i=0; repeat local j=i*2; i=i+1 until j>=6; print(i)
