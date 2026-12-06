#pragma once

#include <Windows.h>

namespace EndfieldMcpTools
{
    bool Register(HMODULE module);
    void Unregister(HMODULE module);
}
