local ht = assert(hyprtoolkit)
local backend, backendError = ht.Backend.create()
assert(backend, backendError)
backend:set_log_fn(function(_, _) end)
backend:set_log_fn(nil)

local window = assert(ht.WindowBuilder.begin()
    :preferred_size(ht.vec2(320, 120))
    :app_title("Hyprtoolkit Lua smoke test")
    :app_class("hyprtoolkit-lua-smoke")
    :commence())

local text = ht.TextBuilder.begin()
    :text("Hello from Lua")
    :align(ht.HT_FONT_ALIGN_CENTER)
    :size(ht.dynamic_size(ht.HT_SIZE_PERCENT, ht.HT_SIZE_PERCENT, 1, 1))
    :commence()

window:root():add_child(text)
local closeConnection = window:on_close_request(function()
    window:close()
    backend:destroy()
end)

local timer
local cancelledTimer
local callbackThread = coroutine.create(function()
    cancelledTimer = backend:add_timer(10000, function()
        return cancelledTimer
    end)
    cancelledTimer:cancel()
    timer = backend:add_timer(250, function()
        window:close()
        backend:destroy()
    end)
end)
assert(coroutine.resume(callbackThread))
assert(timer and closeConnection:connected())

window:open()
backend:enter_loop()

assert(not pcall(function()
    backend:get_outputs()
end))
assert(not pcall(function()
    window:open()
end))
