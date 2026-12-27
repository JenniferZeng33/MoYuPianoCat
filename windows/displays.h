#pragma once
#include <string>
#include <vector>

struct DisplayChoice {
    HMONITOR monitor;
    std::wstring name;
    bool primary;
};

inline HMONITOR chooseDisplay(const std::vector<DisplayChoice>& displays, const std::wstring& saved) {
    for (const auto& display : displays)
        if (display.name == saved) return display.monitor;
    for (const auto& display : displays)
        if (display.primary) return display.monitor;
    return displays.empty() ? nullptr : displays.front().monitor;
}
