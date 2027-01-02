-- PROJECT:     LiberNT functional regression tests
-- LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
-- PURPOSE:     Exercise Lua compilation, bytecode, coroutines and standard libraries
-- COPYRIGHT:   Copyright 2026 LiberNT contributors
assert(_VERSION == "Lua 5.4")
local source = "return function(a, b) return a + b end"
local add = assert(load(source, "sum", "t", {}))()
local restored = assert(load(string.dump(add, true), "sum", "b", {}))
assert(restored(19, 23) == 42)
local generator = coroutine.create(function()
    for i = 100, 1, -1 do coroutine.yield(i) end
    return "finished"
end)
local values = {}
for i = 1, 100 do
    local ok, value = coroutine.resume(generator)
    assert(ok and value == 101 - i)
    values[i] = value
end
local ok, result = coroutine.resume(generator)
assert(ok and result == "finished" and coroutine.status(generator) == "dead")
table.sort(values)
local total = 0
for i, n in ipairs(values) do
    assert(n == i)
    total = restored(total, n)
end
assert(#values == 100 and total == 5050)
print("LUA PASS " .. total)
