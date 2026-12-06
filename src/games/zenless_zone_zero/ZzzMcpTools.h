#pragma once

#include <Windows.h>

namespace ZzzMcpTools
{
    bool Register(HMODULE module);
    void Unregister(HMODULE module);
}
