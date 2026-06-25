-- yield across pcall (Lua 5.4+ supports this)
local co = coroutine.wrap(function()
  local ok, v = pcall(function() return coroutine.yield("yielded") + 1 end)
  coroutine.yield(ok, v)
end)
print(co())        -- "yielded"
print(co(41))      -- resume with 41 -> pcall returns true, 42
-- recursion inside coroutine
local rc = coroutine.wrap(function()
  local function sum(n) if n==0 then return 0 else return n + sum(n-1) end end
  coroutine.yield(sum(2000))
end)
print(rc())
-- coroutine that resumes another coroutine
local function worker() coroutine.yield("work1"); coroutine.yield("work2") end
local w = coroutine.create(worker)
local boss = coroutine.wrap(function()
  print("boss:", coroutine.resume(w))
  print("boss:", coroutine.resume(w))
  coroutine.yield("boss done")
end)
print(boss())
-- resume dead
local d = coroutine.create(function() return 1 end)
coroutine.resume(d)
print(coroutine.resume(d))
-- yield from main (error)
print(pcall(coroutine.yield, 1))
