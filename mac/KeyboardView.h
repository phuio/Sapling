// A clickable picture of the emulated machine's keyboard.
#pragma once
#import <Cocoa/Cocoa.h>
#include "emu.h"
#include <bitset>
#include <vector>

struct Cap {
    float x, y, w;              // in key widths and rows
    int code;                   // BBC key number, or BreakCap
    const char *upper, *lower;  // legends; single-legend keys leave upper null
    int style;
};

@interface KeyboardView : NSView {
    Emu *emu;
    std::vector<Cap> caps;
    float columns, rows;
    Model model;
    int held;                   // index of the cap under the mouse button, or -1
    BOOL shiftOn, ctrlOn, funcOn;       // clicked, and waiting for the key they go with
    std::bitset<128> down;
    BOOL capsLit, shiftLit;
}
+ (NSColor *)caseColor;
- (instancetype)initWithFrame:(NSRect)r emu:(Emu *)e;
- (void)refresh;                // picks up the machine's model, lights and pressed keys
- (void)releaseModifiers;       // lets go of a clicked SHIFT, CTRL or FUNC
- (void)forgetModifiers;        // after something else has released every key
- (BOOL)shiftLatched;
- (BOOL)ctrlLatched;
@end
