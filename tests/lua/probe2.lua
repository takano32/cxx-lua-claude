-- more patterns
print(string.gsub("hello world from lua", "%w+", function(w) return w:upper() end))
print(string.gsub("abc", "", "-"))
print(string.find("hello", "l+"))
for w in string.gmatch("a,bb,ccc", "[^,]+") do io.write(w,"/") end print()
print(string.match("2024-01-15", "(%d+)-(%d+)-(%d+)"))
print(string.gsub("hello", "(l)(l)", "%2%1"))
print(("  trim  "):gsub("^%s*(.-)%s*$", "%1"))
-- frontier
print(string.gsub("THE (quick) fox", "%f[%a]%a+%f[%A]", "X"))
-- balanced
print(string.match("(a(b)c)", "%b()"))
-- tostring/tonumber
print(tonumber("  0x1A  "), tonumber("10", 2), tonumber("ff", 16), tonumber("3.14"), tonumber("  12  "))
print(tonumber("nan"), tonumber("inf"), tonumber("1e3"), tonumber("zzz"))
print(math.tointeger(3.0), math.tointeger(3.5), math.tointeger(2^53))
-- string.format edge
print(string.format("%g %g %g", 0.1, 100000000, 1e20))
print(string.format("%5.3s|%-10.4s|", "abcdef", "abcdef"))
print(string.format("[%q]", "tab\there\0null"))
