-- write and read a file
local f = io.open("/tmp/luatest_io.txt", "w")
f:write("line1\n", "line2\n", 42, "\n")
f:close()
local g = io.open("/tmp/luatest_io.txt", "r")
print(g:read("l"))
print(g:read("L"))
print(g:read("n"))
g:close()
-- read all
local h = io.open("/tmp/luatest_io.txt", "r")
print(#h:read("a") > 0)
h:close()
-- lines iterator
local lines = {}
for line in io.lines("/tmp/luatest_io.txt") do lines[#lines+1] = line end
print(#lines, lines[1], lines[2])
-- io.type
print(io.type(io.stdout), io.type(42))
local c = io.open("/tmp/luatest_io.txt", "r")
print(io.type(c))
c:close()
print(io.type(c))
-- open nonexistent
local nf, err = io.open("/nonexistent/path/xyz", "r")
print(nf, type(err))
-- io.write to stdout
io.write("hello", " ", "io", "\n")
os.remove("/tmp/luatest_io.txt")
