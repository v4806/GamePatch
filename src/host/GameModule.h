#pragma once

#include <Windows.h>
#include <span>
#include <string_view>

struct GameModuleDescriptor
{
    std::string_view id;
    std::string_view display_name;
    std::span<const std::wstring_view> executables;
    bool (*initialize)(HMODULE module);
    void (*shutdown)();
};