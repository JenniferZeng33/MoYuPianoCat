#pragma once

// Physical Set 1 positions. Caps are fixed glyphs, or -n for Fn; never typed text.
struct PianoKey { int anchor, cap; };

constexpr PianoKey pianoKey(unsigned scan, bool extended, bool repeated, bool modified,
                            bool focused, unsigned functionNumber = 0) {
    if (!focused || repeated) return {};
    const unsigned key = scan | (extended ? 0x100 : 0);
    switch (key) {
    case 0x2a: return {'Q', L'⇧'};
    case 0x36: return {'P', L'⇧'};
    case 0x1d: return {'W', L'⌃'};
    case 0x11d: return {'O', L'⌃'};
    case 0x38: return {'E', L'⎇'};
    case 0x138: return {'I', L'⎇'};
    case 0x15b: return {'R', L'⊞'};
    case 0x15c: return {'U', L'⊞'};
    }
    if (modified) return {};
    if (functionNumber >= 1 && functionNumber <= 20)
        return {"QWERTTYUIOPPIOPIOPIO"[functionNumber-1], -int(functionNumber)};
    if (key >= 2 && key <= 11) return {"QWERTYUIOP"[key-2], "1234567890"[key-2]};
    constexpr const char* rows[] = {"QWERTYUIOP","ASDFGHJKL","ZXCVBNM"};
    constexpr unsigned start[] = {0x10,0x1e,0x2c}, length[] = {10,9,7};
    for (int row = 0; row < 3; ++row) {
        if (key >= start[row] && key < start[row]+length[row]) {
            char letter = rows[row][key-start[row]];
            return {letter, letter};
        }
    }
    switch (key) {
    case 0x01: return {'Q', L'⎋'};
    case 0x29: return {'Q', '`'};
    case 0x0f: return {'Q', L'⇥'};
    case 0x3a: return {'Q', L'⇪'};
    case 0x56: return {'Q', L'§'};
    case 0x39: return {'Y', L'␣'};
    case 0x33: return {'I', ','};
    case 0x34: return {'O', '.'};
    case 0x27: return {'O', ';'};
    case 0x0c: return {'P', '-'};
    case 0x0d: return {'P', '='};
    case 0x0e: return {'P', L'⌫'};
    case 0x1a: return {'P', '['};
    case 0x1b: return {'P', ']'};
    case 0x1c: return {'P', L'↩'};
    case 0x2b: return {'P', '\\'};
    case 0x28: return {'P', '\''};
    case 0x35: return {'P', '/'};
    case 0x15d: return {'P', L'☰'};
    case 0x14b: return {'I', L'←'};
    case 0x152: return {'I', L'⎀'};
    case 0x153: return {'I', L'⌦'};
    case 0x147: return {'O', L'↖'};
    case 0x14f: return {'O', L'↘'};
    case 0x148: return {'O', L'↑'};
    case 0x150: return {'O', L'↓'};
    case 0x14d: return {'P', L'→'};
    case 0x149: return {'P', L'⇞'};
    case 0x151: return {'P', L'⇟'};
    case 0x45: case 0x145: return {'I', L'⌧'};
    case 0x52: return {'I', '0'};
    case 0x4f: return {'I', '1'};
    case 0x4b: return {'I', '4'};
    case 0x47: return {'I', '7'};
    case 0x50: return {'O', '2'};
    case 0x4c: return {'O', '5'};
    case 0x48: return {'O', '8'};
    case 0x51: return {'P', '3'};
    case 0x4d: return {'P', '6'};
    case 0x49: return {'P', '9'};
    case 0x53: return {'P', '.'};
    case 0x37: return {'P', L'×'};
    case 0x4e: return {'P', '+'};
    case 0x135: return {'P', L'÷'};
    case 0x4a: return {'P', L'−'};
    case 0x11c: return {'P', L'⌤'};
    default: return {};
    }
}
