-- Self-contained module-system test.
local dir = os.tmpname() .. "_d"
os.execute = nil  -- not used; ensure determinism
-- write a module file
local modpath = "/tmp/_cxxlua_mod_" .. "greetmod" .. ".lua"
local mf = io.open(modpath, "w")
mf:write("local M = {}\n")
mf:write("function M.add(a,b) return a+b end\n")
mf:write("M.name = 'greetmod'\n")
mf:write("return M\n")
mf:close()

package.path = "/tmp/_cxxlua_mod_?.lua;" .. package.path
local mod = require("greetmod")
print(mod.add(2, 3), mod.name)
print(require("greetmod") == mod)           -- cached
print(package.loaded["greetmod"] ~= nil)

-- preload loader
package.preload["pmod"] = function(name) return {loaded_as = name} end
print(require("pmod").loaded_as)

-- require a standard library
print(require("table") == table, require("math").floor(3.9))

-- loadfile
local fn = loadfile(modpath)
print(fn().name)

os.remove(modpath)
