-- load chunk error location: [string "..."]
local f = load("return 1 +")  -- syntax error
print(f == nil, type(select(2, load("x x x"))))
local g, e = load("return nofunc()")
local ok, err = pcall(g)
print(ok, err)  -- should reference [string "return nofunc()"]
-- load with explicit name
local h = load("error('boom')", "@myfile.lua")
print(pcall(h))
local j = load("error('lit')", "=mychunk")
print(pcall(j))
