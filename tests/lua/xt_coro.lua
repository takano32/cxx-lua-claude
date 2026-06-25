-- basic generator
local function gen()
  for i = 1, 3 do coroutine.yield(i * 10) end
  return "done"
end
local co = coroutine.create(gen)
print(coroutine.resume(co))
print(coroutine.resume(co))
print(coroutine.resume(co))
print(coroutine.resume(co))
print(coroutine.resume(co))
print(coroutine.status(co))
-- passing values both ways
local function echo(a)
  while true do a = coroutine.yield(a * 2) end
end
local c2 = coroutine.create(echo)
print(coroutine.resume(c2, 5))
print(coroutine.resume(c2, 10))
print(coroutine.resume(c2, 100))
-- wrap
local squares = coroutine.wrap(function()
  for i = 1, 4 do coroutine.yield(i * i) end
end)
print(squares(), squares(), squares(), squares())
-- status transitions
local main_co = coroutine.create(function()
  print("inside status", coroutine.status(coroutine.running and main_co or main_co))
end)
-- isyieldable
print("yieldable at top:", coroutine.isyieldable())
local cy = coroutine.wrap(function() coroutine.yield(coroutine.isyieldable()) end)
print("yieldable inside:", cy())
-- error in coroutine
local cerr = coroutine.create(function() error("coro boom") end)
print(coroutine.resume(cerr))
print(coroutine.status(cerr))
-- wrap error propagation
local werr = coroutine.wrap(function() error("wrap boom") end)
print(pcall(werr))
-- multiple yield values
local cmv = coroutine.wrap(function() coroutine.yield(1, 2, 3); coroutine.yield("a", "b") end)
print(cmv())
print(cmv())
-- nested coroutines
local outer = coroutine.wrap(function()
  local inner = coroutine.wrap(function() coroutine.yield("from inner") end)
  coroutine.yield(inner())
  coroutine.yield("from outer")
end)
print(outer(), outer())
-- type
print(type(coroutine.create(function() end)))
