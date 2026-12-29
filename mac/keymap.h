// Mac virtual key codes to BBC keys.
#pragma once
#include "../core/keys.h"

// Keys that mean the same in both keyboard layouts.
inline int specialKey(int code, bool master) {
    using namespace Key;
    switch (code) {
    case 36: return Return;
    case 48: return Tab;
    case 51: case 117: return Delete;
    case 53: return Escape;
    case 123: return Left;
    case 124: return Right;
    case 125: return Down;
    case 126: return Up;
    case 119: case 103: return Copy;            // End, F11
    case 122: return F1;
    case 120: return F2;
    case 99: return F3;
    case 118: return F4;
    case 96: return F5;
    case 97: return F6;
    case 98: return F7;
    case 100: return F8;
    case 101: return F9;
    case 109: return F0;                        // F10
    case 76: return master ? KpReturn : Return;
    }
    static const int pad[10] = {82, 83, 84, 85, 86, 87, 88, 89, 91, 92};
    static const int kp[10] = {Kp0, Kp1, Kp2, Kp3, Kp4, Kp5, Kp6, Kp7, Kp8, Kp9};
    static const int digit[10] = {N0, N1, N2, N3, N4, N5, N6, N7, N8, N9};
    for (int i = 0; i < 10; i++) if (code == pad[i]) return master ? kp[i] : digit[i];
    if (code == 65) return master ? KpDot : Dot;
    if (master) switch (code) {
        case 67: return KpStar;
        case 69: return KpPlus;
        case 75: return KpSlash;
        case 78: return KpMinus;
    }
    return None;
}

// Games layout: each key acts as the BBC key in the same place.
inline int positionKey(int code) {
    using namespace Key;
    static const int t[] = {
        A, S, D, F, H, G, Z, X, C, V, Underscore, B, Q, W, E, R, Y, T, N1, N2, N3, N4, N6, N5, Caret, N9, N7, Minus,
        N8, N0, LBracket, O, U, At, I, P, None, L, J, Colon, K, Semicolon, RBracket, Comma, Slash, N, M, Dot, None,
        Space, Backslash};
    return code >= 0 && code < int(sizeof t / sizeof *t) ? t[code] : None;
}
