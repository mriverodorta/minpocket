// SPDX-License-Identifier: GPL-2.0-only
use minpocket::{App, FOCUS, HEIGHT, INPUT, QUIT, WIDTH};
fn main() -> Result<(), minpocket::Error> {
    let mut app = App::open(false)?;
    app.subscribe("system.*")?;
    app.tray_text(0, "Rust", true)?;
    let mut dirty = true;
    loop {
        if let Some(e) = app.poll(250)? {
            if e.kind == QUIT {
                break;
            }
            if e.kind == FOCUS {
                dirty = true
            }
            if e.kind == INPUT {
                println!("input={},{},{}", e.a, e.b, e.c);
                if e.a == 1 && e.b == 304 && e.c == 1 {
                    app.home()?
                }
            }
        }
        if dirty {
            if let Some(mut frame) = app.frame() {
                let pixels = frame.pixels();
                pixels.fill(0x24283b);
                for (x, y, w, h, c) in [
                    (80, 120, 800, 480, 0x414868),
                    (120, 160, 720, 80, 0x7dcfff),
                    (120, 280, 480, 40, 0x7aa2f7),
                    (120, 360, 640, 40, 0x9d7cd8),
                ] {
                    for row in y..(y + h).min(HEIGHT) {
                        for col in x..(x + w).min(WIDTH) {
                            pixels[row * WIDTH + col] = c;
                        }
                    }
                }
                frame.text(130, 185, 30, "MinPocket / Rust", 0x24283b)?;
                frame.text(
                    120,
                    460,
                    21,
                    "B returns Home. Double-tap M switches apps.",
                    0xc0caf5,
                )?;
                frame.present()?;
                dirty = false;
            }
        }
    }
    Ok(())
}
