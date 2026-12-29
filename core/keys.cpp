#include "keys.h"
using namespace Key;

KeyStroke strokeFor(int ch, bool elk) {
    static const int letters[26] = {A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z};
    static const int digits[10] = {N0, N1, N2, N3, N4, N5, N6, N7, N8, N9};
    // Letters arrive in the case wanted; the caller works out SHIFT from the caps lock state.
    if (ch >= 'a' && ch <= 'z') return {letters[ch - 'a'], false};
    if (ch >= 'A' && ch <= 'Z') return {letters[ch - 'A'], true};
    if (ch >= '0' && ch <= '9') return {digits[ch - '0'], false};
    if (ch >= '!' && ch <= ')') return {digits[ch - '!' + 1], true};
    switch (ch) {
    case ' ': return {Space};
    case '\r': case '\n': return {Return};
    case '\t': return {Tab};
    case 127: case 8: return {Delete};
    case 27: return {Escape};
    case ',': return {Comma};
    case '<': return {Comma, true};
    case '.': return {Dot};
    case '>': return {Dot, true};
    case '/': return {Slash};
    case '?': return {Slash, true};
    case ';': return {Semicolon};
    case '+': return {Semicolon, true};
    case ':': return {Colon};
    case '*': return {Colon, true};
    case '-': return {Minus};
    case '=': return {Minus, true};
    }
    if (elk) {
        switch (ch) {
        case '@': return {N0, true};
        case '^': return {Left, true};
        case '~': return {Left, false, true};
        case '|': return {Right, true};
        case '\\': return {Right, false, true};
        case '`': case 0xA3: return {Up, true};
        case '{': return {Up, false, true};
        case '_': return {Down, true};
        case '}': return {Down, false, true};
        case '[': return {Copy, true};
        case ']': return {Copy, false, true};
        }
        return {};
    }
    switch (ch) {
    case '@': return {At};
    case '^': return {Caret};
    case '~': return {Caret, true};
    case '\\': return {Backslash};
    case '|': return {Backslash, true};
    case '[': return {LBracket};
    case '{': return {LBracket, true};
    case ']': return {RBracket};
    case '}': return {RBracket, true};
    case '_': return {Underscore};
    case '`': case 0xA3: return {Underscore, true};
    }
    return {};
}
