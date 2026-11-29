#pragma once

#include <Windows.h>

namespace McpTools
{
    bool Register(HMODULE module);
    void Unregister(HMODULE module);
}
