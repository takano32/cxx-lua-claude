print(tostring(nil), tostring(true), tostring(123), tostring(1.5), tostring("s"))
print(tonumber("42"), tonumber("3.14"), tonumber("0x1F"), tonumber("  10  "), tonumber("1e3"))
print(tonumber("ff", 16), tonumber("101", 2), tonumber("z", 36), tonumber("10", 8))
print(tonumber("abc"), tonumber("12x"), tonumber(""), tonumber(nil), tonumber("inf"))
print(tonumber(42), tonumber(3.5), math.type(tonumber("5")), math.type(tonumber("5.0")))
print(1 .. 2, 1.5 .. "", "" .. 100, 10 .. 20, math.type(tonumber("0x10")))
-- load
local f = load("return 1 + 2")
print(f())
local g = load("return ...")
print(g(10, 20))
local bad, err = load("this is not valid lua @#$")
print(bad, type(err))
local h = load("local x = 5; return x * x")
print(h())
-- load with function chunk
local parts = {"return ", "3 ", "+ 4"}
local idx = 0
local fn = load(function() idx = idx + 1; return parts[idx] end)
print(fn())
-- type
print(type(nil), type(true), type(1), type("x"), type({}), type(print))
-- rawequal / rawlen
print(rawequal({}, {}), rawequal(1, 1), rawlen("hello"), rawlen({1,2,3}))
-- string coercion in concat
print(3 .. 4 .. 5, math.type(("10"):len()))
-- select
print(select("#"), select("#", 1, 2, 3))
