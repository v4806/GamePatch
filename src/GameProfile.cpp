#include "GameProfile.h"

#include <reshade.hpp>

#include <Windows.h>
#include <atomic>
#include <mutex>
#include <span>
#include <string>
#include <string_view>

namespace
{
    struct EmbeddedProfile
    {
        std::string_view id;
        std::string_view display_name;
        std::span<const std::wstring_view> executables;
        uint32_t adapters = 0;
        std::span<const std::string_view> adapter_names;
    };

    constexpr std::wstring_view kAzurPromiliaExecutables[] = {
        L"AzurPromilia.exe"
    };
    constexpr std::wstring_view kZenlessZoneZeroExecutables[] = {
        L"ZenlessZoneZeroBeta.exe",
        L"ZenlessZoneZero.exe"
    };

    constexpr std::string_view kUnityLensAdapters[] = {
        "unity_lens_pre_ui"
    };
    constexpr std::string_view kZzzUnityAdapters[] = {
        "zzz_unity_pre_ui"
    };

    constexpr EmbeddedProfile kProfiles[] = {
        {
            "azur_promilia",
            "蓝色星原：旅谣",
            std::span<const std::wstring_view>(kAzurPromiliaExecutables),
            static_cast<uint32_t>(GameProfile::Adapter::unity_lens_pre_ui),
            std::span<const std::string_view>(kUnityLensAdapters)
        },
        {
            "zenless_zone_zero_beta",
            "绝区零（正式服/测试服）",
            std::span<const std::wstring_view>(kZenlessZoneZeroExecutables),
            static_cast<uint32_t>(GameProfile::Adapter::zzz_unity_pre_ui),
            std::span<const std::string_view>(kZzzUnityAdapters)
        }
    };

    std::mutex g_state_mutex;
    GameProfile::State g_state;
    std::atomic<bool> g_initialized { false };
    std::atomic<bool> g_active { false };
    std::atomic<uint32_t> g_adapters { 0 };

    std::wstring get_module_path(HMODULE module)
    {
        std::wstring buffer(32768, L'\0');
        const DWORD length = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0 || length >= buffer.size())
            return {};
        buffer.resize(length);
        return buffer;
    }

    std::wstring_view executable_filename(std::wstring_view path)
    {
        const size_t separator = path.find_last_of(L"\\/");
        return separator == std::wstring_view::npos ? path : path.substr(separator + 1);
    }

    std::string wide_to_utf8(std::wstring_view value)
    {
        if (value.empty())
            return {};
        const int size = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (size <= 0)
            return {};
        std::string result(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    bool equals_ci(std::wstring_view left, std::wstring_view right)
    {
        return CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
    }

    void publish_state(GameProfile::State state, uint32_t adapters, bool active)
    {
        {
            std::lock_guard<std::mutex> lock(g_state_mutex);
            g_state = std::move(state);
        }
        g_adapters.store(adapters, std::memory_order_release);
        g_active.store(active, std::memory_order_release);
    }

    void fail_initialization(std::string executable_name, std::string error)
    {
        const std::string message = error;
        GameProfile::State state;
        state.initialized = true;
        state.executable_name = std::move(executable_name);
        state.selection_error = std::move(error);
        publish_state(std::move(state), 0, false);
        reshade::log_message(reshade::log_level::warning,
            ("[UI Scene] add-on inactive: " + message).c_str());
    }
}

void GameProfile::Initialize()
{
    bool expected = false;
    if (!g_initialized.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
        return;

    const std::wstring executable_path = get_module_path(nullptr);
    if (executable_path.empty())
    {
        fail_initialization({}, "failed to determine the current executable path");
        return;
    }

    const std::wstring_view current_executable = executable_filename(executable_path);
    const std::string executable_name = wide_to_utf8(current_executable);
    if (executable_name.empty())
    {
        fail_initialization({}, "failed to determine the current executable name");
        return;
    }

    const EmbeddedProfile *selected = nullptr;
    for (const EmbeddedProfile &profile : kProfiles)
    {
        bool matches = false;
        for (const std::wstring_view executable : profile.executables)
        {
            if (equals_ci(executable, current_executable))
            {
                matches = true;
                break;
            }
        }
        if (!matches)
            continue;

        if (selected != nullptr)
        {
            fail_initialization(executable_name,
                "multiple embedded profiles match '" + executable_name + "': " +
                std::string(selected->id) + ", " + std::string(profile.id));
            return;
        }
        selected = &profile;
    }

    if (selected == nullptr)
    {
        fail_initialization(executable_name, "no embedded profile matched executable: " + executable_name);
        return;
    }

    GameProfile::State state;
    state.initialized = true;
    state.active = true;
    state.executable_name = executable_name;
    state.profile_id = selected->id;
    state.display_name = selected->display_name;
    state.profile_path = "<embedded>";
    for (const std::string_view adapter : selected->adapter_names)
        state.adapters.emplace_back(adapter);
    publish_state(std::move(state), selected->adapters, true);

    reshade::log_message(reshade::log_level::info,
        ("[UI Scene] embedded profile '" + std::string(selected->id) + "' active for " + executable_name + ".").c_str());
}

void GameProfile::Shutdown()
{
    g_active.store(false, std::memory_order_release);
    g_adapters.store(0, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        g_state = {};
    }
    g_initialized.store(false, std::memory_order_release);
}

bool GameProfile::IsActive()
{
    return g_active.load(std::memory_order_acquire);
}

bool GameProfile::HasAdapter(Adapter adapter)
{
    return IsActive() && (g_adapters.load(std::memory_order_acquire) & static_cast<uint32_t>(adapter)) != 0;
}

void GameProfile::SetFallbackReason(const char *reason)
{
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_state.last_fallback_reason = reason != nullptr ? reason : "";
}

void GameProfile::ClearFallbackReason()
{
    SetFallbackReason("");
}

GameProfile::State GameProfile::GetState()
{
    std::lock_guard<std::mutex> lock(g_state_mutex);
    return g_state;
}
