-- error levels
local function f() error("at f", 1) end
local function g() error("at g", 2) end  -- blames caller
print(pcall(f))
print(pcall(function() g() end))
print(pcall(function() error("nolevel", 0) end))
-- error with table object
local ok, e = pcall(function() error({code=7}) end)
print(ok, type(e), e.code)
-- nested pcall
print(pcall(function() return pcall(function() error("inner") end) end))
-- xpcall with handler
local function handler(msg) return "handled: "..tostring(msg) end
print(xpcall(function() error("boom") end, handler))
print(xpcall(function() return 1,2,3 end, handler))
-- error in metamethod caught by pcall
local t = setmetatable({}, {__index=function() error("mm error") end})
print(pcall(function() return t.x end))
-- assert returns args
print(assert(10, "msg", "extra"))
print(pcall(assert, false, "custom message"))
print(pcall(assert, nil))
-- select with out of range
print(pcall(select, 0, "a"))
print(select(2, "a", "b", "c", "d"))
-- pcall returning multiple
print(pcall(function() return 1, 2, 3 end))
-- error object is non-string preserved
local ok2, e2 = pcall(error, 42)
print(ok2, e2, type(e2))
