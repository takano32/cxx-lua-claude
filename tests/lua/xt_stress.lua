-- nested closures sharing upvalues
local function make()
  local state = {count=0}
  local inc = function() state.count = state.count + 1 end
  local get = function() return state.count end
  return inc, get
end
local inc, get = make()
inc(); inc(); inc()
print(get())
-- table length with holes
print(#{1,2,3}, #{}, #{1,nil,3})  -- last is a border (1 or 3)
local t = {}; for i=1,5 do t[i]=i end; t[3]=nil
local len = #t; print(len==2 or len==5)  -- valid borders
-- string.format comprehensive
print(string.format("%d|%i|%o|%x|%X|%e|%g", 255, -10, 8, 255, 255, 1.5, 0.0001))
print(string.format("%-10s|%10s|%.3s|", "hi", "hi", "hello"))
print(string.format("%+.2f %08.2f % d", 3.14159, 2.5, 42))
-- patterns: anchors, captures, special
print(("  hello world  "):match("^%s*(.-)%s*$"))
print(("2024-12-25"):match("(%d%d%d%d)-(%d%d)-(%d%d)"))
print(("key1=val1;key2=val2"):gsub("(%w+)=(%w+)", "%2=%1"))
local count = 0
for k, v in ("a=1,b=2,c=3"):gmatch("(%w+)=(%w+)") do count = count + 1 end
print("pairs found:", count)
-- metamethods edge cases
local proxy = setmetatable({}, {
  __index = function(_, k) return "get_"..k end,
  __newindex = function(t, k, v) rawset(t, k, "set_"..tostring(v)) end,
})
print(proxy.foo)
proxy.bar = 42
print(rawget(proxy, "bar"))
-- arithmetic edge
print(math.maxinteger // 1, (-5) % 3, 5 % (-3), 2^0.5 * 2^0.5)
print(0x7fffffffffffffff, math.type(0x7fffffffffffffff))
print(("10"):rep(0), #("10"):rep(0), ("ab"):rep(3, "-"))
-- multiple returns in various contexts
local function mr() return 1, 2, 3 end
print(mr())
print((mr()))
local a, b, c, d = mr()
print(a, b, c, d)
local tt = {mr(), mr()}
print(#tt)
-- tostring of various
print(tostring(1/0), tostring(-1/0), tostring(0/0), tostring(-0.0))
