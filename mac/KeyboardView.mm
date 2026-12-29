#import "KeyboardView.h"

enum { BreakCap = -2 };
enum { Dark, Function, Cursor };

// ---- layouts --------------------------------------------------------------

static void row(std::vector<Cap> &v, float x, float y, std::initializer_list<Cap> keys) {
    for (Cap c : keys) {
        c.x = x;
        c.y = y;
        x += c.w;
        v.push_back(c);
    }
}
static Cap k(int code, const char *lower, const char *upper = nullptr, float w = 1, int style = Dark) {
    return {0, 0, w, code, upper, lower, style};
}

static std::vector<Cap> bbcLayout(bool keypad) {
    using namespace Key;
    std::vector<Cap> v;
    row(v, 2.5, 0, {k(F0, "f0", nullptr, 1, Function), k(F1, "f1", nullptr, 1, Function), k(F2, "f2", nullptr, 1, Function),
                    k(F3, "f3", nullptr, 1, Function), k(F4, "f4", nullptr, 1, Function), k(F5, "f5", nullptr, 1, Function),
                    k(F6, "f6", nullptr, 1, Function), k(F7, "f7", nullptr, 1, Function), k(F8, "f8", nullptr, 1, Function),
                    k(F9, "f9", nullptr, 1, Function), k(BreakCap, "BREAK")});
    row(v, 0, 1, {k(Escape, "ESCAPE"), k(N1, "1", "!"), k(N2, "2", "\""), k(N3, "3", "#"), k(N4, "4", "$"), k(N5, "5", "%"),
                  k(N6, "6", "&"), k(N7, "7", "'"), k(N8, "8", "("), k(N9, "9", ")"), k(N0, "0"), k(Minus, "-", "="),
                  k(Caret, "^", "~"), k(Backslash, "\\", "|"), k(Left, "←", nullptr, 1, Cursor), k(Right, "→", nullptr, 1, Cursor)});
    row(v, 0, 2, {k(Tab, "TAB", nullptr, 1.5), k(Q, "Q"), k(W, "W"), k(E, "E"), k(R, "R"), k(T, "T"), k(Y, "Y"), k(U, "U"),
                  k(I, "I"), k(O, "O"), k(P, "P"), k(At, "@"), k(LBracket, "[", "{"), k(Underscore, "_", "£"),
                  k(Up, "↑", nullptr, 1, Cursor), k(Down, "↓", nullptr, 1, Cursor)});
    row(v, 0, 3, {k(CapsLock, "LOCK", "CAPS", 0.875), k(Ctrl, "CTRL", nullptr, 0.875), k(A, "A"), k(S, "S"), k(D, "D"), k(F, "F"),
                  k(G, "G"), k(H, "H"), k(J, "J"), k(K, "K"), k(L, "L"), k(Semicolon, ";", "+"), k(Colon, ":", "*"),
                  k(RBracket, "]", "}"), k(Return, "RETURN", nullptr, 2)});
    row(v, 0, 4, {k(ShiftLock, "LOCK", "SHIFT"), k(Shift, "SHIFT", nullptr, 1.25), k(Z, "Z"), k(X, "X"), k(C, "C"), k(V, "V"), k(B, "B"),
                  k(N, "N"), k(M, "M"), k(Comma, ",", "<"), k(Dot, ".", ">"), k(Slash, "/", "?"), k(Shift, "SHIFT", nullptr, 1.5),
                  k(Delete, "DELETE"), k(Copy, "COPY", nullptr, 1, Cursor)});
    row(v, 3.5, 5, {k(Space, "", nullptr, 8)});
    if (keypad) {
        row(v, 17, 1, {k(KpPlus, "+"), k(KpMinus, "-"), k(KpSlash, "/"), k(KpStar, "*")});
        row(v, 17, 2, {k(Kp7, "7"), k(Kp8, "8"), k(Kp9, "9"), k(KpHash, "#")});
        row(v, 17, 3, {k(Kp4, "4"), k(Kp5, "5"), k(Kp6, "6"), k(KpDelete, "DELETE")});
        row(v, 17, 4, {k(Kp1, "1"), k(Kp2, "2"), k(Kp3, "3"), k(KpComma, ",")});
        row(v, 17, 5, {k(Kp0, "0"), k(KpDot, "."), k(KpReturn, "RETURN", nullptr, 2)});
    }
    return v;
}

static std::vector<Cap> electronLayout() {
    using namespace Key;
    std::vector<Cap> v;
    row(v, 0, 0, {k(Escape, "ESCAPE"), k(N1, "1", "!"), k(N2, "2", "\""), k(N3, "3", "#"), k(N4, "4", "$"), k(N5, "5", "%"),
                  k(N6, "6", "&"), k(N7, "7", "'"), k(N8, "8", "("), k(N9, "9", ")"), k(N0, "0", "@"), k(Minus, "-", "="),
                  k(Left, "←", "^ ~"), k(Right, "→", "| \\"), k(BreakCap, "BREAK")});
    row(v, 0, 1, {k(CapsLock, "FUNC", "CAPS LK", 1.5), k(Q, "Q"), k(W, "W"), k(E, "E"), k(R, "R"), k(T, "T"), k(Y, "Y"), k(U, "U"),
                  k(I, "I"), k(O, "O"), k(P, "P"), k(Up, "↑", "£ {"), k(Down, "↓", "_ }"), k(Copy, "COPY", "[ ]")});
    row(v, 0, 2, {k(Ctrl, "CTRL", nullptr, 1.75), k(A, "A"), k(S, "S"), k(D, "D"), k(F, "F"), k(G, "G"), k(H, "H"), k(J, "J"),
                  k(K, "K"), k(L, "L"), k(Semicolon, ";", "+"), k(Colon, ":", "*"), k(Return, "RETURN", nullptr, 2.25)});
    row(v, 0, 3, {k(Shift, "SHIFT", nullptr, 2.25), k(Z, "Z"), k(X, "X"), k(C, "C"), k(V, "V"), k(B, "B"), k(N, "N"), k(M, "M"),
                  k(Comma, ",", "<"), k(Dot, ".", ">"), k(Slash, "/", "?"), k(Shift, "SHIFT", nullptr, 1.5), k(Delete, "DELETE", nullptr, 1.25)});
    row(v, 3.5, 4, {k(Space, "", nullptr, 8)});
    return v;
}

static bool isElk(Model m) { return m == Model::Electron || m == Model::ElectronPlus3; }

// ---- view -----------------------------------------------------------------

@implementation KeyboardView

+ (NSColor *)caseColor { return [NSColor colorWithCalibratedRed:0.86 green:0.82 blue:0.72 alpha:1]; }

- (instancetype)initWithFrame:(NSRect)r emu:(Emu *)e {
    if ((self = [super initWithFrame:r])) {
        emu = e;
        held = -1;
        [self useModel:Model::B];
    }
    return self;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return NO; }
- (BOOL)acceptsFirstResponder { return NO; }        // typing still goes to the screen
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)shiftLatched { return shiftOn; }
- (BOOL)ctrlLatched { return ctrlOn; }

- (void)useModel:(Model)m {
    model = m;
    caps = isElk(m) ? electronLayout() : bbcLayout(m == Model::Master);
    columns = rows = 0;
    for (auto &c : caps) {
        columns = std::max(columns, c.x + c.w);
        rows = std::max(rows, c.y + 1);
    }
    held = -1;
    [self forgetModifiers];
}

- (void)forgetModifiers {
    shiftOn = ctrlOn = funcOn = NO;
    [self setNeedsDisplay:YES];
}

- (void)refresh {
    Model m = model;
    std::bitset<128> now;
    BOOL cl = NO, sl = NO;
    emu->with([&](Machine &mc) {
        m = mc.model;
        for (int i = 0; i < 128; i++) now[i] = mc.isPressed(i);
        cl = mc.capsLed();
        sl = mc.shiftLed();
    });
    if (m != model) [self useModel:m];
    if (now != down || cl != capsLit || sl != shiftLit) {
        down = now;
        capsLit = cl;
        shiftLit = sl;
        [self setNeedsDisplay:YES];
    }
}

- (NSRect)capRect:(const Cap &)c {
    NSRect b = [self bounds];
    double m = 10, strip = 12;      // margins, and room at the top for the lights
    double cw = (b.size.width - 2 * m) / columns, rh = (b.size.height - m - strip - 4) / rows;
    return NSMakeRect(m + c.x * cw + 1, strip + 4 + c.y * rh + 1, c.w * cw - 2, rh - 2);
}

- (void)drawText:(const char *)s in:(NSRect)r size:(double)size color:(NSColor *)color {
    NSString *t = [NSString stringWithUTF8String:s];
    NSMutableDictionary *a = [NSMutableDictionary dictionary];
    [a setObject:[NSFont boldSystemFontOfSize:size] forKey:NSFontAttributeName];
    [a setObject:color forKey:NSForegroundColorAttributeName];
    NSSize z = [t sizeWithAttributes:a];
    if (z.width > r.size.width - 3) {       // long words shrink to fit their key
        size *= (r.size.width - 3) / z.width;
        [a setObject:[NSFont boldSystemFontOfSize:size] forKey:NSFontAttributeName];
        z = [t sizeWithAttributes:a];
    }
    [t drawAtPoint:NSMakePoint(NSMidX(r) - z.width / 2, NSMidY(r) - z.height / 2) withAttributes:a];
}

- (BOOL)isLatched:(int)code {
    return (code == Key::Shift && shiftOn) || (code == Key::Ctrl && ctrlOn) || (code == Key::CapsLock && funcOn);
}

- (void)drawLight:(const char *)name x:(double)x on:(BOOL)on {
    [(on ? [NSColor colorWithCalibratedRed:1 green:0.25 blue:0.15 alpha:1] : [NSColor colorWithCalibratedRed:0.35 green:0.15 blue:0.12 alpha:1]) set];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x, 4, 7, 7)] fill];
    NSMutableDictionary *a = [NSMutableDictionary dictionary];
    [a setObject:[NSFont systemFontOfSize:8] forKey:NSFontAttributeName];
    [a setObject:[NSColor colorWithCalibratedWhite:0.25 alpha:1] forKey:NSForegroundColorAttributeName];
    [[NSString stringWithUTF8String:name] drawAtPoint:NSMakePoint(x + 10, 2) withAttributes:a];
}

- (void)drawRect:(NSRect)dirty {
    // The case
    [[KeyboardView caseColor] set];
    [[NSBezierPath bezierPathWithRoundedRect:[self bounds] xRadius:9 yRadius:9] fill];
    [self drawLight:"caps lock" x:12 on:capsLit];
    if (!isElk(model)) [self drawLight:"shift lock" x:72 on:shiftLit];

    for (size_t i = 0; i < caps.size(); i++) {
        const Cap &c = caps[i];
        NSRect r = [self capRect:c];
        BOOL latched = [self isLatched:c.code];
        BOOL pressed = int(i) == held || (c.code >= 0 && down[c.code]);
        double lift = pressed ? 0.16 : 0;
        NSColor *face = c.style == Function ? [NSColor colorWithCalibratedRed:0.80 + lift green:0.27 + lift blue:0.13 + lift alpha:1]
                      : c.style == Cursor  ? [NSColor colorWithCalibratedRed:0.42 + lift green:0.33 + lift blue:0.27 + lift alpha:1]
                                           : [NSColor colorWithCalibratedWhite:0.17 + lift alpha:1];
        if (latched) face = [NSColor colorWithCalibratedRed:0.20 green:0.45 blue:0.80 alpha:1];
        [face set];
        [[NSBezierPath bezierPathWithRoundedRect:r xRadius:4 yRadius:4] fill];

        double unit = std::min(r.size.height, [self bounds].size.width / columns);
        NSColor *ink = [NSColor whiteColor];
        if (c.upper) {
            NSRect top = r, bottom = r;
            top.size.height = bottom.size.height = r.size.height / 2;
            top.origin.y += 1;
            bottom.origin.y += r.size.height / 2 - 1;
            BOOL words = strlen(c.upper) > 3;
            [self drawText:c.upper in:top size:unit * (words ? 0.26 : 0.34) color:ink];
            [self drawText:c.lower in:bottom size:unit * (words ? 0.26 : 0.34) color:ink];
        } else [self drawText:c.lower in:r size:unit * (strlen(c.lower) > 3 ? 0.28 : 0.42) color:ink];
    }
}

// ---- clicking ----

- (void)send:(int)code down:(BOOL)on { emu->with([&](Machine &m) { m.keyEvent(code, on); }); }

// SHIFT, CTRL and FUNC stay down until the next key, since a mouse can only press one at a time.
- (void)releaseModifiers {
    if (shiftOn) [self send:Key::Shift down:NO];
    if (ctrlOn) [self send:Key::Ctrl down:NO];
    if (funcOn) [self send:Key::CapsLock down:NO];
    [self forgetModifiers];
}

- (void)mouseDown:(NSEvent *)e {
    NSPoint p = [self convertPoint:[e locationInWindow] fromView:nil];
    int hit = -1;
    for (size_t i = 0; i < caps.size(); i++)
        if (NSPointInRect(p, NSInsetRect([self capRect:caps[i]], -1, -1))) { hit = int(i); break; }
    if (hit < 0 || !emu->running()) return;
    int code = caps[hit].code;

    // On the Electron, CAPS LK alone is the FUNC shift; with SHIFT it's caps lock.
    BOOL func = code == Key::CapsLock && isElk(model) && !shiftOn;
    BOOL *latch = code == Key::Shift ? &shiftOn : code == Key::Ctrl ? &ctrlOn : func ? &funcOn : NULL;
    if (latch) {
        *latch = !*latch;
        [self send:code down:*latch];
        [self setNeedsDisplay:YES];
        return;
    }
    held = hit;
    [self setNeedsDisplay:YES];
    if (code == BreakCap) {
        // The reset looks at SHIFT and CTRL, so apply them before it, and hold them for a moment after.
        BOOL s = shiftOn, c = ctrlOn;
        emu->with([&](Machine &m) {
            m.key(Key::Shift, s);
            m.key(Key::Ctrl, c);
            m.breakKey();
        });
    } else [self send:code down:YES];
}

- (void)mouseUp:(NSEvent *)e {
    if (held < 0) return;
    int code = caps[held].code;
    held = -1;
    [self setNeedsDisplay:YES];
    if (code == BreakCap) [self performSelector:@selector(releaseModifiers) withObject:nil afterDelay:1];
    else {
        [self send:code down:NO];
        [self releaseModifiers];
    }
}
@end
