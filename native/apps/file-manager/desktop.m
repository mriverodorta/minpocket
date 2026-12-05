// SPDX-License-Identifier: GPL-2.0-only
#import <Cocoa/Cocoa.h>
#include "browser.h"
#include <stdint.h>

@interface BrowserView : NSView
- (instancetype)initWithBrowser:(struct fm_browser *)browser;
@end

@implementation BrowserView {
    struct fm_browser *_browser;
    NSTimer *_keyboardTimer;
    BOOL _shift;
    uint32_t _pixels[FM_WIDTH * FM_HEIGHT];
}

- (instancetype)initWithBrowser:(struct fm_browser *)browser
{
    self = [super initWithFrame:NSMakeRect(0, 0, FM_WIDTH, FM_HEIGHT)];
    if (self)
        _browser = browser;
    return self;
}

- (BOOL)acceptsFirstResponder { return YES; }

- (void)drawRect:(NSRect)dirty
{
    (void)dirty;
    if (fm_render(_browser, _pixels))
        return;
    CGColorSpaceRef color = CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, _pixels, sizeof _pixels, NULL);
    CGImageRef frame = CGImageCreate(FM_WIDTH, FM_HEIGHT, 8, 32, FM_WIDTH * 4, color,
                                    kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst,
                                    provider, NULL, false, kCGRenderingIntentDefault);
    CGContextRef context = [NSGraphicsContext currentContext].CGContext;
    CGContextSetInterpolationQuality(context, kCGInterpolationNone);
    CGContextDrawImage(context, NSRectToCGRect(self.bounds), frame);
    CGImageRelease(frame);
    CGDataProviderRelease(provider);
    CGColorSpaceRelease(color);
}

static uint64_t keyboard_ms(void)
{
    return (uint64_t)(NSProcessInfo.processInfo.systemUptime * 1000);
}

static int desktop_keyboard_key(NSEvent *event)
{
    if (event.keyCode == 36 || event.keyCode == 76)
        return event.modifierFlags & NSEventModifierFlagControl ? MP_KB_START : MP_KB_A;
    NSString *chars = event.charactersIgnoringModifiers.lowercaseString;
    if (!chars.length)
        return -1;
    switch ([chars characterAtIndex:0]) {
    case NSLeftArrowFunctionKey: return MP_KB_LEFT;
    case NSRightArrowFunctionKey: return MP_KB_RIGHT;
    case NSUpArrowFunctionKey: return MP_KB_UP;
    case NSDownArrowFunctionKey: return MP_KB_DOWN;
    case NSPageUpFunctionKey: return MP_KB_L;
    case NSPageDownFunctionKey: return MP_KB_R;
    case ' ': return MP_KB_R2;
    case 27: case 'b': return MP_KB_B;
    case NSDeleteCharacter: case 'x': return MP_KB_X;
    case 'y': return MP_KB_Y;
    case 'v': return MP_KB_SELECT;
    default: return -1;
    }
}

- (void)scheduleKeyboard
{
    [_keyboardTimer invalidate];
    _keyboardTimer = nil;
    mp_keyboard *keyboard = fm_keyboard(_browser);
    int wait = mp_keyboard_wait(keyboard, keyboard_ms());
    if (wait >= 0) {
        __weak BrowserView *view = self;
        _keyboardTimer = [NSTimer scheduledTimerWithTimeInterval:(MAX(wait, 1) / 1000.0)
            repeats:NO block:^(NSTimer *timer) {
                (void)timer;
                BrowserView *current = view;
                if (current) {
                    mp_keyboard_tick(fm_keyboard(current->_browser), keyboard_ms());
                    [current setNeedsDisplay:YES];
                    [current scheduleKeyboard];
                }
            }];
    }
    [self setNeedsDisplay:YES];
}

- (void)keyUp:(NSEvent *)event
{
    int key = desktop_keyboard_key(event);
    mp_keyboard *keyboard = fm_keyboard(_browser);
    if (mp_keyboard_active(keyboard) && key >= 0) {
        /* Return can be released after the user releases Control. */
        if (event.keyCode == 36 || event.keyCode == 76) {
            mp_keyboard_input(keyboard, MP_KB_A, false, keyboard_ms());
            mp_keyboard_input(keyboard, MP_KB_START, false, keyboard_ms());
        } else {
            mp_keyboard_input(keyboard, key, false, keyboard_ms());
        }
        [self scheduleKeyboard];
    }
}

- (void)flagsChanged:(NSEvent *)event
{
    BOOL down = !!(event.modifierFlags & NSEventModifierFlagShift);
    if (down != _shift) {
        _shift = down;
        mp_keyboard_input(fm_keyboard(_browser), MP_KB_L2, down, keyboard_ms());
        [self scheduleKeyboard];
    }
}

- (BOOL)resignFirstResponder
{
    mp_keyboard_suspend(fm_keyboard(_browser));
    [_keyboardTimer invalidate];
    _keyboardTimer = nil;
    _shift = NO;
    return [super resignFirstResponder];
}

- (void)keyDown:(NSEvent *)event
{
    mp_keyboard *keyboard = fm_keyboard(_browser);
    if (mp_keyboard_active(keyboard)) {
        int key = desktop_keyboard_key(event);
        if (key >= 0 && !event.isARepeat) {
            mp_keyboard_input(keyboard, key, true, keyboard_ms());
            [self scheduleKeyboard];
        }
        return;
    }
    NSString *chars = event.charactersIgnoringModifiers.lowercaseString;
    if (!chars.length)
        return;
    enum fm_action action;
    switch ([chars characterAtIndex:0]) {
    case NSUpArrowFunctionKey: action = FM_UP; break;
    case NSDownArrowFunctionKey: action = FM_DOWN; break;
    case NSLeftArrowFunctionKey: action = FM_NAME_LEFT; break;
    case NSPageUpFunctionKey: action = FM_PREVIOUS; break;
    case NSRightArrowFunctionKey: action = FM_NAME_RIGHT; break;
    case NSPageDownFunctionKey: action = FM_NEXT; break;
    case '\r': case NSEnterCharacter: case 'a': action = FM_OPEN; break;
    case 27: case NSDeleteCharacter: case 'b': action = FM_BACK; break;
    case '\t': case 's': action = FM_STORAGE; break;
    case 'x': action = FM_MARK; break;
    case 'l': action = FM_LEFT_PANE; break;
    case 'r': action = FM_RIGHT_PANE; break;
    case 'e': action = FM_EXIT; break;
    case 'y': action = FM_ACTIONS; break;
    default: [super keyDown:event]; return;
    }
    if (fm_key(_browser, action))
        [self.window close];
    else
        [self setNeedsDisplay:YES];
}
@end

@interface BrowserDelegate : NSObject <NSApplicationDelegate>
@end
@implementation BrowserDelegate
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender
{
    (void)sender;
    return YES;
}
@end

int main(int argc, char **argv)
{
    @autoreleasepool {
        const char *root = argc > 1 ? argv[1] : getenv("HOME");
        struct fm_browser *browser = fm_open(root, argc > 2 ? argv[2] : NULL, argc > 3 ? argv[3] : NULL);
        if (!browser)
            return 1;
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        BrowserDelegate *delegate = [BrowserDelegate new];
        app.delegate = delegate;
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, FM_WIDTH, FM_HEIGHT)
            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                      NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
            backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        window.title = @"MinPocket File Manager";
        [window setContentAspectRatio:NSMakeSize(FM_WIDTH, FM_HEIGHT)];
        [window setContentMinSize:NSMakeSize(480, 360)];
        BrowserView *view = [[BrowserView alloc] initWithBrowser:browser];
        window.contentView = view;
        [window makeFirstResponder:view];
        [window center];
        [window makeKeyAndOrderFront:nil];
        [app activateIgnoringOtherApps:YES];
        [app run];
        fm_close(browser);
    }
    return 0;
}
