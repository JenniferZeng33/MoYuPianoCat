#pragma once
#include <string>

inline bool testProfileArgument(const std::wstring& argument, std::wstring& token) {
    const std::wstring prefix = L"--temporary-test-profile=";
    if (argument.size() != prefix.size() + 32 || argument.compare(0, prefix.size(), prefix))
        return false;
    const auto value = argument.substr(prefix.size());
    for (const auto ch : value)
        if (!((ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'f'))) return false;
    token = value;
    return true;
}
