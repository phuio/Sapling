#import "DevicesView.h"
#include <algorithm>
#include <cmath>

static const int MeterLights = 10;

enum Button { InsertDrive0, InsertDrive1, InsertTape, EjectDrive0, EjectDrive1, Record, Rewind, EjectTape, Buttons };

static NSColor *rgb(double r, double g, double b) { return [NSColor colorWithCalibratedRed:r green:g blue:b alpha:1]; }
static NSColor *grey(double w) { return [NSColor colorWithCalibratedWhite:w alpha:1]; }
static void box(NSRect r, double radius, NSColor *c) {
    [c set];
    [[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] fill];
}
static void disc(double x, double y, double r, NSColor *c) {
    [c set];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - r, y - r, 2 * r, 2 * r)] fill];
}

// Draws one line, centred or from the left, cutting out the middle of names that are too long.
static void text(NSString *s, NSRect r, double size, NSColor *c, bool bold, bool centred) {
    NSMutableDictionary *a = [NSMutableDictionary dictionary];
    [a setObject:bold ? [NSFont boldSystemFontOfSize:size] : [NSFont systemFontOfSize:size] forKey:NSFontAttributeName];
    [a setObject:c forKey:NSForegroundColorAttributeName];
    NSString *t = s;
    NSSize z = [t sizeWithAttributes:a];
    for (NSUInteger keep = [s length]; z.width > r.size.width && keep > 4;) {
        keep--;
        NSUInteger tail = keep / 2, front = keep - tail;
        // Whole characters only, so accents and emoji aren't split.
        NSString *head = [s substringToIndex:[s rangeOfComposedCharacterSequenceAtIndex:front].location];
        NSString *end = [s substringFromIndex:[s rangeOfComposedCharacterSequenceAtIndex:[s length] - tail].location];
        t = [NSString stringWithFormat:@"%@…%@", head, end];
        z = [t sizeWithAttributes:a];
    }
    double x = centred ? NSMidX(r) - z.width / 2 : r.origin.x;
    [t drawAtPoint:NSMakePoint(x, NSMidY(r) - z.height / 2) withAttributes:a];
}

static NSString *fileName(const std::string &path) { return [[NSString stringWithUTF8String:path.c_str()] lastPathComponent]; }

@implementation DevicesView

+ (NSColor *)caseColor { return grey(0.13); }

- (instancetype)initWithFrame:(NSRect)r emu:(Emu *)e {
    if ((self = [super initWithFrame:r])) {
        emu = e;
        pressed = -1;
#ifndef GNUSTEP
        [self registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
#endif
    }
    return self;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return NO; }
- (BOOL)acceptsFirstResponder { return NO; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }

- (void)refresh {
    DeviceState s;
    emu->with([&](Machine &m) {
        s.hasDrives = m.model != Model::Electron;
        s.smallDiscs = m.model == Model::ElectronPlus3;
        for (int i = 0; i < 2; i++) {
            if (auto &d = m.drives.d[i].disc) { s.drive[i].path = d->path; s.drive[i].locked = d->writeProtected(); }
            s.drive[i].busy = m.driveLight() && m.drives.active == i;
        }
        s.recording = m.tape.isRecording();
        if (m.tape.loaded() || s.recording) s.tape = m.tape.path;
        s.at = int(m.tape.position());
        s.length = int(m.tape.seconds());
        s.synth = m.synthFitted();
        s.turning = !s.tape.empty() && m.tapeMotor() && (s.recording || !m.tape.atEnd());
    });
    if (emu->paused) s.turning = false;
    // Ten lights, 4 dB apart.
    for (int i = 0; i < 2 && s.synth != Synth::None && !emu->paused; i++) {
        float v = emu->musicLevel[i];
        s.level[i] = v < 0.012f ? 0 : std::max(1, std::min(MeterLights, MeterLights + int(std::ceil(20 * std::log10(v) / 4))));
    }
    if (s.turning) angle += emu->hurrying ? 0.35 : 0.08;
    if (s == state && !s.turning) return;
    state = s;
    [self setNeedsDisplay:YES];
}

// ---- layout ----

- (double)unit {        // the width of the drives and recorder
    return std::max(60.0, [self bounds].size.width - 24);
}
- (double)heightForWidth:(double)w {
    double u = std::max(60.0, w - 24);
    return ceil((state.hasDrives ? 24 + 2 * (u * 0.36 + 44) : 14) + u * 0.74 + 50 + (state.synth == Synth::None ? 0 : u * 0.34 + 8));
}
- (double)widthUpTo:(double)w height:(double)h {
    while (w > 100 && [self heightForWidth:w] > h) w--;
    return w;
}
- (double)left { return ([self bounds].size.width - [self unit]) / 2; }
- (NSRect)driveRect:(int)i {
    double u = [self unit];
    return NSMakeRect([self left], 14 + i * (u * 0.36 + 44), u, u * 0.36);
}
- (NSRect)tapeRect {
    double u = [self unit], y = state.hasDrives ? 24 + 2 * (u * 0.36 + 44) : 14;
    return NSMakeRect([self left], y, u, u * 0.74);
}
- (NSRect)synthRect {
    NSRect t = [self tapeRect];
    return NSMakeRect(t.origin.x, NSMaxY(t) + 46, t.size.width, t.size.width * 0.34);
}
- (NSRect)labelBelow:(NSRect)r height:(double)h { return NSMakeRect(r.origin.x + 4, NSMaxY(r) + 4, r.size.width - 8, h); }

- (NSRect)buttonRect:(int)b {
    if (!state.hasDrives && (b == InsertDrive0 || b == InsertDrive1 || b == EjectDrive0 || b == EjectDrive1)) return NSZeroRect;
    switch (b) {
    case InsertDrive0: case InsertDrive1: {
        NSRect r = [self driveRect:b];
        r.size.height += 38;        // the label too
        return r;
    }
    case EjectDrive0: case EjectDrive1: {
        NSRect r = [self driveRect:b - EjectDrive0];
        double w = r.size.width * 0.21, h = r.size.height * 0.24;
        return NSMakeRect(NSMaxX(r) - w - r.size.width * 0.05, NSMaxY(r) - h - r.size.height * 0.10, w, h);
    }
    case InsertTape: {
        NSRect r = [self tapeRect];
        r.size.height = r.size.height * 0.74;
        return r;
    }
    }
    NSRect r = [self tapeRect];
    double w = (r.size.width - 20) / 3, h = r.size.height * 0.17;
    return NSMakeRect(r.origin.x + 10 + (b - Record) * w + 1.5, NSMaxY(r) - h - r.size.height * 0.06, w - 3, h);
}

- (BOOL)enabled:(int)b {
    if (b == EjectDrive0 || b == EjectDrive1) return !state.drive[b - EjectDrive0].path.empty();
    if (b == Rewind) return !state.tape.empty() && !state.recording;
    if (b == EjectTape) return !state.tape.empty();
    return YES;
}

// ---- drawing ----

- (void)drawButton:(int)b title:(NSString *)t color:(NSColor *)ink {
    NSRect r = [self buttonRect:b];
    box(NSOffsetRect(r, 0, 1.5), 3, grey(0.02));
    box(NSOffsetRect(r, 0, b == pressed ? 1.5 : 0), 3, grey(b == pressed ? 0.22 : 0.32));
    text(t, NSInsetRect(NSOffsetRect(r, 0, b == pressed ? 1.5 : 0), 1, 0), std::max(6.0, r.size.height * 0.46),
         [self enabled:b] ? ink : grey(0.52), true, true);
}

- (void)drawLabel:(NSRect)r name:(const std::string &)path empty:(NSString *)empty detail:(NSString *)detail stripe:(NSColor *)stripe {
    if (path.empty()) {
        text(empty, r, 11, grey(0.6), false, true);
        return;
    }
    box(r, 3, rgb(0.96, 0.94, 0.86));
    NSRect s = NSMakeRect(r.origin.x, r.origin.y, 5, r.size.height);
    [stripe set];
    NSRectFill(s);
    NSRect line = NSMakeRect(r.origin.x + 11, r.origin.y + 1, r.size.width - 16, r.size.height / 2);
    text(fileName(path), line, 11.5, grey(0.08), true, false);
    line.origin.y += r.size.height / 2 - 2;
    text(detail, line, 9.5, grey(0.36), false, false);
}

- (void)drawDrive:(int)i {
    auto &d = state.drive[i];
    NSRect r = [self driveRect:i];
    double w = r.size.width, h = r.size.height, x = r.origin.x, y = r.origin.y;
    bool in = !d.path.empty();
    box(NSOffsetRect(r, 0, 2), 6, grey(0.03));
    box(r, 6, rgb(0.86, 0.82, 0.72));
    box(NSInsetRect(r, w * 0.025, h * 0.07), 4, grey(0.12));

    // The slot, with the edge of the disc showing, and the catch that holds it in.
    double inset = state.smallDiscs ? 0.16 : 0.07;
    NSRect slot = NSMakeRect(x + w * inset, y + h * 0.36, w * (1 - 2 * inset), h * 0.12);
    box(slot, 2, grey(0));
    if (in) {
        NSRect edge = NSInsetRect(slot, w * 0.02, h * 0.03);
        box(edge, 1, state.smallDiscs ? rgb(0.20, 0.32, 0.55) : grey(0.36));
        [rgb(0.96, 0.94, 0.86) set];
        NSRectFill(NSMakeRect(edge.origin.x + 4, edge.origin.y, edge.size.width * 0.25, edge.size.height));
    }
    if (!state.smallDiscs) {
        NSRect lever = in ? NSMakeRect(NSMidX(r) - w * 0.035, y + h * 0.20, w * 0.07, h * 0.42)
                          : NSMakeRect(NSMidX(r) - w * 0.10, y + h * 0.15, w * 0.20, h * 0.16);
        box(lever, 3, grey(0.40));
        box(NSInsetRect(lever, 2, 2), 2, grey(0.27));
    }
    double ly = y + h * 0.76;
    if (d.busy) disc(x + w * 0.10, ly, h * 0.10, rgb(0.45, 0.08, 0.05));       // glow
    disc(x + w * 0.10, ly, h * 0.055, d.busy ? rgb(1, 0.25, 0.15) : rgb(0.32, 0.07, 0.05));
    text([NSString stringWithFormat:@"DRIVE %d", i], NSMakeRect(x + w * 0.17, ly - h * 0.12, w * 0.4, h * 0.24), std::max(7.0, h * 0.14),
         grey(0.75), true, false);
    [self drawButton:EjectDrive0 + i title:@"EJECT" color:[NSColor whiteColor]];

    [self drawLabel:[self labelBelow:r height:34] name:d.path empty:@"Empty – click to insert a disc"
             detail:d.locked ? @"Write-protected" : @"Changes are saved" stripe:i ? rgb(0.20, 0.55, 0.40) : rgb(0.85, 0.35, 0.15)];
}

- (void)drawTape {
    NSRect r = [self tapeRect];
    double w = r.size.width, h = r.size.height, x = r.origin.x, y = r.origin.y;
    bool in = !state.tape.empty();
    box(NSOffsetRect(r, 0, 2), 8, grey(0.03));
    box(r, 8, grey(0.24));
    box(NSInsetRect(r, 3, 3), 6, grey(0.17));

    NSRect door = NSMakeRect(x + w * 0.09, y + h * 0.08, w * 0.82, h * 0.58);
    box(door, 5, grey(0.05));
    if (in) {
        NSRect c = NSInsetRect(door, w * 0.03, h * 0.035);
        box(c, 5, rgb(0.30, 0.30, 0.34));
        NSRect paper = NSMakeRect(c.origin.x + w * 0.05, c.origin.y + h * 0.04, c.size.width - w * 0.10, h * 0.33);
        box(paper, 3, rgb(0.96, 0.94, 0.86));
        [rgb(0.75, 0.20, 0.20) set];
        NSRectFill(NSMakeRect(paper.origin.x, paper.origin.y + h * 0.115, paper.size.width, 1.5));
        text([fileName(state.tape) stringByDeletingPathExtension],
             NSMakeRect(paper.origin.x + 5, paper.origin.y, paper.size.width - 10, h * 0.115), std::max(6.5, h * 0.075), grey(0.1), true, true);

        // Tape winds from the left reel to the right one as it plays.
        double done = state.recording ? 0.1 : state.length ? std::min(1.0, double(state.at) / state.length) : 0;
        NSRect hole = NSMakeRect(NSMidX(c) - w * 0.24, paper.origin.y + h * 0.145, w * 0.48, h * 0.16);
        box(hole, h * 0.08, grey(0.10));
        for (int side = 0; side < 2; side++) {
            double cx = side ? NSMaxX(hole) - h * 0.08 : hole.origin.x + h * 0.08, cy = NSMidY(hole), hub = h * 0.055;
            double wound = side ? done : 1 - done;
            [NSGraphicsContext saveGraphicsState];
            [[NSBezierPath bezierPathWithRoundedRect:hole xRadius:h * 0.08 yRadius:h * 0.08] addClip];
            disc(cx, cy, hub + h * 0.13 * wound, rgb(0.36, 0.22, 0.14));
            [NSGraphicsContext restoreGraphicsState];
            disc(cx, cy, hub, grey(0.92));
            NSBezierPath *spokes = [NSBezierPath bezierPath];
            for (int k = 0; k < 3; k++) {
                double t = -angle + k * M_PI / 3;
                [spokes moveToPoint:NSMakePoint(cx - cos(t) * hub * 0.8, cy - sin(t) * hub * 0.8)];
                [spokes lineToPoint:NSMakePoint(cx + cos(t) * hub * 0.8, cy + sin(t) * hub * 0.8)];
            }
            [spokes setLineWidth:std::max(1.0, hub * 0.22)];
            [grey(0.25) set];
            [spokes stroke];
        }
    }
    disc(NSMaxX(r) - w * 0.045, y + h * 0.12, h * 0.022, state.recording ? rgb(1, 0.2, 0.15) : rgb(0.32, 0.07, 0.05));

    [self drawButton:Record title:state.recording ? @"STOP" : @"REC" color:rgb(1, 0.45, 0.40)];
    [self drawButton:Rewind title:@"REWIND" color:[NSColor whiteColor]];
    [self drawButton:EjectTape title:@"EJECT" color:[NSColor whiteColor]];

    NSString *detail = state.recording ? (state.turning ? @"Recording" : @"Ready to record")
                                       : [NSString stringWithFormat:@"%@ – %d:%02d of %d:%02d",
                                                                    state.turning ? @"Playing" : state.at >= state.length ? @"At the end" : @"Stopped",
                                                                    state.at / 60, state.at % 60, state.length / 60, state.length % 60];
    [self drawLabel:[self labelBelow:r height:34] name:state.tape empty:@"Empty – click to insert a tape" detail:detail
             stripe:rgb(0.75, 0.20, 0.20)];
}

- (void)drawSynth {
    NSRect r = [self synthRect];
    double w = r.size.width, h = r.size.height, x = r.origin.x, y = r.origin.y;
    box(NSOffsetRect(r, 0, 2), 6, grey(0.03));
    box(r, 6, rgb(0.86, 0.82, 0.72));
    NSRect face = NSInsetRect(r, w * 0.025, h * 0.07);
    box(face, 4, grey(0.12));

    // Power light and name
    disc(x + w * 0.09, y + h * 0.27, h * 0.05, rgb(0.35, 0.95, 0.40));
    text(state.synth == Synth::Music500 ? @"MUSIC 500" : @"MUSIC 5000", NSMakeRect(x + w * 0.15, y + h * 0.13, w * 0.78, h * 0.28),
         std::max(8.0, h * 0.21), rgb(0.96, 0.94, 0.86), true, false);

    // Level lights, left above right
    for (int side = 0; side < 2; side++) {
        double my = y + h * (0.50 + side * 0.19), mh = h * 0.12, mx = x + w * 0.15, mw = w * 0.78 / MeterLights;
        text(side ? @"R" : @"L", NSMakeRect(x + w * 0.05, my, w * 0.08, mh), std::max(6.5, h * 0.12), grey(0.65), true, true);
        for (int i = 0; i < MeterLights; i++) {
            bool lit = i < state.level[side];
            NSColor *c = i >= MeterLights - 1 ? (lit ? rgb(1, 0.30, 0.18) : rgb(0.28, 0.09, 0.07))
                       : i >= MeterLights - 3 ? (lit ? rgb(1, 0.80, 0.20) : rgb(0.27, 0.21, 0.07))
                                              : (lit ? rgb(0.35, 0.90, 0.40) : rgb(0.08, 0.22, 0.10));
            box(NSMakeRect(mx + i * mw, my, mw - 2, mh), 1.5, c);
        }
    }
}

- (void)drawRect:(NSRect)dirty {
    box([self bounds], 9, [DevicesView caseColor]);
    if (state.hasDrives) for (int i = 0; i < 2; i++) [self drawDrive:i];
    [self drawTape];
    if (state.synth != Synth::None) [self drawSynth];
}

// ---- clicking and dropping ----

- (int)buttonAt:(NSPoint)p {
    for (int b = Buttons - 1; b >= 0; b--)      // the small buttons lie on top of the insert areas
        if (NSPointInRect(p, [self buttonRect:b])) return b;
    NSRect r = [self tapeRect];
    return NSPointInRect(p, [self labelBelow:r height:34]) ? int(InsertTape) : -1;
}

- (void)mouseDown:(NSEvent *)e {
    pressed = [self buttonAt:[self convertPoint:[e locationInWindow] fromView:nil]];
    if (pressed >= 0 && ![self enabled:pressed]) pressed = -1;
    [self setNeedsDisplay:YES];
}

- (void)mouseUp:(NSEvent *)e {
    int b = pressed;
    pressed = -1;
    [self setNeedsDisplay:YES];
    if (b < 0 || b != [self buttonAt:[self convertPoint:[e locationInWindow] fromView:nil]] || !emu->running()) return;
    id<DeviceActions> app = (id<DeviceActions>)[NSApp delegate];
    switch (b) {
    case InsertDrive0: case InsertDrive1: case InsertTape: [app insertInto:b]; break;
    case EjectDrive0: case EjectDrive1: [app ejectFrom:b - EjectDrive0]; break;
    case EjectTape: [app ejectFrom:TapeDeck]; break;
    case Rewind: [app rewindTape:self]; break;
    case Record: if (state.recording) [app stopRecording:self]; else [app recordTape:self]; break;
    }
    [self refresh];
}

#ifndef GNUSTEP
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info { return NSDragOperationCopy; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    NSArray *urls = [[info draggingPasteboard] readObjectsForClasses:@[ [NSURL class] ]
                                                             options:@{NSPasteboardURLReadingFileURLsOnlyKey : @(YES)}];
    NSPoint p = [self convertPoint:[info draggingLocation] fromView:nil];
    int device = state.hasDrives && NSPointInRect(p, [self buttonRect:InsertDrive1]) ? Drive1 : Drive0;
    return [urls count] && [(id<DeviceActions>)[NSApp delegate] insertPath:[[urls objectAtIndex:0] path] into:device];
}
#endif
@end
