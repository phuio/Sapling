// Key numbers are the BBC Micro's internal key numbers (row << 4 | column).
// The Electron translates them to its own matrix.
#pragma once
#include <cstdint>

namespace Key {
enum : int {
    Shift = 0x00, Ctrl = 0x01,
    Q = 0x10, N3, N4, N5, F4, N8, F7, Minus, Caret, Left,
    F0 = 0x20, W, E, T, N7, I, N9, N0, Underscore, Down,
    N1 = 0x30, N2, D, R, N6, U, O, P, LBracket, Up,
    CapsLock = 0x40, A, X, F, Y, J, K, At, Colon, Return,
    ShiftLock = 0x50, S, C, G, H, N, L, Semicolon, RBracket, Delete,
    Tab = 0x60, Z, Space, V, B, M, Comma, Dot, Slash, Copy,
    Escape = 0x70, F1, F2, F3, F5, F6, F8, F9, Backslash, Right,
    // Master 128 keypad
    Kp6 = 0x1A, Kp7, Kp8 = 0x2A, Kp9, KpPlus = 0x3A, KpMinus, KpReturn, KpSlash = 0x4A, KpDelete, KpDot,
    KpHash = 0x5A, KpStar, KpComma, Kp0 = 0x6A, Kp1, Kp3, Kp4 = 0x7A, Kp5, Kp2,
    None = -1
};
}

struct KeyStroke { int key = Key::None; bool shift = false, ctrl = false; };

// The keystroke that types an ASCII character (or '\n', '\t', 127, 27, or U+00A3 passed as 0xA3).
KeyStroke strokeFor(int ch, bool electron);
