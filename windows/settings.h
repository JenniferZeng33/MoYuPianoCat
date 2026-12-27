#pragma once
#include <cmath>
#include <cwchar>
#include <string>

constexpr bool validSize(int n) { return n == 80 || n == 100 || n == 125; }
constexpr int restoredSize(int n) { return validSize(n) ? n : 80; }

struct PetSettings {
    int skin = 0, species = 8;
    double volume = .6;
    bool muted = false, playing = true;
    double x = .77, y = .69;

    // Parse only seven typed values. Never interpolate INI content as JavaScript.
    bool read(const wchar_t* text) {
        double n[7];
        for (double& value : n) {
            wchar_t* end;
            value = std::wcstod(text, &end);
            if (end == text || !std::isfinite(value) || value < 0 ||
                (*end && *end != L' ')) return false;
            text = end;
        }
        if (*text || n[0] > 8 || n[1] > 8 || n[0] != int(n[0]) || n[1] != int(n[1]) ||
            n[2] <= 0 || n[2] > 1 || (n[3] != 0 && n[3] != 1) ||
            (n[4] != 0 && n[4] != 1) || n[5] > 1 || n[6] > 1) return false;
        *this = {int(n[0]), int(n[1]), n[2], n[3] != 0, n[4] != 0, n[5], n[6]};
        return true;
    }
    std::wstring initial(int size) const {
        wchar_t code[320];
        std::swprintf(code, 320, L"window.initialPetSize=%d;window.initialPet={skin:%d,species:%d,"
                      L"volume:%.17g,muted:%ls,playing:%ls,x:%.17g,y:%.17g};\n",
                      restoredSize(size), skin, species, volume, muted ? L"true" : L"false",
                      playing ? L"true" : L"false", x, y);
        return code;
    }
};

enum class Startup { Off, Registered, PreviousCopy, Unavailable };
enum class StartupAction { None, Create, Remove };
constexpr StartupAction startupAction(Startup shown, Startup current, bool confirmed) {
    if (!confirmed || current != shown || current == Startup::Unavailable) return StartupAction::None;
    return current == Startup::Off ? StartupAction::Create : StartupAction::Remove;
}
