// Sapling: the macOS app.
#import <Cocoa/Cocoa.h>
#ifndef GNUSTEP
#import <QuartzCore/QuartzCore.h>
#import "ArchiveWindow.h"
#endif
#import "DevicesView.h"
#import "KeyboardView.h"
#include "../core/files.h"
#include "../core/roms.h"
#include "audio.h"
#include "emu.h"
#include "keymap.h"
#include <algorithm>
#include <cmath>

static Emu *emu;
// The machine's pixels are a little narrower than they are tall, as on a 4:3 television.
static const double kPixelAspect = 1.282 * Emu::H / Emu::W;

// How much of the black surround to show. A standard screen is 640 x 512, in the middle of 800 x 576.
enum Border { FullBorder, NarrowBorder, NoBorder };
static int border = NarrowBorder;
static NSSize shownSize() {
    return border == FullBorder ? NSMakeSize(Emu::W, Emu::H) : border == NarrowBorder ? NSMakeSize(672, 544) : NSMakeSize(640, 512);
}
static double shownAspect() { return shownSize().width * kPixelAspect / shownSize().height; }
// The height that gives a window of the usual size, whatever the border.
static double normalHeight() { return round(sqrt(Emu::W * kPixelAspect * Emu::H / shownAspect())); }

static std::string utf8(NSString *s) { return s ? std::string([s UTF8String]) : std::string(); }
static NSString *ns(const std::string &s) { return [NSString stringWithUTF8String:s.c_str()]; }

static NSInteger ask(NSString *title, NSString *text, NSArray<NSString *> *buttons) {
    NSAlert *a = [[NSAlert alloc] init];
    [a setMessageText:title];
    [a setInformativeText:text];
    for (NSString *b in buttons) [a addButtonWithTitle:b];
    return [a runModal] - NSAlertFirstButtonReturn;
}
static void tell(NSString *title, NSString *text) { ask(title, text, @[ @"OK" ]); }

// ---- the screen -----------------------------------------------------------

@interface ScreenView : NSView {
    std::vector<uint32_t> pixels;
    Screen::Area area;
    int pressedKey[128];
    int symbolCode;             // Mac key currently typing a symbol, which decides SHIFT itself
    KeyStroke symbol;
    BOOL capsWasOn;
#ifndef GNUSTEP
    CALayer *picture;
#endif
}
@property(nonatomic) BOOL games;            // keyboard by position rather than by character
@property(nonatomic) BOOL mouseStick;
@property(nonatomic) BOOL smooth;
@property(nonatomic, strong) KeyboardView *keyboard;
- (void)refresh;
- (NSBitmapImageRep *)snapshotWithBorder:(BOOL)border;
- (void)releaseKeys;
- (void)borderChanged;
@end

@protocol FileTarget
- (BOOL)openPath:(NSString *)path start:(BOOL)start;
- (void)breakPressed:(id)sender;
@end

@implementation ScreenView

- (instancetype)initWithFrame:(NSRect)r {
    if ((self = [super initWithFrame:r])) {
        for (int &k : pressedKey) k = Key::None;
        symbolCode = -1;
        capsWasOn = ([NSEvent modifierFlags] & NSEventModifierFlagCapsLock) != 0;
#ifndef GNUSTEP
        [self registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
        self.wantsLayer = YES;
        self.layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack);
        picture = [CALayer layer];
        // No fades between frames.
        picture.actions = @{@"contents" : [NSNull null], @"bounds" : [NSNull null], @"position" : [NSNull null],
                            @"contentsRect" : [NSNull null]};
        [self.layer addSublayer:picture];
        [self addTrackingArea:[[NSTrackingArea alloc]
                                  initWithRect:NSZeroRect
                                       options:NSTrackingMouseMoved | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
                                         owner:self
                                      userInfo:nil]];
#endif
    }
    return self;
}

- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)isOpaque { return YES; }

- (NSRect)pictureRect {
    NSRect b = [self bounds];
    double w = b.size.width, h = w / shownAspect();
    if (h > b.size.height) { h = b.size.height; w = h * shownAspect(); }
    return NSMakeRect((b.size.width - w) / 2, (b.size.height - h) / 2, w, h);
}

// The part of the picture to show. The 1 MHz screen modes sit 8 pixels to the right of the others.
- (NSRect)crop {
    NSSize z = shownSize();
    double x = (Emu::W - z.width) / 2;
    if (border != FullBorder && !area.empty() && area.x0 >= 88 && area.x1 > 720 && area.x1 <= 728) x += 8;
    return NSMakeRect(x, (Emu::H - z.height) / 2, z.width, z.height);       // central, so the same either way up
}

- (NSBitmapImageRep *)snapshotWithBorder:(BOOL)whole {
    if (pixels.empty()) return nil;
    Screen::Area a = area;
    if (whole || a.empty()) a = {0, 0, Emu::W, Emu::H};
    const int w = a.x1 - a.x0, h = a.y1 - a.y0;
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                                    pixelsWide:w
                                                                    pixelsHigh:h
                                                                 bitsPerSample:8
                                                               samplesPerPixel:3
                                                                      hasAlpha:NO
                                                                      isPlanar:NO
                                                                colorSpaceName:NSDeviceRGBColorSpace
                                                                   bytesPerRow:w * 3
                                                                  bitsPerPixel:24];
    unsigned char *d = [rep bitmapData];
    for (int y = a.y0; y < a.y1; y++)
        for (int x = a.x0; x < a.x1; x++) {
            uint32_t p = pixels[size_t(y) * Emu::W + x];
            *d++ = p >> 16; *d++ = p >> 8; *d++ = p;
        }
    [rep setSize:NSMakeSize(w * kPixelAspect, h)];
    return rep;
}

#ifdef GNUSTEP
- (void)drawRect:(NSRect)r {
    [[NSColor blackColor] set];
    NSRectFill([self bounds]);
    NSImage *im = [[NSImage alloc] initWithSize:NSMakeSize(Emu::W, Emu::H)];
    if (NSBitmapImageRep *rep = [self snapshotWithBorder:YES]) {
        [im addRepresentation:rep];
        [im drawInRect:[self pictureRect] fromRect:[self crop] operation:NSCompositeSourceOver fraction:1];
    }
}
- (void)refresh { if (emu->takeFrame(pixels, area)) [self setNeedsDisplay:YES]; }
- (void)borderChanged { [self setNeedsDisplay:YES]; }
#else
- (BOOL)wantsUpdateLayer { return YES; }
- (void)updateLayer {}
- (void)layout {
    [super layout];
    picture.frame = [self pictureRect];
}
- (void)cropPicture {
    NSRect c = [self crop];
    picture.contentsRect = CGRectMake(c.origin.x / Emu::W, c.origin.y / Emu::H, c.size.width / Emu::W, c.size.height / Emu::H);
}
- (void)borderChanged {
    [self cropPicture];
    picture.frame = [self pictureRect];
}
- (void)viewDidChangeBackingProperties {
    [super viewDidChangeBackingProperties];
    picture.contentsScale = self.window ? self.window.backingScaleFactor : 1;
}
- (void)refresh {
    if (!emu->takeFrame(pixels, area)) return;
    static CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CFDataRef data = CFDataCreate(NULL, reinterpret_cast<const UInt8 *>(pixels.data()), CFIndex(pixels.size() * 4));
    CGDataProviderRef provider = CGDataProviderCreateWithCFData(data);
    CGImageRef image = CGImageCreate(Emu::W, Emu::H, 8, 32, Emu::W * 4, space,
                                     CGBitmapInfo(uint32_t(kCGBitmapByteOrder32Little) | uint32_t(kCGImageAlphaNoneSkipFirst)),
                                     provider, NULL, false, kCGRenderingIntentDefault);
    picture.magnificationFilter = self.smooth ? kCAFilterLinear : kCAFilterNearest;
    picture.contents = (__bridge id)image;
    [self cropPicture];
    CGImageRelease(image);
    CGDataProviderRelease(provider);
    CFRelease(data);
}
#endif

// ---- keyboard ----

- (void)updateModifiers:(NSUInteger)flags {
    bool shift = (flags & NSEventModifierFlagShift) != 0, ctrl = (flags & NSEventModifierFlagControl) != 0;
    shift = shift || [self.keyboard shiftLatched];
    ctrl = ctrl || [self.keyboard ctrlLatched];
    if (symbolCode >= 0) { shift = symbol.shift; ctrl = ctrl || symbol.ctrl; }
    bool capsHeld = self.games && (flags & NSEventModifierFlagOption);
    BOOL games = self.games;
    emu->with([&](Machine &m) {
        m.keyEvent(Key::Shift, shift);
        m.keyEvent(Key::Ctrl, ctrl);
        if (games) m.keyEvent(Key::CapsLock, capsHeld);
    });
}

- (void)releaseKeys {
    for (int &k : pressedKey) k = Key::None;
    symbolCode = -1;
    emu->with([](Machine &m) { m.releaseAllKeys(); });
    [self.keyboard forgetModifiers];
}

- (void)keyDown:(NSEvent *)e {
    NSUInteger flags = [e modifierFlags];
    int code = [e keyCode];
    if ((flags & NSEventModifierFlagCommand) || [e isARepeat] || code < 0 || code > 127) return;
    if (code == 111) { [(id<FileTarget>)[NSApp delegate] breakPressed:nil]; return; }     // F12
    bool master = emu->model() == Model::Master, electron = false, caps = false;
    emu->with([&](Machine &m) { electron = m.isElectron(); caps = m.capsLed(); });

    int key = specialKey(code, master);
    if (key < 0 && self.games) key = positionKey(code);
    if (key < 0) {
        NSString *s = (flags & NSEventModifierFlagControl) ? [e charactersIgnoringModifiers] : [e characters];
        if ([s length] == 0) return;
        int c = [s characterAtIndex:0];
        bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        KeyStroke k = strokeFor(letter ? (c | 32) : c, electron);
        if (k.key < 0) return;
        key = k.key;
        if (electron && caps && c >= 'A' && c <= 'Z') {
            symbolCode = code;                          // SHIFT would turn it into lower case
            symbol = {key, false};
        } else if (letter || c == ' ') symbolCode = -1; // the real SHIFT key applies
        else { symbolCode = code; symbol = k; }
    }
    [self updateModifiers:flags];
    pressedKey[code] = key;
    emu->with([&](Machine &m) { m.keyEvent(key, true); });
}

- (void)keyUp:(NSEvent *)e {
    int code = [e keyCode];
    if (code < 0 || code > 127) return;
    int key = pressedKey[code];
    pressedKey[code] = Key::None;
    if (code == symbolCode) symbolCode = -1;
    bool still = false;
    for (int k : pressedKey) still = still || (k == key && key >= 0);
    if (!still) emu->with([&](Machine &m) { m.keyEvent(key, false); });
    [self.keyboard releaseModifiers];
    [self updateModifiers:[e modifierFlags]];
}

- (void)flagsChanged:(NSEvent *)e {
    NSUInteger flags = [e modifierFlags];
    // macOS doesn't report keys let go while Command is down, so let go of everything first.
    if (flags & NSEventModifierFlagCommand) { [self releaseKeys]; return; }
    BOOL caps = (flags & NSEventModifierFlagCapsLock) != 0;
    if (caps != capsWasOn) {
        capsWasOn = caps;
        // The Mac key locks; the BBC's just gets tapped.
        if (!self.games) {
            [self tapCaps:YES];
            [self performSelector:@selector(tapCapsUp) withObject:nil afterDelay:0.08];
            return;
        }
    }
    [self updateModifiers:flags];
}
- (void)tapCaps:(BOOL)down {
    bool on = down;
    emu->with([&](Machine &m) {
        if (m.isElectron()) m.keyEvent(Key::Shift, on);
        m.keyEvent(Key::CapsLock, on);
    });
}
- (void)tapCapsUp { [self tapCaps:NO]; }

// ---- mouse as analogue joystick ----

- (void)stick:(NSEvent *)e {
    if (!self.mouseStick) return;
    NSPoint p = [self convertPoint:[e locationInWindow] fromView:nil];
    NSRect r = [self pictureRect];
    float x = std::max(0.0, std::min(1.0, (p.x - r.origin.x) / r.size.width));
    float y = std::max(0.0, std::min(1.0, (p.y - r.origin.y) / r.size.height));
    emu->with([&](Machine &m) { m.joystick(0, 1 - x); m.joystick(1, y); });
}
- (void)mouseMoved:(NSEvent *)e { [self stick:e]; }
- (void)mouseDragged:(NSEvent *)e { [self stick:e]; }
- (void)mouseDown:(NSEvent *)e { if (self.mouseStick) emu->with([](Machine &m) { m.fire(0, true); }); }
- (void)mouseUp:(NSEvent *)e { if (self.mouseStick) emu->with([](Machine &m) { m.fire(0, false); }); }

// ---- dropping files ----
#ifndef GNUSTEP
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info { return NSDragOperationCopy; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    NSArray *urls = [[info draggingPasteboard] readObjectsForClasses:@[ [NSURL class] ]
                                                             options:@{NSPasteboardURLReadingFileURLsOnlyKey : @(YES)}];
    BOOL ok = NO;
    for (NSURL *u in urls) ok = [(id<FileTarget>)[NSApp delegate] openPath:[u path] start:NO] || ok;
    return ok;
}
#endif
@end

// ---- the keyboard and drives ----
// They're separate panels attached to the main window. In full screen, where nothing can sit
// beside the window, they move inside it.

static double keyboardHeight(double picture) { return round(picture * 0.29); }
static double devicesWidth(double picture) { return std::min(340.0, round(picture * 0.30)); }

// A window behind the others, the shape of all of them together. It gives them one shared
// shadow, so that none falls from one onto another, and it shows the panels' colours through
// the main window's rounded corners.
@interface BackingView : NSView {
@public
    NSRect mainRect, keyboardRect, devicesRect;     // empty if not showing
}
@end
@implementation BackingView
- (BOOL)isOpaque { return NO; }
- (void)fill:(NSRect)r radius:(double)q color:(NSColor *)c {
    if (NSIsEmptyRect(r)) return;
    [c set];
    [[NSBezierPath bezierPathWithRoundedRect:r xRadius:q yRadius:q] fill];
}
- (void)drawRect:(NSRect)dirty {
    const double tuck = 40;         // how far the panels' colours reach behind the main window
    NSRect k = keyboardRect, d = devicesRect;
    if (!NSIsEmptyRect(k)) k.size.height += tuck;
    if (!NSIsEmptyRect(d)) d.size.width += tuck;
    // A little inside the main window's outline, whatever its corners are like.
    [self fill:NSInsetRect(mainRect, 3, 3) radius:28 color:[NSColor blackColor]];
    [self fill:k radius:9 color:[KeyboardView caseColor]];
    [self fill:d radius:9 color:[DevicesView caseColor]];
}
@end

@interface FrameView : NSView
@property(nonatomic, strong) ScreenView *screen;
@property(nonatomic, strong) KeyboardView *keyboard;
@property(nonatomic, strong) DevicesView *devices;
- (void)arrange;
@end

@implementation FrameView
- (void)drawRect:(NSRect)r {
    [[NSColor blackColor] set];
    NSRectFill([self bounds]);
}
- (void)arrange {
    NSSize z = [self bounds].size;
    double d = 0, k = 0;
    if ([self.devices superview] == self && ![self.devices isHidden]) {
        d = [self.devices widthUpTo:devicesWidth(z.width / 1.3) height:z.height];
        double h = [self.devices heightForWidth:d];
        [self.devices setFrame:NSMakeRect(0, z.height - h, d, h)];
    }
    double w = z.width - d;
    if ([self.keyboard superview] == self && ![self.keyboard isHidden]) {
        // As wide as the picture will be, and centred under it.
        double kw = std::min(w, z.height / (1 / shownAspect() + 0.29));
        k = keyboardHeight(kw);
        [self.keyboard setFrame:NSMakeRect(d + (w - kw) / 2, 0, kw, k)];
    }
    [self.screen setFrame:NSMakeRect(d, k, w, z.height - k)];
}
- (void)resizeSubviewsWithOldSize:(NSSize)old { [self arrange]; }
@end

// ---- the app --------------------------------------------------------------

@interface AppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate, FileTarget, DeviceActions> {
    std::atomic<bool> framePending;
}
@property(nonatomic, strong) NSWindow *window;
@property(nonatomic, strong) ScreenView *screen;
@property(nonatomic, strong) KeyboardView *keyboard;
@property(nonatomic, strong) DevicesView *devices;
@property(nonatomic, strong) FrameView *frameView;
@property(nonatomic, strong) NSPanel *keyboardPanel;
@property(nonatomic, strong) NSPanel *devicesPanel;
@property(nonatomic, strong) NSPanel *backing;
@property(nonatomic, strong) BackingView *backingView;
@property(nonatomic, strong) NSTimer *timer;
@property(nonatomic, strong) NSString *pendingPath;
@property(nonatomic) BOOL ready;
@end

#ifndef GNUSTEP
@interface AppDelegate () <ArchiveClient>
@property(nonatomic, strong) ArchiveWindow *archive;
@end
#endif

static const Model kModels[] = {Model::B, Model::B1770, Model::BPlus, Model::Master, Model::Electron, Model::ElectronPlus3};

@implementation AppDelegate

// ---- menus ----

- (NSMenuItem *)add:(NSString *)title to:(NSMenu *)menu action:(SEL)a key:(NSString *)k mods:(NSUInteger)mods tag:(NSInteger)tag {
    NSMenuItem *i = [[NSMenuItem alloc] initWithTitle:title action:a keyEquivalent:k];
    [i setKeyEquivalentModifierMask:mods];
    [i setTag:tag];
    [menu addItem:i];
    return i;
}
- (NSMenuItem *)add:(NSString *)title to:(NSMenu *)menu action:(SEL)a key:(NSString *)k {
    return [self add:title to:menu action:a key:k mods:NSEventModifierFlagCommand tag:0];
}
- (NSMenu *)menu:(NSString *)title in:(NSMenu *)parent {
    NSMenuItem *i = [[NSMenuItem alloc] initWithTitle:title action:NULL keyEquivalent:@""];
    NSMenu *m = [[NSMenu alloc] initWithTitle:title];
    [parent addItem:i];
    [parent setSubmenu:m forItem:i];
    return m;
}

- (void)buildMenus {
    const NSUInteger cmd = NSEventModifierFlagCommand, shiftCmd = cmd | NSEventModifierFlagShift;
    NSMenu *bar = [[NSMenu alloc] initWithTitle:@""];
    NSMenu *m = [self menu:@"Sapling" in:bar];
    [self add:@"About Sapling" to:m action:@selector(orderFrontStandardAboutPanel:) key:@""];
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Hide Sapling" to:m action:@selector(hide:) key:@"h"];
    [self add:@"Quit Sapling" to:m action:@selector(terminate:) key:@"q"];

    m = [self menu:@"File" in:bar];
    [self add:@"Open and Start…" to:m action:@selector(openAndStart:) key:@"o"];
#ifndef GNUSTEP
    NSMenu *web = [self menu:@"Get Software Online" in:m];
    [self add:@"BBC Micro Games Archive (bbcmicro.co.uk)" to:web action:@selector(openArchive:) key:@"g" mods:cmd tag:0];
    [self add:@"Stairway to Hell (stairwaytohell.com)" to:web action:@selector(openArchive:) key:@"g" mods:shiftCmd tag:1];
#endif
    [self add:@"Show Downloaded Games" to:m action:@selector(showGames:) key:@""];
    [m addItem:[NSMenuItem separatorItem]];
    for (int d = 0; d < 2; d++) {
        NSMenu *s = [self menu:[NSString stringWithFormat:@"Drive %d", d] in:m];
        [self add:@"Insert Disc…" to:s action:@selector(insertDisc:) key:d ? @"" : @"d" mods:cmd tag:d];
        [self add:@"New Blank Disc (DFS, 200K)…" to:s action:@selector(newSSD:) key:@"" mods:0 tag:d];
        [self add:@"New Blank Disc (DFS, Two Sides, 400K)…" to:s action:@selector(newDSD:) key:@"" mods:0 tag:d];
        [self add:@"New Blank Disc (ADFS, 640K)…" to:s action:@selector(newADF:) key:@"" mods:0 tag:d];
        [s addItem:[NSMenuItem separatorItem]];
        [self add:@"Write-Protect" to:s action:@selector(protectDisc:) key:@"" mods:0 tag:d];
        [self add:@"Eject" to:s action:@selector(ejectDisc:) key:@"" mods:0 tag:d];
    }
    NSMenu *t = [self menu:@"Tape" in:m];
    [self add:@"Insert Tape…" to:t action:@selector(insertTape:) key:@""];
    [self add:@"Rewind" to:t action:@selector(rewindTape:) key:@""];
    [self add:@"Eject" to:t action:@selector(ejectTape:) key:@""];
    [t addItem:[NSMenuItem separatorItem]];
    [self add:@"Record New Tape…" to:t action:@selector(recordTape:) key:@""];
    [self add:@"Stop Recording" to:t action:@selector(stopRecording:) key:@""];
    [t addItem:[NSMenuItem separatorItem]];
    [self add:@"Load Tapes at Full Speed" to:t action:@selector(toggleFastTape:) key:@""];
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Import ROM Images…" to:m action:@selector(importRoms:) key:@"i"];
    [self add:@"Add Sideways ROM to This Machine…" to:m action:@selector(addRom:) key:@""];
    [self add:@"Remove Added ROMs" to:m action:@selector(removeRoms:) key:@""];
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Open Machine State…" to:m action:@selector(openState:) key:@"o" mods:shiftCmd tag:0];
    [self add:@"Save Machine State…" to:m action:@selector(saveState:) key:@"s" mods:shiftCmd tag:0];
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Save Picture of Screen…" to:m action:@selector(savePicture:) key:@"s"];

    m = [self menu:@"Edit" in:bar];
    [self add:@"Copy Picture of Screen" to:m action:@selector(copy:) key:@"c"];
    [self add:@"Paste as Typing" to:m action:@selector(paste:) key:@"v"];
    [self add:@"Stop Typing" to:m action:@selector(stopTyping:) key:@"."];

    m = [self menu:@"Machine" in:bar];
    int n = 0;
    for (Model k : kModels) {
        [self add:ns(modelName(k)) to:m action:@selector(chooseModel:) key:@"" mods:0 tag:n++];
    }
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Press BREAK (F12)" to:m action:@selector(breakPressed:) key:@"b"];
    [self add:@"Start Disc (SHIFT-BREAK)" to:m action:@selector(startDisc:) key:@"b" mods:shiftCmd tag:0];
    [self add:@"Switch Off and On" to:m action:@selector(powerCycle:) key:@"r"];
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Pause" to:m action:@selector(togglePause:) key:@"p"];
    NSMenu *mu = [self menu:@"Music Synthesiser" in:m];
    [self add:@"None" to:mu action:@selector(chooseSynth:) key:@"" mods:0 tag:int(Synth::None)];
    [self add:@"Acorn Music 500 (Model B only)" to:mu action:@selector(chooseSynth:) key:@"" mods:0 tag:int(Synth::Music500)];
    [self add:@"Hybrid Music 5000" to:mu action:@selector(chooseSynth:) key:@"" mods:0 tag:int(Synth::Music5000)];
    NSMenu *sp = [self menu:@"Speed" in:m];
    for (int pct : {100, 200, 500, 1000})
        [self add:pct == 100 ? @"100% (Normal)" : [NSString stringWithFormat:@"%d%%", pct] to:sp action:@selector(chooseSpeed:)
              key:@"" mods:0 tag:pct];
    [self add:@"Full Speed" to:sp action:@selector(chooseSpeed:) key:@"t" mods:cmd tag:Emu::FullSpeed];
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Keyboard: Match Characters" to:m action:@selector(chooseKeyboard:) key:@"" mods:0 tag:0];
    [self add:@"Keyboard: Match Key Positions (Games)" to:m action:@selector(chooseKeyboard:) key:@"" mods:0 tag:1];
    [self add:@"Use Mouse as Joystick" to:m action:@selector(toggleMouse:) key:@""];
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Mute" to:m action:@selector(toggleMute:) key:@"m" mods:shiftCmd tag:0];
    [self add:@"Louder" to:m action:@selector(changeVolume:) key:@"+" mods:cmd tag:1];
    [self add:@"Quieter" to:m action:@selector(changeVolume:) key:@"-" mods:cmd tag:-1];

    m = [self menu:@"View" in:bar];
    [self add:@"Normal Size" to:m action:@selector(resize:) key:@"1" mods:cmd tag:2];
    [self add:@"Larger" to:m action:@selector(resize:) key:@"2" mods:cmd tag:3];
    [self add:@"Double Size" to:m action:@selector(resize:) key:@"3" mods:cmd tag:4];
#ifndef GNUSTEP
    [self add:@"Enter Full Screen" to:m action:@selector(toggleFullScreen:) key:@"f" mods:cmd | NSEventModifierFlagControl tag:0];
#endif
    [m addItem:[NSMenuItem separatorItem]];
    [self add:@"Show Keyboard" to:m action:@selector(toggleKeyboard:) key:@"k"];
    [self add:@"Show Drives and Tape" to:m action:@selector(toggleDevices:) key:@"j"];
    NSMenu *bd = [self menu:@"Border" in:m];
    [self add:@"Full" to:bd action:@selector(chooseBorder:) key:@"" mods:0 tag:FullBorder];
    [self add:@"Narrow" to:bd action:@selector(chooseBorder:) key:@"" mods:0 tag:NarrowBorder];
    [self add:@"None" to:bd action:@selector(chooseBorder:) key:@"" mods:0 tag:NoBorder];
    [self add:@"Smooth Picture" to:m action:@selector(toggleSmooth:) key:@""];

    m = [self menu:@"Window" in:bar];
    [self add:@"Minimise" to:m action:@selector(performMiniaturize:) key:@"m"];
    m = [self menu:@"Help" in:bar];
    [self add:@"Keyboard and First Steps" to:m action:@selector(showHelp:) key:@"?"];
    [NSApp setMainMenu:bar];
}

- (BOOL)validateMenuItem:(NSMenuItem *)i {
    SEL a = [i action];
    int tag = int([i tag]);
    bool on = false, enabled = true, running = emu->running();
    if (a == @selector(chooseModel:)) on = running && emu->model() == kModels[tag];
    else if (a == @selector(togglePause:)) on = emu->paused;
    else if (a == @selector(chooseSpeed:)) on = emu->speed == tag;
    else if (a == @selector(toggleFastTape:)) on = emu->fastTape;
    else if (a == @selector(toggleMute:)) on = emu->muted;
    else if (a == @selector(toggleMouse:)) on = self.screen.mouseStick;
    else if (a == @selector(chooseSynth:)) {
        Synth fitted = Synth::None;
        emu->with([&](Machine &m) { fitted = m.synthFitted(); });
        on = fitted == Synth(tag);
        enabled = running && Emu::canFit(Synth(tag), emu->model());
    } else if (a == @selector(chooseBorder:)) on = border == tag;
    else if (a == @selector(toggleSmooth:)) on = self.screen.smooth;
    else if (a == @selector(toggleKeyboard:)) {
        [i setTitle:[self.keyboard isHidden] ? @"Show Keyboard" : @"Hide Keyboard"];
    } else if (a == @selector(toggleDevices:)) {
        [i setTitle:[self.devices isHidden] ? @"Show Drives and Tape" : @"Hide Drives and Tape"];
    } else if (a == @selector(chooseKeyboard:)) on = self.screen.games == (tag == 1);
    else if (a == @selector(protectDisc:) || a == @selector(ejectDisc:)) {
        enabled = false;
        emu->with([&](Machine &m) {
            auto &d = m.drives.d[tag].disc;
            enabled = d != nullptr;
            on = a == @selector(protectDisc:) && d && d->writeProtected();
        });
    } else if (a == @selector(rewindTape:) || a == @selector(ejectTape:)) {
        enabled = false;
        emu->with([&](Machine &m) { enabled = m.tape.loaded() || m.tape.isRecording(); });
    } else if (a == @selector(stopRecording:)) {
        enabled = false;
        emu->with([&](Machine &m) { enabled = m.tape.isRecording(); });
    } else if (a == @selector(breakPressed:) || a == @selector(startDisc:) || a == @selector(powerCycle:) ||
               a == @selector(paste:) || a == @selector(saveState:) || a == @selector(insertDisc:) || a == @selector(insertTape:) ||
               a == @selector(recordTape:) || a == @selector(addRom:) || a == @selector(newSSD:) ||
               a == @selector(newDSD:) || a == @selector(newADF:)) enabled = running;
    [i setState:on ? NSControlStateValueOn : NSControlStateValueOff];
    return enabled;
}

// ---- starting up ----

- (NSString *)supportFolder {
    NSString *base = [NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES) objectAtIndex:0];
    NSString *dir = [base stringByAppendingPathComponent:@"Sapling"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
    return dir;
}

- (void)applicationWillFinishLaunching:(NSNotification *)n {
#ifndef GNUSTEP
    // One machine, one window: this keeps macOS from adding "Show Tab Bar" to the View menu.
    [NSWindow setAllowsAutomaticWindowTabbing:NO];
#endif
    emu = new Emu(utf8([self supportFolder]));
    [self buildMenus];
}

- (void)applicationDidFinishLaunching:(NSNotification *)n {
    NSUserDefaults *d = [NSUserDefaults standardUserDefaults];
    [d registerDefaults:@{@"model" : @0, @"volume" : @0.7, @"smooth" : @(NO), @"games" : @(NO), @"fastTape" : @(YES),
                          @"keyboard" : @(YES), @"devices" : @(YES), @"border" : @(int(NarrowBorder))}];

    BOOL showKeys = [d boolForKey:@"keyboard"], showDevices = [d boolForKey:@"devices"];
    border = std::max(0, std::min(2, int([d integerForKey:@"border"])));
    NSRect r = NSZeroRect;
    r.size = NSMakeSize(round(normalHeight() * shownAspect()), normalHeight());
    self.window = [[NSWindow alloc] initWithContentRect:r
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                        NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    [self.window setReleasedWhenClosed:NO];
    [self.window setTitle:@"Sapling"];
    [self.window setDelegate:self];
    [self.window setMinSize:NSMakeSize(400, 330)];
    [self.window setBackgroundColor:[NSColor blackColor]];
#ifndef GNUSTEP
    [self.window setCollectionBehavior:NSWindowCollectionBehaviorFullScreenPrimary];
    [self.window setTabbingMode:NSWindowTabbingModeDisallowed];
#endif
    self.screen = [[ScreenView alloc] initWithFrame:r];
    self.screen.smooth = [d boolForKey:@"smooth"];
    self.screen.games = [d boolForKey:@"games"];
    self.keyboard = [[KeyboardView alloc] initWithFrame:r emu:emu];
    [self.keyboard setHidden:!showKeys];
    self.screen.keyboard = self.keyboard;
    self.devices = [[DevicesView alloc] initWithFrame:r emu:emu];
    [self.devices setHidden:!showDevices];
    self.frameView = [[FrameView alloc] initWithFrame:r];
    self.frameView.screen = self.screen;
    self.frameView.keyboard = self.keyboard;
    self.frameView.devices = self.devices;
    [self.frameView addSubview:self.screen];
    self.keyboardPanel = [self panelFor:self.keyboard];
    self.devicesPanel = [self panelFor:self.devices];
    self.backingView = [[BackingView alloc] initWithFrame:r];
    self.backing = [self panelFor:self.backingView];
    [self.backing setIgnoresMouseEvents:YES];
    [self.window setContentView:self.frameView];
    [self.frameView arrange];
    // Always open at Normal Size, but where the window was last time.
    [self.window center];
    [self.window setFrameAutosaveName:@"Main"];
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:self.screen];
    [self setPictureHeight:normalHeight()];
    [self showPanels];

    NSInteger synth = [d integerForKey:@"synth"];
    if (synth >= 0 && synth <= 2) emu->synth = Synth(int(synth));
    emu->volume = [d floatForKey:@"volume"];
    emu->fastTape = [d boolForKey:@"fastTape"];
    AppDelegate *me = self;
    emu->onFrame = [me] {
        if (me->framePending.exchange(true)) return;
        [me performSelectorOnMainThread:@selector(frameReady) withObject:nil waitUntilDone:NO];
    };
    startAudio(*emu);
    self.timer = [NSTimer scheduledTimerWithTimeInterval:0.5 target:self selector:@selector(tick:) userInfo:nil repeats:YES];

    [NSApp activateIgnoringOtherApps:YES];
    self.ready = YES;
    int want = int([d integerForKey:@"model"]);
    if (want < 0 || want > 5) want = 0;
    if (![self start:kModels[want] quietly:YES] && !self.pendingPath) [self firstRun];
    if (self.pendingPath) {
        NSString *p = self.pendingPath;
        self.pendingPath = nil;
        [self openPath:p start:YES];
    }
}

// ---- window size ----

- (NSPanel *)panelFor:(NSView *)v {
    NSPanel *p = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 100, 100)
                                            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                              backing:NSBackingStoreBuffered
                                                defer:NO];
    [p setReleasedWhenClosed:NO];
    [p setHidesOnDeactivate:NO];
    [p setBecomesKeyOnlyIfNeeded:YES];      // typing still goes to the main window
    [p setOpaque:NO];
    [p setBackgroundColor:[NSColor clearColor]];
    [p setHasShadow:NO];
    [p setContentView:v];
    return p;
}

- (BOOL)inFullScreen { return [self.keyboard superview] == self.frameView; }

- (void)place:(NSPanel *)p at:(NSRect)r {
    if (!NSEqualRects([p frame], r)) [p setFrame:r display:YES];
}

// Lines the panels up with the main window: drives to the left, level with its top; keyboard underneath.
- (void)placePanels {
    if ([self inFullScreen]) { [self.frameView arrange]; return; }
    NSRect f = [self.window frame];
    double k = keyboardHeight(f.size.width);
    // In a short, wide window the drives shrink, so they never hang below it.
    double d = [self.devices widthUpTo:devicesWidth(f.size.width) height:f.size.height], h = [self.devices heightForWidth:d];
    NSRect kr = NSMakeRect(f.origin.x, f.origin.y - k, f.size.width, k), dr = NSMakeRect(f.origin.x - d, NSMaxY(f) - h, d, h);
    [self place:self.keyboardPanel at:kr];
    [self place:self.devicesPanel at:dr];

    if ([self.keyboard isHidden]) kr = NSZeroRect;
    if ([self.devices isHidden]) dr = NSZeroRect;
    NSRect all = NSUnionRect(f, NSUnionRect(kr, dr));       // NSUnionRect ignores empty ones
    double x = -all.origin.x, y = -all.origin.y;
    BackingView *b = self.backingView;
    NSRect parts[3] = {NSOffsetRect(f, x, y), NSIsEmptyRect(kr) ? NSZeroRect : NSOffsetRect(kr, x, y),
                       NSIsEmptyRect(dr) ? NSZeroRect : NSOffsetRect(dr, x, y)};
    [self place:self.backing at:all];
    if (b && !(NSEqualRects(parts[0], b->mainRect) && NSEqualRects(parts[1], b->keyboardRect) && NSEqualRects(parts[2], b->devicesRect))) {
        b->mainRect = parts[0];
        b->keyboardRect = parts[1];
        b->devicesRect = parts[2];
        [b setNeedsDisplay:YES];
        [b displayIfNeeded];
#ifndef GNUSTEP
        [self.backing invalidateShadow];
#endif
    }
}

// Attached windows move, minimise and change Space along with the main one.
- (void)attach:(NSPanel *)p visible:(BOOL)show {
    NSWindowOrderingMode side = p == self.backing ? NSWindowBelow : NSWindowAbove;
    if (show && [p parentWindow] != self.window) [self.window addChildWindow:p ordered:side];
    if (show) [p orderWindow:side relativeTo:[self.window windowNumber]];
    else {
        if ([p parentWindow]) [self.window removeChildWindow:p];
        [p orderOut:nil];
    }
}
- (void)hidePanels {
    for (NSPanel *p in @[ self.keyboardPanel, self.devicesPanel, self.backing ]) [self attach:p visible:NO];
    [self.window setHasShadow:YES];
}
- (void)showPanels {
    [self placePanels];
    if ([self inFullScreen]) return;
    BOOL keys = ![self.keyboard isHidden], drives = ![self.devices isHidden];
    // On its own, the main window has its ordinary shadow. In company, they share one.
    [self.window setHasShadow:!(keys || drives)];
    [self.backing setHasShadow:keys || drives];
    [self attach:self.backing visible:keys || drives];
    [self attach:self.keyboardPanel visible:keys];
    [self attach:self.devicesPanel visible:drives];
    [self.window makeKeyWindow];            // the main window keeps the keyboard focus
}

- (NSRect)screenArea {
    NSScreen *s = [self.window screen] ? [self.window screen] : [NSScreen mainScreen];
    return [s visibleFrame];
}

// The frame for a picture of this height, or the largest that leaves room on the display for the
// panels. It keeps the window's top left corner where it is as far as it can.
- (NSRect)frameForPicture:(double)h {
    NSRect v = [self screenArea], old = [self.window frame];
    BOOL keys = ![self.keyboard isHidden], drives = ![self.devices isHidden];
    NSRect f;
    double left, below;
    for (;; h -= 8) {
        f = [self.window frameRectForContentRect:NSMakeRect(0, 0, round(h * shownAspect()), round(h))];
        left = drives ? devicesWidth(f.size.width) : 0;
        below = keys ? keyboardHeight(f.size.width) : 0;
        if ((f.size.width + left <= v.size.width && f.size.height + below <= v.size.height) || h < 300) break;
    }
    double top = std::min(NSMaxY(old), NSMaxY(v));
    f.origin.x = std::max(v.origin.x + left, std::min(old.origin.x, NSMaxX(v) - f.size.width));
    f.origin.y = std::max(v.origin.y + below, top - f.size.height);
    return f;
}
- (void)setPictureHeight:(double)h {
    [self.window setFrame:[self frameForPicture:h] display:YES];
    [self placePanels];
}

// Shows or hides a panel. The window only moves if there's no room beside it.
- (void)toggle:(NSView *)v named:(NSString *)key {
    BOOL show = [v isHidden];
    [v setHidden:!show];
    [[NSUserDefaults standardUserDefaults] setBool:show forKey:key];
    if (show && ![self inFullScreen]) {
        NSRect f = [self.window frame], area = [self screenArea];
        double left = [self.devices isHidden] ? 0 : devicesWidth(f.size.width);
        double below = [self.keyboard isHidden] ? 0 : keyboardHeight(f.size.width);
        if (f.origin.x - left < area.origin.x || f.origin.y - below < area.origin.y)
            [self.window setFrame:[self frameForPicture:[self.screen frame].size.height] display:YES];
    }
    [self showPanels];
    [self.frameView setNeedsDisplay:YES];
}
- (void)toggleKeyboard:(id)s { [self toggle:self.keyboard named:@"keyboard"]; }
- (void)toggleDevices:(id)s { [self toggle:self.devices named:@"devices"]; [self.devices refresh]; }

- (void)windowDidResize:(NSNotification *)n { [self placePanels]; }
- (void)windowDidMove:(NSNotification *)n { [self placePanels]; }
- (void)windowWillClose:(NSNotification *)n {
#ifndef GNUSTEP
    [self.archive close];           // closing the machine closes the app
#endif
    [self hidePanels];
}
// The green button's "zoom" leaves room for the panels.
- (NSRect)windowWillUseStandardFrame:(NSWindow *)w defaultFrame:(NSRect)r { return [self frameForPicture:r.size.height]; }

- (void)windowWillEnterFullScreen:(NSNotification *)n {
    [self hidePanels];
    [self.keyboardPanel setContentView:[[NSView alloc] init]];
    [self.devicesPanel setContentView:[[NSView alloc] init]];
    [self.frameView addSubview:self.keyboard];
    [self.frameView addSubview:self.devices];
    [self.frameView arrange];
}
- (void)leaveFullScreen {
    [self.keyboard removeFromSuperview];
    [self.devices removeFromSuperview];
    [self.keyboardPanel setContentView:self.keyboard];
    [self.devicesPanel setContentView:self.devices];
    [self.frameView arrange];
    [self showPanels];
}
- (void)windowDidExitFullScreen:(NSNotification *)n { [self leaveFullScreen]; }
- (void)windowDidFailToEnterFullScreen:(NSWindow *)w { [self leaveFullScreen]; }

- (void)frameReady {
    framePending = false;
    [self.screen refresh];
    if (![self.keyboard isHidden]) [self.keyboard refresh];
    if (![self.devices isHidden]) [self.devices refresh];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }
- (void)applicationWillTerminate:(NSNotification *)n {
    emu->paused = true;
    stopAudio();
    emu->saveState();
}
- (void)windowDidResignKey:(NSNotification *)n { [self.screen releaseKeys]; }

// Brings the rest of the app into line with a machine that has just started.
- (void)nowRunning:(Model)m {
    int idx = 0;
    while (kModels[idx] != m) idx++;
    [[NSUserDefaults standardUserDefaults] setInteger:idx forKey:@"model"];
    [[NSUserDefaults standardUserDefaults] setInteger:int(emu->synth.load()) forKey:@"synth"];
    [self.keyboard refresh];
    [self.devices refresh];
    [self placePanels];             // the plain Electron has no drives, so its panel is shorter
    [self updateTitle];
}

- (BOOL)start:(Model)m quietly:(BOOL)quiet {
    auto missing = emu->boot(m);
    if (!missing.empty()) {
        if (!quiet) {
            NSMutableString *s = [NSMutableString stringWithString:@"It needs these ROM images:\n"];
            for (auto &f : missing) [s appendFormat:@"\n• %@", ns(describeRom(f))];
            if (ask([NSString stringWithFormat:@"%@ can't start yet", ns(modelName(m))], s,
                    @[ @"Import ROM Images…", @"Cancel" ]) == 0) [self importRoms:nil];
        }
        return NO;
    }
    [self nowRunning:m];
    return YES;
}

- (void)firstRun {
    for (Model m : kModels) if ([self start:m quietly:YES]) return;
    if (ask(@"Sapling needs ROM images",
            @"The machines' operating systems and BASIC are Acorn's copyright, so they aren't included. "
            @"Choose a folder that contains ROM images, such as the “roms” folder of another BBC Micro or Electron emulator. "
            @"Sapling recognises them by their contents, whatever they are called.",
            @[ @"Choose Folder…", @"Not Now" ]) == 0) [self importRoms:nil];
}

- (void)updateTitle {
    if (!emu->running()) {
        [self.window setTitle:@"Sapling: choose File > Import ROM Images to begin"];
        return;
    }
    NSMutableArray *parts = [NSMutableArray array];
    NSString *name = ns(modelName(emu->model()));
    emu->with([&](Machine &m) {
        for (int i = 0; i < 2; i++)
            if (auto &d = m.drives.d[i].disc)
                [parts addObject:[NSString stringWithFormat:@"Drive %d: %@%@", i, [ns(d->path) lastPathComponent],
                                                            m.driveLight() && m.drives.d[i].disc ? @" ●" : @""]];
        if (m.tape.isRecording()) [parts addObject:@"Recording tape"];
        else if (m.tape.loaded())
            [parts addObject:[NSString stringWithFormat:@"Tape: %@ (%d of %d s)", [ns(m.tape.path) lastPathComponent],
                                                        int(m.tape.position()), int(m.tape.seconds())]];
    });
    if (emu->paused) [parts addObject:@"Paused"];
    else if (emu->hurrying) [parts addObject:@"Full speed"];
    else if (emu->speed != 100) [parts addObject:[NSString stringWithFormat:@"%d%% speed", int(emu->speed)]];
    NSString *status = [parts componentsJoinedByString:@"  ·  "];
#ifndef GNUSTEP
    self.window.title = name;
    self.window.subtitle = status;
#else
    [self.window setTitle:[NSString stringWithFormat:@"%@  %@", name, status]];
#endif
}

- (void)tick:(NSTimer *)t {
    [self updateTitle];
    [self.devices refresh];         // for when it's paused and there are no new frames
    std::string e = emu->takeError();
    if (!e.empty()) tell(@"The disc couldn't be saved", ns(e));
}

// ---- files ----

- (NSString *)chooseFile:(NSString *)message folders:(BOOL)folders {
    NSOpenPanel *p = [NSOpenPanel openPanel];
    [p setCanChooseDirectories:folders];
    [p setCanChooseFiles:YES];
    [p setAllowsMultipleSelection:NO];
    [p setMessage:message];
    if ([p runModal] != NSModalResponseOK) return nil;
    return [[p URL] path];
}

- (NSString *)chooseSave:(NSString *)name type:(NSString *)ext {
    NSSavePanel *p = [NSSavePanel savePanel];
    [p setNameFieldStringValue:[name stringByAppendingPathExtension:ext]];
    if ([p runModal] != NSModalResponseOK) return nil;
    NSString *path = [[p URL] path];
    if (![[[path pathExtension] lowercaseString] isEqualToString:ext]) path = [path stringByAppendingPathExtension:ext];
    return path;
}

- (void)application:(NSApplication *)a openFiles:(NSArray<NSString *> *)files {
    BOOL ok = YES;
    if (!self.ready) self.pendingPath = [files objectAtIndex:0];
    else ok = [self openPath:[files objectAtIndex:0] start:YES];
#ifndef GNUSTEP
    [a replyToOpenOrPrint:ok ? NSApplicationDelegateReplySuccess : NSApplicationDelegateReplyFailure];
#endif
}
- (BOOL)application:(NSApplication *)a openFile:(NSString *)f {
    if (!self.ready) { self.pendingPath = f; return YES; }
    return [self openPath:f start:YES];
}

- (BOOL)openPath:(NSString *)path start:(BOOL)start {
    BOOL dir = NO;
    [[NSFileManager defaultManager] fileExistsAtPath:path isDirectory:&dir];
    NSString *ext = [[path pathExtension] lowercaseString];
    if (dir || [ext isEqualToString:@"rom"]) { [self importFrom:path]; return YES; }
    if ([ext isEqualToString:@"sapling"]) return [self loadState:path];
    if (!emu->running()) { [self firstRun]; if (!emu->running()) return NO; }
    if ([ext isEqualToString:@"uef"]) return [self loadTape:path start:start];
    if ([ext isEqualToString:@"zip"]) return [self openZip:readFile(utf8(path), 16 << 20) named:[path lastPathComponent] start:start];
    return [self loadDisc:path drive:0 start:start];
}

- (BOOL)loadDisc:(NSString *)path drive:(int)drive start:(BOOL)start {
    std::string err;
    auto disc = DiscImage::open(utf8(path), err);
    if (!disc) { tell(@"That disc can't be used", ns(err)); return NO; }
    Model m = emu->model();
    if (!disc->mfm && (m == Model::Electron || m == Model::ElectronPlus3)) {
        if (ask(@"This is a BBC Micro disc", @"It won't work on the Electron. Switching machines restarts the emulator.",
                @[ @"Switch to a Model B", @"Cancel" ]) != 0) return NO;
        return [self start:Model::B quietly:NO] && [self loadDisc:path drive:drive start:start];
    }
    if (m == Model::Electron) {
        tell(@"This Electron has no disc drive",
             @"Choose “Acorn Electron with Plus 3” in the Machine menu first.");
        return NO;
    }
    if (disc->mfm && m == Model::B) {
        tell(@"The Model B's 8271 disc controller can't read ADFS discs",
             @"Choose the Master 128, the Model B+ or the Model B with 1770 DFS in the Machine menu first.");
        return NO;
    }
    if (start && !disc->mfm && hasMark(utf8(path), "-E00") && m != Model::Master) {
        if (![self offer:Model::Master because:@"This disc needs more memory than a Model B has free"]) return NO;
        m = emu->model();
    }
    bool flushed = true, adfs = disc->mfm;
    emu->with([&](Machine &mc) {
        auto &d = mc.drives.d[drive].disc;
        if (d) flushed = d->flush();
        d = disc;
        // On BBCs, SHIFT-A-BREAK and SHIFT-D-BREAK pick the filing system as well as starting it.
        if (start) mc.autoboot(mc.isElectron() || m == Model::B ? Key::None : adfs ? Key::A : Key::D);
    });
    if (!flushed) tell(@"The previous disc couldn't be saved", @"Some changes to it may have been lost.");
    [self updateTitle];
    return YES;
}

// ---- machine states ----

- (void)saveState:(id)s {
    // Name it after what's loaded, if anything is.
    std::string from;
    emu->with([&](Machine &m) {
        if (m.drives.d[0].disc) from = m.drives.d[0].disc->path;
        else if (m.tape.loaded()) from = m.tape.path;
    });
    NSString *name = from.empty() ? ns(modelName(emu->model())) : [[ns(from) lastPathComponent] stringByDeletingPathExtension];
    // Hold the machine at this moment while the file is named.
    bool was = emu->paused;
    emu->paused = true;
    NSString *p = [self chooseSave:name type:@"sapling"];
    std::string bad = p ? emu->saveMachine(utf8(p)) : "";
    emu->paused = was;
    if (!bad.empty()) tell(@"The machine state wasn't saved", ns(bad));
}
- (void)openState:(id)s {
    if (NSString *p = [self chooseFile:@"Choose a machine state saved by Sapling" folders:NO]) [self loadState:p];
}
- (BOOL)loadState:(NSString *)path {
    std::string notes, bad = emu->loadMachine(utf8(path), notes);
    if (!bad.empty()) { tell(@"That machine state can't be opened", ns(bad)); return NO; }
    [self.screen releaseKeys];
    [self nowRunning:emu->model()];
    if (!notes.empty()) tell(@"The machine is back, with a difference", ns(notes));
    return YES;
}

// Suggests a better machine for something. NO means the person cancelled.
- (BOOL)offer:(Model)m because:(NSString *)reason {
    NSInteger a = ask(reason, [NSString stringWithFormat:@"It probably needs the %@. Switching machines restarts the emulator.", ns(modelName(m))],
                      @[ [NSString stringWithFormat:@"Switch to the %@", ns(modelName(m))], @"Try It Anyway", @"Cancel" ]);
    if (a == 0) return [self start:m quietly:NO];
    return a == 1;
}

// ---- downloaded games ----

- (NSString *)gamesFolder {
    NSString *dir = [[self supportFolder] stringByAppendingPathComponent:@"Games"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
    return dir;
}
- (void)showGames:(id)s { [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:[self gamesFolder]]]; }

// Keeps an image in the games folder and returns its path, or nil. An earlier copy may have the
// player's saved positions on it, so it's never replaced without asking.
- (NSString *)keep:(NSData *)data named:(NSString *)name {
    name = [[name lastPathComponent] stringByReplacingOccurrencesOfString:@":" withString:@"-"];
    while ([name hasPrefix:@"."]) name = [name substringFromIndex:1];
    NSString *path = [[self gamesFolder] stringByAppendingPathComponent:name];
    NSData *old = [NSData dataWithContentsOfFile:path];
    if (old && ![old isEqualToData:data]) {
        NSInteger a = ask([NSString stringWithFormat:@"You already have “%@”", name],
                          @"Your copy is different, perhaps because you've saved something on it.",
                          @[ @"Use My Copy", @"Replace It", @"Cancel" ]);
        if (a == 2) return nil;
        if (a == 0) return path;
    } else if (old) return path;
    // A disc that's in a drive would write itself back over the new one.
    std::string p = utf8(path);
    emu->with([&](Machine &m) { for (auto &d : m.drives.d) if (d.disc && d.disc->path == p) d.disc = nullptr; });
    if ([data writeToFile:path atomically:YES]) return path;
    tell(@"The game couldn't be saved", @"Sapling couldn't write to its games folder.");
    return nil;
}

- (BOOL)openZip:(const std::vector<uint8_t> &)zip named:(NSString *)zipName start:(BOOL)start {
    bool electron = false;
    emu->with([&](Machine &m) { electron = m.isElectron(); });
    auto files = imagesInZip(zip, electron);
    for (auto &f : files) f.name = keepMarks(f.name, utf8(zipName));
    if (files.empty()) {
        tell(@"There's nothing to run in that ZIP file", @"It has no SSD, DSD, ADFS or UEF images in it.");
        return NO;
    }
    // Two single discs are usually a pair, so the second goes in drive 1.
    std::vector<NSString *> kept;
    for (auto &f : files) {
        if (kept.size() == 2) break;
        if (kept.size() == 1 && imageType(f.name) == "uef") break;
        NSString *name = [NSString stringWithUTF8String:f.name.c_str()];
        if (!name) name = [@"Game." stringByAppendingString:ns(imageType(f.name))];      // an old, non-Unicode name
        NSString *p = [self keep:[NSData dataWithBytes:f.data.data() length:f.data.size()] named:name];
        if (!p) return NO;
        kept.push_back(p);
    }
    if (kept.size() == 2 && ![self loadDisc:kept[1] drive:1 start:NO]) return NO;
    return [self openPath:kept[0] start:start];
}

// From the archive window
- (void)received:(NSData *)data named:(NSString *)name from:(NSURL *)address {
    [self.window makeKeyAndOrderFront:nil];
    if (!emu->running()) { [self firstRun]; if (!emu->running()) return; }
    // Stairway to Hell has separate sections for the two families. Tapes seldom work on both.
    NSString *where = [[address path] lowercaseString];
    BOOL onElectron = emu->model() == Model::Electron || emu->model() == Model::ElectronPlus3;
    if ([where hasPrefix:@"/electron/"] && !onElectron) {
        if (![self offer:Model::Electron because:@"This is from the Electron section"]) return;
    } else if ([where rangeOfString:@"/bbc/archive/tapeimages/"].location != NSNotFound && onElectron) {
        if (![self offer:Model::B because:@"This is a BBC Micro tape"]) return;
    }
    if (imageType(utf8(name)) == "zip") {
        const uint8_t *b = static_cast<const uint8_t *>([data bytes]);
        [self openZip:std::vector<uint8_t>(b, b + [data length]) named:name start:YES];
    } else if (NSString *p = [self keep:data named:name]) [self openPath:p start:YES];
}
#ifndef GNUSTEP
- (void)openArchive:(NSMenuItem *)s {
    if (!self.archive) self.archive = [[ArchiveWindow alloc] initWithClient:self];
    [self.archive open:int([s tag])];
}
#endif

- (BOOL)loadTape:(NSString *)path start:(BOOL)start {
    std::string err;
    Tape t;
    if (!t.load(utf8(path), err)) { tell(@"That tape can't be used", ns(err)); return NO; }
    emu->with([&](Machine &m) {
        m.tape.finishRecording();
        m.tape = t;
        if (start) m.powerOn();
    });
    if (start) [self performSelector:@selector(startTape) withObject:nil afterDelay:1.5];
    [self updateTitle];
    return YES;
}
- (void)startTape {
    emu->with([](Machine &m) {
        // Disc systems take some of the memory that tape programs expect, so give it back first.
        m.type(hasMark(m.tape.path, "_RUN") ? "*TAPE\n*RUN\n" : "*TAPE\nPAGE=&E00\nCHAIN\"\"\n");
    });
}

- (void)openAndStart:(id)s {
    if (NSString *p = [self chooseFile:@"Choose a disc or tape image to insert and start" folders:NO]) [self openPath:p start:YES];
}
- (void)insertDisc:(NSMenuItem *)s { [self insertInto:int([s tag])]; }

// From the pictures of the drives and tape deck
- (void)insertInto:(int)device {
    if (device == TapeDeck) { [self insertTape:nil]; return; }
    if (NSString *p = [self chooseFile:@"Choose a disc image: SSD, DSD, ADF, ADM or ADL" folders:NO])
        [self loadDisc:p drive:device start:NO];
}
- (BOOL)insertPath:(NSString *)path into:(int)device {
    static NSString *const discs[] = {@"ssd", @"dsd", @"adf", @"ads", @"adm", @"adl"};
    if (emu->running())
        for (NSString *e : discs)
            if ([[[path pathExtension] lowercaseString] isEqualToString:e]) return [self loadDisc:path drive:device start:NO];
    return [self openPath:path start:NO];
}
- (void)newDisc:(int)drive kind:(const char *)kind ext:(NSString *)ext {
    NSString *p = [self chooseSave:@"New Disc" type:ext];
    if (!p) return;
    std::string err;
    if (!DiscImage::create(utf8(p), kind, err)) { tell(@"The disc wasn't created", ns(err)); return; }
    [self loadDisc:p drive:drive start:NO];
}
- (void)newSSD:(NSMenuItem *)s { [self newDisc:int([s tag]) kind:"ssd" ext:@"ssd"]; }
- (void)newDSD:(NSMenuItem *)s { [self newDisc:int([s tag]) kind:"dsd" ext:@"dsd"]; }
- (void)newADF:(NSMenuItem *)s { [self newDisc:int([s tag]) kind:"adf" ext:@"adl"]; }
- (void)protectDisc:(NSMenuItem *)s {
    int n = int([s tag]);
    emu->with([&](Machine &m) { if (auto &d = m.drives.d[n].disc) d->protect = !d->protect; });
}
- (void)ejectDisc:(NSMenuItem *)s { [self ejectFrom:int([s tag])]; }
- (void)ejectFrom:(int)n {
    if (n == TapeDeck) { [self ejectTape:nil]; return; }
    bool ok = true;
    emu->with([&](Machine &m) { if (auto &d = m.drives.d[n].disc) { ok = d->flush(); d = nullptr; } });
    if (!ok) tell(@"The disc couldn't be saved", @"Some changes to it may have been lost.");
    [self updateTitle];
}

- (void)insertTape:(id)s { if (NSString *p = [self chooseFile:@"Choose a UEF tape image" folders:NO]) [self loadTape:p start:NO]; }
- (void)rewindTape:(id)s { emu->with([](Machine &m) { m.tape.rewind(); }); }
- (void)ejectTape:(id)s { emu->with([](Machine &m) { m.tape.finishRecording(); m.tape.eject(); }); }
- (void)recordTape:(id)s {
    NSString *p = [self chooseSave:@"New Tape" type:@"uef"];
    if (!p) return;
    std::string path = utf8(p);
    emu->with([&](Machine &m) { m.tape.finishRecording(); m.tape.startRecording(path); });
}
- (void)stopRecording:(id)s {
    bool ok = true;
    emu->with([&](Machine &m) { ok = m.tape.finishRecording(); });
    if (!ok) tell(@"The tape couldn't be saved", @"Try recording to a different folder.");
}
- (void)toggleFastTape:(id)s {
    emu->fastTape = !emu->fastTape;
    [[NSUserDefaults standardUserDefaults] setBool:emu->fastTape forKey:@"fastTape"];
}

// ---- ROMs ----

- (void)importRoms:(id)s {
    if (NSString *p = [self chooseFile:@"Choose a folder of ROM images, or one ROM file" folders:YES]) [self importFrom:p];
}

- (void)importFrom:(NSString *)path {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSMutableArray *files = [NSMutableArray array];
    BOOL dir = NO;
    [fm fileExistsAtPath:path isDirectory:&dir];
    if (dir) {
        NSDirectoryEnumerator *en = [fm enumeratorAtPath:path];
        NSString *f;
        int looked = 0;
        while ((f = [en nextObject]) && ++looked < 50000) {
            unsigned long long size = [[en fileAttributes] fileSize];
            if ([[f pathComponents] count] > 5) { [en skipDescendents]; continue; }
            if (size == 131072 || (size >= 2048 && size <= 16384)) [files addObject:[path stringByAppendingPathComponent:f]];
        }
        [files sortUsingSelector:@selector(compare:)];
    } else [files addObject:path];

    NSMutableArray *found = [NSMutableArray array];
    std::vector<std::string> done;
    for (NSString *f in files) {
        auto data = readFile(utf8(f));
        RomInfo r = identifyRom(data);
        // Keep the first of each kind.
        if (r.file.empty() || std::find(done.begin(), done.end(), r.file) != done.end()) continue;
        NSString *dest = ns(emu->romFolder() + "/" + r.file);
        NSData *d = [NSData dataWithBytes:data.data() length:data.size()];
        if (![d writeToFile:dest atomically:YES]) continue;
        done.push_back(r.file);
        [found addObject:ns(describeRom(r.file))];
    }
    if ([found count] == 0) {
        tell(@"No usable ROM images found",
             dir ? @"None of the files there is an Acorn operating system, BASIC or disc ROM that Sapling can use."
                 : @"That file isn't one of the ROMs the machines start from. To plug in another ROM, use File > Add Sideways ROM to This Machine.");
        return;
    }
    NSMutableString *s = [NSMutableString stringWithString:@"Found:\n"];
    for (NSString *f in found) [s appendFormat:@"• %@\n", f];
    [s appendString:@"\nReady to use:\n"];
    int n = 0;
    for (Model m : kModels) {
        auto t = Machine::create(m);
        if (installRoms(*t, emu->romFolder()).empty()) { [s appendFormat:@"• %@\n", ns(modelName(m))]; n++; }
    }
    if (!n) [s appendString:@"None yet. A Model B, for example, needs OS 1.20, BASIC and an 8271 DFS.\n"];
    tell(@"ROM images imported", s);
    if (!emu->running()) for (Model m : kModels) if ([self start:m quietly:YES]) break;
}

- (void)addRom:(id)s {
    NSString *p = [self chooseFile:@"Choose a sideways ROM image (up to 16K)" folders:NO];
    if (!p) return;
    auto d = readFile(utf8(p));
    if (d.size() < 1024 || d.size() > 16384) { tell(@"That isn't a sideways ROM", @"Sideways ROMs are 16K or smaller."); return; }
    if (ask(@"Restart the machine with this ROM?", @"Anything not saved in the emulated machine will be lost.",
            @[ @"Restart", @"Cancel" ]) != 0) return;
    NSString *dir = ns(emu->extraFolder(emu->model()));
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
    NSData *data = [NSData dataWithBytes:d.data() length:d.size()];
    if (![data writeToFile:[dir stringByAppendingPathComponent:[p lastPathComponent]] atomically:YES]) {
        tell(@"The ROM couldn't be added", @"Sapling couldn't copy it into its ROM library.");
        return;
    }
    [self start:emu->model() quietly:NO];
}
- (void)removeRoms:(id)s {
    if (!emu->running()) return;
    if (ask(@"Remove the ROMs added to this machine?", @"The machine will restart. Your original ROM files aren't affected.",
            @[ @"Remove and Restart", @"Cancel" ]) != 0) return;
    [[NSFileManager defaultManager] removeItemAtPath:ns(emu->extraFolder(emu->model())) error:NULL];
    [self start:emu->model() quietly:NO];
}

// ---- machine ----

- (void)chooseModel:(NSMenuItem *)s { [self start:kModels[[s tag]] quietly:NO]; }
- (void)breakPressed:(id)s { emu->with([](Machine &m) { m.breakKey(); }); }
- (void)startDisc:(id)s {
    emu->with([](Machine &m) {
        auto &d = m.drives.d[0].disc;
        bool plain = m.isElectron() || m.model == Model::B || !d;
        m.autoboot(plain ? Key::None : d->mfm ? Key::A : Key::D);
    });
}
- (void)powerCycle:(id)s { if (emu->running()) [self start:emu->model() quietly:NO]; }
- (void)togglePause:(id)s { emu->paused = !emu->paused; [self updateTitle]; }
- (void)chooseSynth:(NSMenuItem *)s {
    emu->synth = Synth([s tag]);
    [[NSUserDefaults standardUserDefaults] setInteger:[s tag] forKey:@"synth"];
    if (![self start:emu->model() quietly:NO]) return;      // plugging something in means switching off and on
    if (emu->synth == Synth::Music5000 && readFile(emu->romFolder() + "/ample.rom").empty())
        tell(@"The Music 5000 is fitted, but its ROM isn't",
             @"Its own software needs the AMPLE Nucleus ROM. Add it with File > Import ROM Images, then choose Music 5000 again. "
             @"Programs that play the synthesiser directly will work without it.");
}
- (void)chooseSpeed:(NSMenuItem *)s {
    int pct = int([s tag]);
    // Choosing Full Speed (Command-T) again goes back to normal.
    emu->speed = pct == Emu::FullSpeed && emu->speed == Emu::FullSpeed ? 100 : pct;
    [self updateTitle];
}
- (void)toggleMute:(id)s { emu->muted = !emu->muted; }
- (void)changeVolume:(NSMenuItem *)s {
    emu->muted = false;
    emu->volume = std::max(0.1f, std::min(1.0f, emu->volume + 0.15f * int([s tag])));
    [[NSUserDefaults standardUserDefaults] setFloat:emu->volume forKey:@"volume"];
}
- (void)chooseKeyboard:(NSMenuItem *)s {
    [self.screen releaseKeys];
    self.screen.games = [s tag] == 1;
    [[NSUserDefaults standardUserDefaults] setBool:self.screen.games forKey:@"games"];
}
- (void)toggleMouse:(id)s { self.screen.mouseStick = !self.screen.mouseStick; }

// ---- view, copy and paste ----

- (void)toggleSmooth:(id)s {
    self.screen.smooth = !self.screen.smooth;
    [[NSUserDefaults standardUserDefaults] setBool:self.screen.smooth forKey:@"smooth"];
}
- (void)chooseBorder:(NSMenuItem *)s {
    border = int([s tag]);
    [[NSUserDefaults standardUserDefaults] setInteger:border forKey:@"border"];
    // Keep the window about as big as it was, in the new shape.
    if (![self inFullScreen]) {
        NSSize z = [self.screen frame].size;
        double h = round(sqrt(z.width * z.height / shownAspect()));
        // Rounding mustn't make the window creep as the border is switched back and forth.
        [self setPictureHeight:fabs(h - normalHeight()) <= 4 ? normalHeight() : h];
    }
    [self.frameView arrange];
    [self.screen borderChanged];
}
- (void)resize:(NSMenuItem *)s {
    if (![self inFullScreen]) [self setPictureHeight:normalHeight() * int([s tag]) / 2.0];
}

- (void)paste:(id)s {
    NSString *t = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
    std::string out;
    for (NSUInteger i = 0; i < [t length]; i++) {
        unichar c = [t characterAtIndex:i];
        switch (c) {
        case 0x2018: case 0x2019: out += '\''; break;
        case 0x201C: case 0x201D: out += '"'; break;
        case 0x2013: case 0x2014: out += '-'; break;
        case 0xA3: out += char(0xA3); break;
        case 0xA0: out += ' '; break;
        default: if (c < 127) out += char(c);
        }
    }
    emu->with([&](Machine &m) { m.type(out); });
}
- (void)stopTyping:(id)s { emu->with([](Machine &m) { m.stopTyping(); }); }

- (void)copy:(id)s {
    NSBitmapImageRep *rep = [self.screen snapshotWithBorder:NO];
    if (!rep) return;
    NSPasteboard *p = [NSPasteboard generalPasteboard];
    [p declareTypes:@[ NSPasteboardTypeTIFF ] owner:nil];
    [p setData:[rep TIFFRepresentation] forType:NSPasteboardTypeTIFF];
}
- (void)savePicture:(id)s {
    NSBitmapImageRep *rep = [self.screen snapshotWithBorder:NO];
    if (!rep) return;
    NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    NSString *p = [self chooseSave:@"Screen" type:@"png"];
    if (p && ![png writeToFile:p atomically:YES]) tell(@"The picture couldn't be saved", @"Try a different folder.");
}

- (void)showHelp:(id)s {
    tell(@"Keyboard and first steps",
         @"BREAK is F12. SHIFT-BREAK, which starts a disc, is Shift-Command-B.\n"
         @"f0 is F10, and f1 to f9 are F1 to F9. On a laptop, hold fn as well.\n"
         @"COPY is F11 or End (fn-right arrow).\n\n"
         @"“Match Characters” types what's printed on your Mac's keys. “Match Key Positions” suits games: "
         @"keys act by where they are on a BBC keyboard, and Option is CAPS LOCK.\n\n"
         @"The on-screen keyboard is in the View menu. SHIFT, CTRL and FUNC stay down until you click another key.\n\n"
         @"Click the pictures of the drives and tape deck to insert, eject, rewind or record. View hides them.\n\n"
         @"To list a disc, type *CAT and press Return. To load a tape, type *TAPE, then CHAIN\"\".\n\n"
         @"Drop disc, tape or ROM files onto the window to insert them.");
}
@end

int main(int argc, const char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
#ifndef GNUSTEP
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
#endif
        AppDelegate *d = [[AppDelegate alloc] init];
        [NSApp setDelegate:d];
        [NSApp run];
    }
    return 0;
}
