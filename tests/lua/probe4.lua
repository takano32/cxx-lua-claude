-- bitwise
print(0xFF & 0x0F, 0xF0 | 0x0F, 5 ~ 3, ~0, 1 << 10, 1024 >> 3)
print(1 << 63, 1 << 64, -1 >> 1, 0xFFFFFFFFFFFFFFFF >> 60)
print(3.0 & 1, math.type(5 & 3))
-- integer/float coercion in arithmetic
print(10 // 3, 10.0 // 3, 10 // 3.0, -7 // 2, 7 % -3)
print(2^0.5, 4^0.5, (-8)^(1/3))
print(math.maxinteger // -1, math.mininteger // -1, math.mininteger % -1)
-- comparison int vs huge float
print(math.maxinteger < math.huge, math.maxinteger + 0.0 == math.maxinteger)
print(9007199254740993 == 9007199254740993.0)
-- table holes and length
local t = {1,2,3,nil,5}
print(#t >= 3)
local t2 = {}; t2[1]=10; t2[2]=20; t2[4]=40
print(#t2)
-- insert/remove
local a = {10,20,30}
table.insert(a, 2, 15)
print(table.concat(a, ","))
print(table.remove(a, 1), table.concat(a, ","))
print(table.remove(a), table.concat(a, ","))
-- next on empty
print(next({}))
-- string to number arith
print("10" + 5, "3.14" * 2, "0x10" + 0, 10 .. 20)
