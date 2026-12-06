#pragma once

#include <string>
#include <vector>

namespace EndfieldModule
{
    struct ProfileState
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

    void SetFallbackReason(const char *reason);
    void ClearFallbackReason();
    ProfileState GetState();
    bool IsActive();
}