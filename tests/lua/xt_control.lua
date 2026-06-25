-- goto forward & backward
do local i=1; local s=0; ::top:: s=s+i; i=i+1; if i<=5 then goto top end; print("loop1", s) end
local out={}
for i=1,10 do if i%2==0 then goto cont end; out[#out+1]=i; ::cont:: end
print(table.concat(out,","))
-- nested loops + break
local found
for i=1,5 do for j=1,5 do if i*j==12 then found=i.."x"..j; break end end if found then break end end
print(found)
-- repeat-until sees body locals
local n=0; repeat local double=n*2; n=n+1 until double>=8; print("repeat", n)
-- numeric for: float, negative, zero-trip
local s=0; for i=1.0,2.0,0.25 do s=s+i end; print(s)
local c=0; for i=5,1 do c=c+1 end; print("zerotrip",c)
for i=3,1,-1 do io.write(i) end print()
-- while with break/continue-via-goto
local k=0; while true do k=k+1; if k>=3 then break end end; print(k)
-- generic for with stateless iterator
local function range(n) return function(_, i) i=i+1; if i<=n then return i, i*i end end, nil, 0 end
local sq={}; for i,v in range(4) do sq[i]=v end; print(table.concat(sq,","))
-- break inside repeat
local m=0; repeat m=m+1; if m==2 then break end until m>=10; print("repeatbreak", m)
