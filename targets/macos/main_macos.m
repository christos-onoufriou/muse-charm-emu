#import <Cocoa/Cocoa.h>
#import <mach/mach_time.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "board_config.h"
#include "hal/charm_hal.h"
#include "app/charm_app.h"
#include "macos_audio.h"

/* ============================================================================
 * Shared Emulator Context (bridges LVGL/HAL C callbacks <-> Cocoa UI)
 * ========================================================================== */

typedef struct {
    uint8_t  rgba_fb[CHARM_DISP_HOR_RES * CHARM_DISP_VER_RES * 4];
    bool     fb_dirty;

    charm_touch_state_t  touch;
    charm_button_state_t btn;
    charm_power_info_t   power;
    uint8_t              backlight_pct;

    /* Haptic visual feedback state */
    int      shake_frames;
    int      shake_amp;
    char     last_haptic[24];
    uint32_t haptic_badge_until;

    /* Clock mode (real mach clock in GUI, deterministic virtual clock in --snapshot) */
    bool     use_virtual_clock;
    uint32_t virtual_ms;
    uint64_t start_ns;
} macos_emu_ctx_t;

static macos_emu_ctx_t g_ctx;

static uint64_t monotonic_ns(void) {
    static mach_timebase_info_data_t tb = {0};
    if (tb.denom == 0) {
        mach_timebase_info(&tb);
    }
    return (mach_absolute_time() * tb.numer) / tb.denom;
}

static uint32_t hal_millis(void *user_ctx) {
    macos_emu_ctx_t *c = (macos_emu_ctx_t *)user_ctx;
    if (c->use_virtual_clock) {
        return c->virtual_ms;
    }
    return (uint32_t)((monotonic_ns() - c->start_ns) / 1000000ULL);
}

static void hal_display_flush(const uint16_t *rgb565_buf,
                              int32_t x1, int32_t y1,
                              int32_t x2, int32_t y2,
                              void *user_ctx) {
    macos_emu_ctx_t *c = (macos_emu_ctx_t *)user_ctx;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 >= CHARM_DISP_HOR_RES) x2 = CHARM_DISP_HOR_RES - 1;
    if (y2 >= CHARM_DISP_VER_RES) y2 = CHARM_DISP_VER_RES - 1;

    const uint16_t *src = rgb565_buf;
    for (int32_t y = y1; y <= y2; y++) {
        uint8_t *dst = &c->rgba_fb[(y * CHARM_DISP_HOR_RES + x1) * 4];
        for (int32_t x = x1; x <= x2; x++) {
            uint16_t px = *src++;
            uint8_t r5 = (uint8_t)((px >> 11) & 0x1F);
            uint8_t g6 = (uint8_t)((px >> 5)  & 0x3F);
            uint8_t b5 = (uint8_t)(px & 0x1F);
            *dst++ = (uint8_t)((r5 << 3) | (r5 >> 2));
            *dst++ = (uint8_t)((g6 << 2) | (g6 >> 4));
            *dst++ = (uint8_t)((b5 << 3) | (b5 >> 2));
            *dst++ = 255;
        }
    }
    c->fb_dirty = true;
}

static void hal_display_set_backlight(uint8_t percent, void *user_ctx) {
    macos_emu_ctx_t *c = (macos_emu_ctx_t *)user_ctx;
    c->backlight_pct = percent;
}

static void hal_touch_read(charm_touch_state_t *out, void *user_ctx) {
    macos_emu_ctx_t *c = (macos_emu_ctx_t *)user_ctx;
    *out = c->touch;
}

static void hal_button_read(charm_button_state_t *out, void *user_ctx) {
    macos_emu_ctx_t *c = (macos_emu_ctx_t *)user_ctx;
    *out = c->btn;
}

static void hal_haptic_trigger(charm_haptic_pattern_t pattern, void *user_ctx) {
    macos_emu_ctx_t *c = (macos_emu_ctx_t *)user_ctx;
    const char *name = "TICK";
    int frames = 4;
    int amp = 2;

    switch (pattern) {
        case CHARM_HAPTIC_TICK:   name = "TICK";   frames = 3; amp = 2; break;
        case CHARM_HAPTIC_TAP:    name = "TAP";    frames = 4; amp = 3; break;
        case CHARM_HAPTIC_UNLOCK: name = "UNLOCK"; frames = 8; amp = 4; break;
        case CHARM_HAPTIC_LISTEN: name = "LISTEN"; frames = 5; amp = 3; break;
        case CHARM_HAPTIC_ALERT:  name = "ALERT";  frames = 8; amp = 5; break;
        case CHARM_HAPTIC_POP:    name = "POP";    frames = 4; amp = 3; break;
    }

    c->shake_frames = frames;
    c->shake_amp = amp;
    snprintf(c->last_haptic, sizeof(c->last_haptic), "%s", name);
    c->haptic_badge_until = hal_millis(user_ctx) + 750;
}

static void hal_power_read(charm_power_info_t *out, void *user_ctx) {
    macos_emu_ctx_t *c = (macos_emu_ctx_t *)user_ctx;
    *out = c->power;
}

static void hal_log_line(const char *tag, const char *msg, void *user_ctx) {
    (void)user_ctx;
    fprintf(stderr, "[%s] %s\n", tag, msg);
}

static charm_hal_t make_macos_hal(bool enable_audio) {
    charm_hal_t hal = {
        .display_flush         = hal_display_flush,
        .display_set_backlight = hal_display_set_backlight,
        .touch_read            = hal_touch_read,
        .button_read           = hal_button_read,
        .haptic_trigger        = hal_haptic_trigger,
        .power_read            = hal_power_read,
        .millis                = hal_millis,
        .log_line              = hal_log_line,
        .user_ctx              = &g_ctx,
    };
    if (enable_audio) {
        macos_audio_fill_hal(&hal.audio);
    }
    return hal;
}

/* ============================================================================
 * PNG Export Helper (Raw OLED Framebuffer)
 * ========================================================================== */

static bool save_oled_png(const char *path) {
    @autoreleasepool {
        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc]
            initWithBitmapDataPlanes:NULL
                          pixelsWide:CHARM_DISP_HOR_RES
                          pixelsHigh:CHARM_DISP_VER_RES
                       bitsPerSample:8
                     samplesPerPixel:4
                            hasAlpha:YES
                            isPlanar:NO
                      colorSpaceName:NSCalibratedRGBColorSpace
                         bytesPerRow:CHARM_DISP_HOR_RES * 4
                        bitsPerPixel:32];
        if (!rep) return false;
        memcpy([rep bitmapData], g_ctx.rgba_fb, sizeof(g_ctx.rgba_fb));
        NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        if (!png) return false;
        NSString *nsPath = [NSString stringWithUTF8String:path];
        return [png writeToFile:nsPath atomically:YES];
    }
}

/* ============================================================================
 * Custom Hardware Shell Cocoa View
 * ========================================================================== */

static const CGFloat kScale = 1.5;

@interface CharmHardwareView : NSView
@property (nonatomic, assign) BOOL draggingTouch;
@property (nonatomic, assign) BOOL draggingSideBtn;
- (NSRect)oledRect;
- (NSRect)sideButtonRect;
@end

@implementation CharmHardwareView

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }

- (NSRect)shellRect {
    CGFloat oledW = CHARM_DISP_HOR_RES * kScale;
    CGFloat oledH = CHARM_DISP_VER_RES * kScale;
    CGFloat padX  = 24.0;
    CGFloat padTop = 34.0;
    CGFloat padBot = 26.0;
    CGFloat w = oledW + padX * 2.0;
    CGFloat h = oledH + padTop + padBot;
    CGFloat x = (self.bounds.size.width - w) * 0.5 - 6.0;
    CGFloat y = 52.0;
    return NSMakeRect(x, y, w, h);
}

- (NSRect)oledRect {
    NSRect shell = [self shellRect];
    CGFloat oledW = CHARM_DISP_HOR_RES * kScale;
    CGFloat oledH = CHARM_DISP_VER_RES * kScale;
    return NSMakeRect(shell.origin.x + 24.0, shell.origin.y + 34.0, oledW, oledH);
}

- (NSRect)sideButtonRect {
    NSRect shell = [self shellRect];
    return NSMakeRect(NSMaxX(shell) - 2.0, shell.origin.y + shell.size.height * 0.34, 15.0, 74.0);
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    CGContextRef cg = [[NSGraphicsContext currentContext] CGContext];

    /* Desk backdrop */
    [[NSColor colorWithRed:0.06 green:0.07 blue:0.10 alpha:1.0] setFill];
    NSRectFill(self.bounds);

    /* Haptic micro-shake offset */
    CGFloat shakeX = 0.0;
    if (g_ctx.shake_frames > 0) {
        shakeX = (g_ctx.shake_frames % 2 == 0) ? g_ctx.shake_amp : -g_ctx.shake_amp;
        g_ctx.shake_frames--;
    }

    CGContextSaveGState(cg);
    CGContextTranslateCTM(cg, shakeX, 0.0);

    NSRect shell = [self shellRect];
    NSRect oled  = [self oledRect];
    NSRect sbtn  = [self sideButtonRect];

    /* Keychain metal loop at top */
    NSRect loopRect = NSMakeRect(NSMidX(shell) - 26.0, shell.origin.y - 34.0, 52.0, 46.0);
    NSBezierPath *loopPath = [NSBezierPath bezierPathWithRoundedRect:loopRect xRadius:24.0 yRadius:24.0];
    [loopPath setLineWidth:7.0];
    [[NSColor colorWithRed:0.32 green:0.35 blue:0.42 alpha:1.0] setStroke];
    [loopPath stroke];

    /* Physical Side Power / Fingerprint Button */
    NSBezierPath *btnPath = [NSBezierPath bezierPathWithRoundedRect:sbtn xRadius:5.0 yRadius:5.0];
    if (g_ctx.btn.side_pressed || g_ctx.btn.fingerprint_touched) {
        [[NSColor colorWithRed:0.22 green:0.74 blue:0.97 alpha:1.0] setFill];
    } else {
        [[NSColor colorWithRed:0.26 green:0.29 blue:0.36 alpha:1.0] setFill];
    }
    [btnPath fill];
    [[NSColor colorWithWhite:1.0 alpha:0.22] setStroke];
    [btnPath setLineWidth:1.0];
    [btnPath stroke];

    /* Outer Charm Hardware Body */
    NSBezierPath *shellPath = [NSBezierPath bezierPathWithRoundedRect:shell xRadius:52.0 yRadius:52.0];
    [[NSColor colorWithRed:0.13 green:0.15 blue:0.19 alpha:1.0] setFill];
    [shellPath fill];

    /* Subtle metallic rim highlight */
    [shellPath setLineWidth:2.0];
    [[NSColor colorWithWhite:1.0 alpha:0.14] setStroke];
    [shellPath stroke];

    /* Top front camera dot + mic pinhole */
    NSRect camRect = NSMakeRect(NSMidX(shell) - 4.5, shell.origin.y + 13.0, 9.0, 9.0);
    [[NSColor colorWithRed:0.05 green:0.06 blue:0.09 alpha:1.0] setFill];
    [[NSBezierPath bezierPathWithOvalInRect:camRect] fill];
    NSRect lensDot = NSMakeRect(NSMidX(shell) - 1.5, shell.origin.y + 16.0, 3.0, 3.0);
    [[NSColor colorWithRed:0.20 green:0.35 blue:0.55 alpha:0.85] setFill];
    [[NSBezierPath bezierPathWithOvalInRect:lensDot] fill];

    /* Recessed OLED Bezel Glass */
    NSRect glassRect = NSInsetRect(oled, -4.0, -4.0);
    CGFloat oledRadius = CHARM_DISP_CORNER_RADIUS * kScale;
    NSBezierPath *glassPath = [NSBezierPath bezierPathWithRoundedRect:glassRect xRadius:oledRadius + 3.0 yRadius:oledRadius + 3.0];
    [[NSColor blackColor] setFill];
    [glassPath fill];

    /* Draw Live LVGL RGB565->RGBA Framebuffer clipped to rounded OLED */
    CGContextSaveGState(cg);
    NSBezierPath *clipPath = [NSBezierPath bezierPathWithRoundedRect:oled xRadius:oledRadius yRadius:oledRadius];
    [clipPath addClip];

    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef provider = CGDataProviderCreateWithData(
        NULL, g_ctx.rgba_fb, sizeof(g_ctx.rgba_fb), NULL);
    CGImageRef img = CGImageCreate(
        CHARM_DISP_HOR_RES, CHARM_DISP_VER_RES,
        8, 32, CHARM_DISP_HOR_RES * 4,
        cs,
        kCGBitmapByteOrder32Big | kCGImageAlphaPremultipliedLast,
        provider, NULL, false, kCGRenderingIntentDefault);

    if (img) {
        /* Flip vertically for isFlipped=YES view */
        CGContextSaveGState(cg);
        CGContextTranslateCTM(cg, oled.origin.x, oled.origin.y + oled.size.height);
        CGContextScaleCTM(cg, 1.0, -1.0);
        CGContextSetInterpolationQuality(cg, kCGInterpolationNone);
        CGContextDrawImage(cg, CGRectMake(0, 0, oled.size.width, oled.size.height), img);
        CGContextRestoreGState(cg);
        CGImageRelease(img);
    }
    CGDataProviderRelease(provider);
    CGColorSpaceRelease(cs);
    CGContextRestoreGState(cg);

    /* Subtle glass inner border */
    [clipPath setLineWidth:1.0];
    [[NSColor colorWithWhite:1.0 alpha:0.08] setStroke];
    [clipPath stroke];

    /* Haptic indicator pill beside side button */
    uint32_t now = hal_millis(&g_ctx);
    if (now < g_ctx.haptic_badge_until) {
        NSDictionary *hAttrs = @{
            NSFontAttributeName: [NSFont monospacedSystemFontOfSize:10 weight:NSFontWeightBold],
            NSForegroundColorAttributeName: [NSColor colorWithRed:0.22 green:0.74 blue:0.97 alpha:0.95]
        };
        NSString *badge = [NSString stringWithFormat:@"~ %s", g_ctx.last_haptic];
        [badge drawAtPoint:NSMakePoint(NSMaxX(sbtn) + 6.0, NSMidY(sbtn) - 6.0) withAttributes:hAttrs];
    }

    CGContextRestoreGState(cg);

    /* Footer live audio telemetry + controls legend */
    charm_audio_status_t ast = {0};
    charm_app_get_audio_status(&ast);

    NSDictionary *titleAttrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold],
        NSForegroundColorAttributeName: [NSColor colorWithWhite:0.82 alpha:1.0]
    };
    NSDictionary *subAttrs = @{
        NSFontAttributeName: [NSFont monospacedSystemFontOfSize:10.5 weight:NSFontWeightRegular],
        NSForegroundColorAttributeName: [NSColor colorWithWhite:0.55 alpha:1.0]
    };
    NSDictionary *audAttrs = @{
        NSFontAttributeName: [NSFont monospacedSystemFontOfSize:10 weight:NSFontWeightMedium],
        NSForegroundColorAttributeName: ast.vad_active
            ? [NSColor colorWithRed:0.20 green:0.83 blue:0.60 alpha:1.0]
            : [NSColor colorWithWhite:0.68 alpha:1.0]
    };

    CGFloat footY = NSMaxY(shell) + 14.0;
    NSString *line1 = [NSString stringWithFormat:@"%s  •  LVGL 9.2 + 16kHz PCM Audio HAL", CHARM_BOARD_NAME];
    NSSize s1 = [line1 sizeWithAttributes:titleAttrs];
    [line1 drawAtPoint:NSMakePoint((self.bounds.size.width - s1.width) * 0.5, footY) withAttributes:titleAttrs];

    /* Live Mic RMS meter bar + VAD/Mute/Echo badges */
    CGFloat barW = 130.0;
    CGFloat barH = 7.0;
    CGFloat barX = (self.bounds.size.width - 330.0) * 0.5;
    CGFloat barY = footY + 21.0;

    NSString *micTag = ast.mic_muted ? @"MIC MUTED" : (ast.mic_available ? @"MIC LIVE" : @"MIC OFF");
    [micTag drawAtPoint:NSMakePoint(barX, barY - 3.0) withAttributes:audAttrs];

    NSRect trackRect = NSMakeRect(barX + 68.0, barY, barW, barH);
    [[NSColor colorWithWhite:1.0 alpha:0.12] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:trackRect xRadius:3.5 yRadius:3.5] fill];

    uint8_t lvl = ast.is_playing ? ast.spk_rms : ast.mic_rms;
    CGFloat fillW = (barW * lvl) / 100.0;
    if (fillW > 2.0) {
        NSRect fillRect = NSMakeRect(trackRect.origin.x, trackRect.origin.y, fillW, barH);
        if (ast.is_playing) {
            [[NSColor colorWithRed:0.20 green:0.83 blue:0.60 alpha:1.0] setFill];
        } else if (ast.vad_active) {
            [[NSColor colorWithRed:0.98 green:0.44 blue:0.52 alpha:1.0] setFill];
        } else {
            [[NSColor colorWithRed:0.22 green:0.74 blue:0.97 alpha:1.0] setFill];
        }
        [[NSBezierPath bezierPathWithRoundedRect:fillRect xRadius:3.5 yRadius:3.5] fill];
    }

    NSString *flags = [NSString stringWithFormat:@"VAD:%s  ECHO:%s",
                       ast.vad_active ? "ON " : "OFF",
                       ast.echo_enabled ? "ON" : "OFF"];
    [flags drawAtPoint:NSMakePoint(NSMaxX(trackRect) + 12.0, barY - 3.0) withAttributes:audAttrs];

    NSString *line2 = @"[Space] Side Btn / PTT   [F] Fingerprint   [T] Theme   [G] Fidget";
    NSSize s2 = [line2 sizeWithAttributes:subAttrs];
    [line2 drawAtPoint:NSMakePoint((self.bounds.size.width - s2.width) * 0.5, footY + 37.0) withAttributes:subAttrs];

    NSString *line3 = @"[M] Mute Mic   [E] Voice Echo   [L] Lock   [C] Charge   [S] Save PNG";
    NSSize s3 = [line3 sizeWithAttributes:subAttrs];
    [line3 drawAtPoint:NSMakePoint((self.bounds.size.width - s3.width) * 0.5, footY + 53.0) withAttributes:subAttrs];
}

- (void)updateTouchWithPoint:(NSPoint)pt pressed:(BOOL)pressed {
    NSRect oled = [self oledRect];
    if (pressed) {
        int16_t lx = (int16_t)((pt.x - oled.origin.x) / kScale);
        int16_t ly = (int16_t)((pt.y - oled.origin.y) / kScale);
        if (lx < 0) lx = 0;
        if (ly < 0) ly = 0;
        if (lx >= CHARM_DISP_HOR_RES) lx = CHARM_DISP_HOR_RES - 1;
        if (ly >= CHARM_DISP_VER_RES) ly = CHARM_DISP_VER_RES - 1;
        g_ctx.touch.x = lx;
        g_ctx.touch.y = ly;
        g_ctx.touch.pressed = true;
    } else {
        g_ctx.touch.pressed = false;
    }
}

- (void)mouseDown:(NSEvent *)event {
    NSPoint pt = [self convertPoint:event.locationInWindow fromView:nil];
    NSRect sbtn = NSInsetRect([self sideButtonRect], -8.0, -8.0);
    if (NSPointInRect(pt, sbtn)) {
        self.draggingSideBtn = YES;
        g_ctx.btn.side_pressed = true;
        g_ctx.btn.fingerprint_touched = true;
        [self setNeedsDisplay:YES];
        return;
    }
    if (NSPointInRect(pt, [self oledRect])) {
        self.draggingTouch = YES;
        [self updateTouchWithPoint:pt pressed:YES];
    }
}

- (void)mouseDragged:(NSEvent *)event {
    if (self.draggingTouch) {
        NSPoint pt = [self convertPoint:event.locationInWindow fromView:nil];
        [self updateTouchWithPoint:pt pressed:YES];
    }
}

- (void)mouseUp:(NSEvent *)event {
    (void)event;
    if (self.draggingSideBtn) {
        self.draggingSideBtn = NO;
        g_ctx.btn.side_pressed = false;
        g_ctx.btn.fingerprint_touched = false;
        [self setNeedsDisplay:YES];
    }
    if (self.draggingTouch) {
        self.draggingTouch = NO;
        g_ctx.touch.pressed = false;
    }
}

- (void)keyDown:(NSEvent *)event {
    if (event.isARepeat) return;
    NSString *chars = [event.charactersIgnoringModifiers lowercaseString];
    if (chars.length == 0) return;
    unichar ch = [chars characterAtIndex:0];

    switch (ch) {
        case ' ':
            g_ctx.btn.side_pressed = true;
            g_ctx.btn.fingerprint_touched = true;
            break;
        case 'f':
            g_ctx.btn.fingerprint_touched = true;
            break;
        case 't':
            charm_app_trigger_event(CHARM_EVT_CYCLE_THEME);
            break;
        case 'g':
            if (charm_app_get_state() == CHARM_STATE_FIDGET) {
                charm_app_trigger_event(CHARM_EVT_EXIT_FIDGET);
            } else {
                charm_app_trigger_event(CHARM_EVT_OPEN_FIDGET);
            }
            break;
        case 'l':
            if (charm_app_get_state() == CHARM_STATE_LOCKED) {
                charm_app_trigger_event(CHARM_EVT_UNLOCK);
            } else {
                charm_app_trigger_event(CHARM_EVT_LOCK);
            }
            break;
        case 'c':
            g_ctx.power.charging = !g_ctx.power.charging;
            break;
        case 'm':
            charm_app_toggle_mic_mute();
            [self setNeedsDisplay:YES];
            break;
        case 'e':
            charm_app_toggle_echo();
            [self setNeedsDisplay:YES];
            break;
        case 's': {
            mkdir("snapshots", 0755);
            char path[128];
            snprintf(path, sizeof(path), "snapshots/charm_%u.png", hal_millis(&g_ctx));
            if (save_oled_png(path)) {
                fprintf(stderr, "[MACOS] Saved OLED snapshot to %s\n", path);
            }
            break;
        }
        default:
            break;
    }
}

- (void)keyUp:(NSEvent *)event {
    NSString *chars = [event.charactersIgnoringModifiers lowercaseString];
    if (chars.length == 0) return;
    unichar ch = [chars characterAtIndex:0];
    if (ch == ' ') {
        g_ctx.btn.side_pressed = false;
        g_ctx.btn.fingerprint_touched = false;
    } else if (ch == 'f') {
        g_ctx.btn.fingerprint_touched = false;
    }
}

@end

/* ============================================================================
 * App Delegate (60 Hz LVGL tick loop)
 * ========================================================================== */

@interface CharmAppDelegate : NSObject <NSApplicationDelegate>
@property (nonatomic, strong) NSWindow *window;
@property (nonatomic, strong) CharmHardwareView *view;
@property (nonatomic, strong) NSTimer *tickTimer;
@end

@implementation CharmAppDelegate

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    CGFloat winW = CHARM_DISP_HOR_RES * kScale + 140.0;
    CGFloat winH = CHARM_DISP_VER_RES * kScale + 215.0;

    NSRect frame = NSMakeRect(0, 0, winW, winH);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;
    self.window = [[NSWindow alloc] initWithContentRect:frame
                                              styleMask:style
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    [self.window setTitle:@"Muse Charm Emulator (ESP32-Portable LVGL 9)"];
    [self.window center];
    [self.window setBackgroundColor:[NSColor colorWithRed:0.06 green:0.07 blue:0.10 alpha:1.0]];

    self.view = [[CharmHardwareView alloc] initWithFrame:frame];
    [self.window setContentView:self.view];
    [self.window makeFirstResponder:self.view];
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];

    self.tickTimer = [NSTimer scheduledTimerWithTimeInterval:(1.0 / 60.0)
                                                      target:self
                                                    selector:@selector(onTick:)
                                                    userInfo:nil
                                                     repeats:YES];
}

- (void)onTick:(NSTimer *)timer {
    (void)timer;
    charm_app_tick();
    /* Refresh continuously so the live mic meter & LVGL frames stay crisp */
    g_ctx.fb_dirty = false;
    [self.view setNeedsDisplay:YES];
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    (void)notification;
    macos_audio_shutdown();
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return YES;
}

@end

/* ============================================================================
 * Headless Snapshot Verification Mode (--snapshot <dir>)
 * ========================================================================== */

static void step_virtual_ms(uint32_t ms) {
    uint32_t step = 16;
    for (uint32_t elapsed = 0; elapsed < ms; elapsed += step) {
        g_ctx.virtual_ms += step;
        charm_app_tick();
    }
}

static int run_snapshot_suite(const char *out_dir) {
    mkdir(out_dir, 0755);
    g_ctx.use_virtual_clock = true;
    g_ctx.virtual_ms = 0;

    charm_hal_t hal = make_macos_hal(false);
    if (!charm_app_init(&hal)) {
        fprintf(stderr, "Failed to init charm_app\n");
        return 1;
    }

    char path[256];

    /* 1. Lock screen with biometric ring partially filled */
    g_ctx.btn.fingerprint_touched = true;
    step_virtual_ms(260);
    snprintf(path, sizeof(path), "%s/01_locked.png", out_dir);
    save_oled_png(path);

    /* Finish unlocking -> IDLE (Aurora) */
    step_virtual_ms(300);
    g_ctx.btn.fingerprint_touched = false;
    step_virtual_ms(400);
    snprintf(path, sizeof(path), "%s/02_idle_aurora.png", out_dir);
    save_oled_png(path);

    /* 3. Listening state */
    charm_app_trigger_event(CHARM_EVT_PTT_START);
    step_virtual_ms(450);
    snprintf(path, sizeof(path), "%s/03_listening.png", out_dir);
    save_oled_png(path);

    /* 4. Thinking state */
    charm_app_trigger_event(CHARM_EVT_PTT_END);
    step_virtual_ms(450);
    snprintf(path, sizeof(path), "%s/04_thinking.png", out_dir);
    save_oled_png(path);

    /* 5. Speaking state in Solaris theme */
    charm_app_set_theme(CHARM_THEME_SOLARIS);
    step_virtual_ms(1500);
    snprintf(path, sizeof(path), "%s/05_speaking_solaris.png", out_dir);
    save_oled_png(path);

    /* 6. Fidget screen in Cyber theme */
    charm_app_set_theme(CHARM_THEME_CYBER);
    charm_app_trigger_event(CHARM_EVT_OPEN_FIDGET);
    step_virtual_ms(320);
    snprintf(path, sizeof(path), "%s/06_fidget_cyber.png", out_dir);
    save_oled_png(path);

    fprintf(stderr, "[SNAPSHOT] Wrote 6 verification PNGs to %s\n", out_dir);
    return 0;
}

/* ============================================================================
 * Main Entrypoint
 * ========================================================================== */

int main(int argc, const char *argv[]) {
    g_ctx = (macos_emu_ctx_t){0};
    g_ctx.start_ns             = monotonic_ns();
    g_ctx.backlight_pct        = 100;
    g_ctx.power.battery_pct    = 88;
    g_ctx.power.charging       = false;
    g_ctx.power.signal_bars    = 4;
    g_ctx.power.wifi_connected = true;
    g_ctx.power.ble_paired     = true;

    if (argc >= 3 && strcmp(argv[1], "--snapshot") == 0) {
        return run_snapshot_suite(argv[2]);
    }

    charm_hal_t hal = make_macos_hal(true);
    if (!charm_app_init(&hal)) {
        fprintf(stderr, "Failed to initialize Muse Charm firmware\n");
        return 1;
    }

    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        CharmAppDelegate *delegate = [[CharmAppDelegate alloc] init];
        [app setDelegate:delegate];
        [app run];
    }
    return 0;
}
