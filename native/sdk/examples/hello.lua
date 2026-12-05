-- SPDX-License-Identifier: GPL-2.0-only
local mp = require('minpocket')
local app <close> = mp.open(false)
app:subscribe('system.*')
app:tray_text(0, 'Lua', true)
local dirty = true
while true do
    local event = app:poll(250)
    if event and event.type == mp.QUIT then break end
    if event and event.type == mp.FOCUS then dirty = true end
    if event and event.type == mp.INPUT then
        print(string.format('input=%d,%d,%d', event.a, event.b, event.c))
        io.stdout:flush()
        if event.a == 1 and event.b == 304 and event.c == 1 then app:home() end
    end
    if dirty and app:begin_frame() then
        app:clear(0x24283b)
        app:rect(80, 120, 800, 480, 0x414868)
        app:rect(120, 160, 720, 80, 0x7dcfff)
        app:rect(120, 280, 480, 40, 0x7aa2f7)
        app:rect(120, 360, 640, 40, 0x9d7cd8)
        app:text(130, 185, 30, "MinPocket / Lua", 0x24283b)
        app:text(120, 460, 21, "B returns Home. Double-tap M switches apps.", 0xc0caf5)
        dirty = app:present() ~= 0
    end
end
