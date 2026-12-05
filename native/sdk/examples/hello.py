# SPDX-License-Identifier: GPL-2.0-only
from minpocket import App, FOCUS, INPUT, QUIT
with App() as app:
    app.subscribe("system.*")
    app.tray_text(0, "Py", True)
    dirty = True
    while True:
        event = app.poll(250)
        if event and event.type == QUIT:
            break
        if event and event.type == FOCUS:
            dirty = True
        if event and event.type == INPUT:
            print(f"input={event.a},{event.b},{event.c}", flush=True)
            if (event.a, event.b, event.c) == (1, 304, 1):
                app.home()
        if dirty and app.begin_frame():
            app.clear(0x24283b)
            app.rect(80, 120, 800, 480, 0x414868)
            app.rect(120, 160, 720, 80, 0x7dcfff)
            app.rect(120, 280, 480, 40, 0x7aa2f7)
            app.rect(120, 360, 640, 40, 0x9d7cd8)
            app.text(130, 185, 30, "MinPocket / Python", 0x24283b)
            app.text(120, 460, 21, "B returns Home. Double-tap M switches apps.", 0xc0caf5)
            dirty = app.present() != 0
