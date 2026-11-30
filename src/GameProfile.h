#pragma once

#include <Windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace GameProfile
{
    enum class Adapter : uint32_t
    {
        none = 0,
        unity_lens_pre_ui = 1u << 0,
        dlss_ngx_pre_ui = 1u << 1,
        zzz_unity_pre_ui = 1u << 2
    };

    struct State
    {
        bool initialized = false;
        bool active = false;
        std::string executable_name;
        std::string profile_id;
        std::string display_name;
        std::string profile_path;
        std::vector<std::string> adapters;
        std::string selection_error;
        std::string last_fallback_reason;
    };

    void Initialize(HMODULE addon_module);
    void Shutdown();
    bool IsActive();
    bool HasAdapter(Adapter adapter);
    void SetFallbackReason(const char *reason);
    void ClearFallbackReason();
    State GetState();
}