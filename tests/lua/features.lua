print("hello, world")
print(1 + 2, 3 * 4, 2^10, 7 // 2, 7 % 3, 10 / 4)
print(type(1), type(1.0), type("x"), type({}), type(print), type(nil), type(true))
print(math.type(1), math.type(1.0), math.type("x"))
local t = {1, 2, 3, name="lua", [10]=99}
print(#t, t.name, t[10])
for i, v in ipairs(t) do io.write(i, "=", v, " ") end
print()
local sum = 0
for k, v in pairs({a=1, b=2, c=3}) do sum = sum + v end
print("sum", sum)
local function fact(n) if n <= 1 then return 1 else return n * fact(n-1) end end
print("5! =", fact(5))
print(string.format("%d %5.2f %s %x", 42, 3.14159, "hi", 255))
print(("Hello World"):upper(), ("Hello"):sub(2,4))
print(string.gsub("hello world", "o", "0"))
print(string.match("key=value", "(%w+)=(%w+)"))
