#pragma once

#include <reshade.hpp>
#include <Windows.h>

struct McpToolDesc
{
    const char *name;
    const char *description;
    const char *input_schema;
    void *user_data;
};

using McpToolCallback = bool (*)(const char *arguments_json, void *user_data, char *result_json, size_t *result_size);

namespace McpApi
{
    inline bool register_tool(HMODULE module, const McpToolDesc &tool, McpToolCallback callback)
    {
        const HMODULE reshade_module = reshade::internal::get_reshade_module_handle();
        if (reshade_module == nullptr)
            return false;

        const auto func = reinterpret_cast<bool (*)(void *, const McpToolDesc *, McpToolCallback)>(
            GetProcAddress(reshade_module, "ReShadeRegisterMCPToolForAddon"));
        if (func == nullptr)
        {
            reshade::log_message(reshade::log_level::warning,
                "ReShade MCP tool registration is unavailable; the DLSS scene-stage add-on remains active.");
            return false;
        }

        return func(module, &tool, callback);
    }

    inline void unregister_tools(HMODULE module)
    {
        const HMODULE reshade_module = reshade::internal::get_reshade_module_handle();
        if (reshade_module == nullptr)
            return;

        const auto func = reinterpret_cast<void (*)(void *)>(
            GetProcAddress(reshade_module, "ReShadeUnregisterMCPTools"));
        if (func != nullptr)
            func(module);
    }
}
