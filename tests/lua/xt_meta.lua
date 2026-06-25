-- metatables comprehensive
local mt = {}
mt.__index = function(t, k) return "default:"..k end
local t = setmetatable({}, mt)
print(t.foo, rawget(t, "foo"))
local base = {greet = function() return "hi" end, x = 1}
local obj = setmetatable({}, {__index = base})
print(obj.greet(), obj.x, rawget(obj, "x"))
-- __newindex function and table
local log = {}
local p = setmetatable({}, {__newindex = function(t,k,v) log[#log+1] = k.."="..tostring(v); rawset(t,k,v) end})
p.a = 1; p.b = 2; p.a = 3
print(table.concat(log, ","), rawget(p,"a"))
-- arithmetic + comparison metamethods
local V = {}
V.__index = V
V.__add = function(a,b) return setmetatable({v=a.v+b.v}, V) end
V.__eq = function(a,b) return a.v == b.v end
V.__lt = function(a,b) return a.v < b.v end
V.__le = function(a,b) return a.v <= b.v end
V.__tostring = function(a) return "V("..a.v..")" end
V.__len = function(a) return a.v end
V.__concat = function(a,b)
  local av = type(a)=="table" and a.v or a
  local bv = type(b)=="table" and b.v or b
  return av.."|"..bv
end
local function mk(n) return setmetatable({v=n}, V) end
print(tostring(mk(3)+mk(4)))
print(mk(2)==mk(2), mk(2)==mk(3), mk(1)<mk(2), mk(2)<=mk(2), mk(3)>mk(1))
print(#mk(42), "x"..mk(5), mk(5).."y")
-- __call
local callable = setmetatable({}, {__call = function(self, a, b) return a+b end})
print(callable(10, 20))
-- protected metatable
local prot = setmetatable({}, {__metatable = "locked"})
print(getmetatable(prot))
print(pcall(setmetatable, prot, {}))
-- __index chain
local A = {a=1}; local B = setmetatable({b=2}, {__index=A}); local C = setmetatable({c=3}, {__index=B})
print(C.a, C.b, C.c, C.d)
