#include "keys.h"
#include "settings.h"
#include <cassert>

constexpr bool verifyKeys() {
    for (int scan = 0; scan < 256; ++scan) for (bool ext : {false, true}) {
        const auto key = pianoKey(scan, ext, false, false, true);
        if (key.anchor) {
            if (key.anchor < 'A' || key.anchor > 'Z' || !key.cap ||
                pianoKey(scan, ext, true, false, true).anchor ||
                pianoKey(scan, ext, false, false, false).anchor) return false;
        }
    }
    constexpr const char* rows[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
    constexpr int starts[] = {2, 0x10, 0x1e, 0x2c};
    for (int row = 0; row < 4; ++row) {
        for (int i = 0; rows[row][i]; ++i) {
            const auto key = pianoKey(starts[row]+i, false, false, false, true);
            if (key.anchor != rows[row == 0 ? 1 : row][i] || key.cap != rows[row][i] ||
                pianoKey(starts[row]+i, false, false, true, true).anchor) return false;
        }
    }
    for (int n=1; n<=20; ++n) {
        const auto key = pianoKey(0, false, false, false, true, n);
        if (key.cap != -n || key.anchor != "QWERTTYUIOPPIOPIOPIO"[n-1]) return false;
    }
    return pianoKey(0x39,false,false,false,true).cap == L'␣' &&
           pianoKey(0x1d,false,false,true,true).anchor == 'W' &&
           pianoKey(0x1d,true,false,true,true).anchor == 'O' &&
           pianoKey(0x4b,true,false,false,true).cap == L'←' &&
           pianoKey(0x4b,false,false,false,true).cap == '4' &&
           pianoKey(0x1c,true,false,false,true).cap == L'⌤' &&
           pianoKey(0x01,false,false,false,true).cap == L'⎋';
}
static_assert(verifyKeys(), "physical keyboard mapping or input filtering failed");
static_assert(restoredSize(0) == 80 && restoredSize(75) == 80 && restoredSize(100) == 100 &&
              restoredSize(125) == 125);
static_assert(startupAction(Startup::Off, Startup::Off, false) == StartupAction::None);
static_assert(startupAction(Startup::Off, Startup::Off, true) == StartupAction::Create);
static_assert(startupAction(Startup::Off, Startup::Registered, true) == StartupAction::None);
static_assert(startupAction(Startup::Registered, Startup::Registered, true) == StartupAction::Remove);
static_assert(startupAction(Startup::PreviousCopy, Startup::PreviousCopy, true) == StartupAction::Remove);
static_assert(startupAction(Startup::Unavailable, Startup::Unavailable, true) == StartupAction::None);

int main() {
    PetSettings state;
    assert(state.initial(0).find(L"initialPetSize=80;") != std::wstring::npos);
    assert(state.read(L"7 4 0.375 1 0 0.42 0.47"));
    assert(state.skin == 7 && state.species == 4 && state.volume == .375 && state.muted &&
           !state.playing && state.x == .42 && state.y == .47);
    const auto code = state.initial(125);
    assert(code.find(L"skin:7,species:4,volume:0.375,muted:true,playing:false") != std::wstring::npos);
    for (auto bad : {L"1 9 0.5 0 1 0 0", L"1 2 0 0 1 0 0", L"1 2 nan 0 1 0 0",
                     L"1 2 .2 3 0 .3 .2", L"1 2 .2 0 1 1.1 0", L"1 2 1 0 1 .5 .4;alert(1)",
                     L"-1 2 1 0 1 .5 .4", L"2 4 1 1 0"}) {
        assert(!state.read(bad));
        assert(state.initial(125) == code);
    }
}
