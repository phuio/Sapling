// Pictures of the disc drives and cassette recorder, labelled with what's in them.
#pragma once
#import <Cocoa/Cocoa.h>
#include "emu.h"

enum { Drive0 = 0, Drive1 = 1, TapeDeck = 2 };

@protocol DeviceActions
- (void)insertInto:(int)device;
- (void)ejectFrom:(int)device;
- (void)rewindTape:(id)sender;
- (void)recordTape:(id)sender;
- (void)stopRecording:(id)sender;
- (BOOL)insertPath:(NSString *)path into:(int)device;
@end

struct DeviceState {
    struct { std::string path; bool locked = false, busy = false; } drive[2];
    std::string tape;
    bool recording = false, turning = false, hasDrives = true, smallDiscs = false;
    int at = 0, length = 0;
    Synth synth = Synth::None;
    int level[2] = {};              // lights lit on its meters
    bool operator==(const DeviceState &o) const {
        for (int i = 0; i < 2; i++)
            if (drive[i].path != o.drive[i].path || drive[i].locked != o.drive[i].locked || drive[i].busy != o.drive[i].busy) return false;
        return tape == o.tape && recording == o.recording && turning == o.turning && hasDrives == o.hasDrives &&
               smallDiscs == o.smallDiscs && synth == o.synth && level[0] == o.level[0] && level[1] == o.level[1] && at == o.at && length == o.length;
    }
};

@interface DevicesView : NSView {
    Emu *emu;
    DeviceState state;
    double angle;               // of the tape reels
    int pressed;                // the button under the mouse, or -1
}
+ (NSColor *)caseColor;
- (instancetype)initWithFrame:(NSRect)r emu:(Emu *)e;
- (void)refresh;
- (double)heightForWidth:(double)w;     // just enough for what this machine has
- (double)widthUpTo:(double)w height:(double)h;     // the widest that keeps it within a height
@end
