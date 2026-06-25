-- number formatting
print(1.0, 2^53, 10/2, 1/3, 0.1, -0.0, 1e100, 1e-10)
print(3.0 == 3, math.type(3.0//1), 7 % -3, -7 % 3, 5.5 % 2)
print(2^63, math.maxinteger + 1, math.mininteger - 1)
print(math.floor(3.7), math.type(math.floor(3.7)), math.ceil(-2.3))
-- concat coercion
print(1 .. 2, 1.5 .. "x", true and "y" or "n")
-- string stuff
print(("abc"):byte(1,-1))
print(#"hello", string.rep("ab", 3, "-"))
print(string.format("%5.2f|%-5d|%+d|%05d|%q", 3.14159, 42, 7, 42, "a\nb"))
-- multiple assignment
local a, b, c = 1, 2
print(a, b, c)
a, b = b, a
print(a, b)
-- varargs edge
local function f(...) return ... end
print(f(1,2,3))
print((f(1,2,3)))
local t = {f(1,2,3), f(4,5,6)}
print(#t)
