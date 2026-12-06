#pragma once

#include <Windows.h>

namespace AzurMcpTools
{
    bool Register(HMODULE module);
    void Unregister(HMODULE module);
}
