#include "GameProfile.h"

#include <reshade.hpp>
#include <nlohmann/json.hpp>

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string_view>
#include <vector>

namespace
{
    namespace fs = std::filesystem;
    using json = nlohmann::json;

    struct ParsedProfile
    {
        std::string id;
        std::string display_name;
        std::string path;
        std::vector<std::wstring> executables;
        bool matches_any_executable = false;
        uint32_t adapters = 0;
        std::vector<std::string> adapter_names;
    };

    std::mutex g_state_mutex;
    GameProfile::State g_state;
    std::atomic<bool> g_initialized { false };
    std::atomic<bool> g_active { false };
    std::atomic<uint32_t> g_adapters { 0 };

    std::wstring get_module_path(HMODULE module)
    {
        std::vector<wchar_t> buffer(32768);
        const DWORD length = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0 || length >= buffer.size())
            return {};
        return std::wstring(buffer.data(), length);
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

    std::wstring utf8_to_wide(std::string_view value)
    {
        if (value.empty())
            return {};
        const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
        if (size <= 0)
            return {};
        std::wstring result(size, L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size);
        return result;
    }

    bool equals_ci(std::wstring_view left, std::wstring_view right)
    {
        return CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
    }

    bool parse_adapter(const std::string &name, uint32_t &adapters, std::vector<std::string> &adapter_names)
    {
        uint32_t bit = 0;
        if (name == "unity_lens_pre_ui")
            bit = static_cast<uint32_t>(GameProfile::Adapter::unity_lens_pre_ui);
        else if (name == "zzz_unity_pre_ui")
            bit = static_cast<uint32_t>(GameProfile::Adapter::zzz_unity_pre_ui);
        else
            return false;

        if ((adapters & bit) == 0)
        {
            adapters |= bit;
            adapter_names.push_back(name);
        }
        return true;
    }

    bool invalid_profile(std::string &error, const std::string &message)
    {
        error = message;
        return false;
    }

    bool parse_profile(const fs::path &path, ParsedProfile &profile, std::string &error)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input)
            return invalid_profile(error, "failed to open profile: " + wide_to_utf8(path.wstring()));

        json root;
        try
        {
            input >> root;
        }
        catch (const std::exception &e)
        {
            return invalid_profile(error, "invalid JSON in '" + wide_to_utf8(path.wstring()) + "': " + e.what());
        }

        if (!root.is_object())
            return invalid_profile(error, "profile root must be an object: " + wide_to_utf8(path.wstring()));

        const auto schema = root.find("schema_version");
        if (schema == root.end() || !schema->is_number_integer() || schema->get<int64_t>() != 1)
            return invalid_profile(error, "unsupported schema_version: " + wide_to_utf8(path.wstring()));

        const auto id = root.find("id");
        if (id == root.end() || !id->is_string() || id->get<std::string>().empty())
            return invalid_profile(error, "profile id must be a non-empty string: " + wide_to_utf8(path.wstring()));
        profile.id = id->get<std::string>();

        if (const auto display_name = root.find("display_name"); display_name != root.end())
        {
            if (!display_name->is_string())
                return invalid_profile(error, "display_name must be a string: " + wide_to_utf8(path.wstring()));
            profile.display_name = display_name->get<std::string>();
        }

        const auto match = root.find("match");
        if (match == root.end() || !match->is_object())
            return invalid_profile(error, "match must be an object: " + profile.id);
        const auto executables = match->find("executables");
        if (executables == match->end() || !executables->is_array() || executables->empty())
            return invalid_profile(error, "match.executables must be a non-empty array: " + profile.id);

        for (const json &entry : *executables)
        {
            if (!entry.is_string() || entry.get<std::string>().empty())
                return invalid_profile(error, "match.executables entries must be non-empty strings: " + profile.id);
            const std::wstring executable = utf8_to_wide(entry.get<std::string>());
            if (executable.empty())
                return invalid_profile(error, "match.executables contains invalid UTF-8: " + profile.id);
            if (executable == L"*")
                profile.matches_any_executable = true;
            else
                profile.executables.push_back(executable);
        }

        const auto adapters = root.find("adapters");
        if (adapters == root.end() || !adapters->is_array() || adapters->empty())
            return invalid_profile(error, "adapters must be a non-empty array: " + profile.id);

        for (const json &entry : *adapters)
        {
            if (!entry.is_string())
                return invalid_profile(error, "adapters entries must be strings: " + profile.id);
            if (!parse_adapter(entry.get<std::string>(), profile.adapters, profile.adapter_names))
                return invalid_profile(error, "unknown adapter '" + entry.get<std::string>() + "' in profile: " + profile.id);
        }

        profile.path = wide_to_utf8(path.wstring());
        return true;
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

void GameProfile::Initialize(HMODULE addon_module)
{
    bool expected = false;
    if (!g_initialized.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
        return;

    const fs::path executable_path = get_module_path(nullptr);
    const std::string executable_name = wide_to_utf8(executable_path.filename().wstring());
    if (executable_path.empty() || executable_name.empty())
    {
        fail_initialization({}, "failed to determine the current executable path");
        return;
    }

    const fs::path addon_path = get_module_path(addon_module);
    if (addon_path.empty())
    {
        fail_initialization(executable_name, "failed to determine the add-on directory");
        return;
    }

    const fs::path profile_directory = addon_path.parent_path() / L"ShieldGameUI" / L"profiles";
    const std::string profile_directory_text = wide_to_utf8(profile_directory.wstring());

    std::vector<fs::path> profile_files;
    try
    {
        std::error_code ec;
        if (!fs::is_directory(profile_directory, ec) || ec)
        {
            fail_initialization(executable_name, "profile directory not found: " + profile_directory_text);
            return;
        }

        for (const fs::directory_entry &entry : fs::directory_iterator(profile_directory, ec))
        {
            if (ec)
                break;
            if (entry.is_regular_file(ec) && !ec && entry.path().extension() == L".json")
                profile_files.push_back(entry.path());
        }
        if (ec)
        {
            fail_initialization(executable_name, "failed to enumerate profile directory: " + ec.message());
            return;
        }
    }
    catch (const std::exception &e)
    {
        fail_initialization(executable_name, "failed to enumerate profiles: " + std::string(e.what()));
        return;
    }

    std::sort(profile_files.begin(), profile_files.end());
    if (profile_files.empty())
    {
        fail_initialization(executable_name, "no profile JSON files found in: " + profile_directory_text);
        return;
    }

    std::vector<ParsedProfile> profiles;
    std::vector<std::string> ids;
    for (const fs::path &path : profile_files)
    {
        ParsedProfile profile;
        std::string error;
        if (!parse_profile(path, profile, error))
        {
            fail_initialization(executable_name, std::move(error));
            return;
        }
        if (std::find(ids.begin(), ids.end(), profile.id) != ids.end())
        {
            fail_initialization(executable_name, "duplicate profile id: " + profile.id);
            return;
        }
        ids.push_back(profile.id);
        profiles.push_back(std::move(profile));
    }

    const std::wstring current_executable = executable_path.filename().wstring();
    const ParsedProfile *selected = nullptr;
    std::vector<const ParsedProfile *> generic_profiles;
    for (const ParsedProfile &profile : profiles)
    {
        if (profile.matches_any_executable)
        {
            generic_profiles.push_back(&profile);
            continue;
        }

        const bool matches = std::any_of(profile.executables.begin(), profile.executables.end(),
            [&](const std::wstring &name) { return equals_ci(name, current_executable); });
        if (!matches)
            continue;
        if (selected != nullptr)
        {
            fail_initialization(executable_name,
                "multiple profiles match '" + executable_name + "': " + selected->id + ", " + profile.id);
            return;
        }
        selected = &profile;
    }

    if (selected == nullptr)
    {
        if (generic_profiles.size() > 1)
        {
            fail_initialization(executable_name, "multiple generic profiles match '*'");
            return;
        }
        if (generic_profiles.size() == 1)
            selected = generic_profiles.front();
    }

    if (selected == nullptr)
    {
        fail_initialization(executable_name, "no profile matched executable: " + executable_name);
        return;
    }

    GameProfile::State state;
    state.initialized = true;
    state.active = true;
    state.executable_name = executable_name;
    state.profile_id = selected->id;
    state.display_name = selected->display_name;
    state.profile_path = selected->path;
    state.adapters = selected->adapter_names;
    publish_state(std::move(state), selected->adapters, true);

    reshade::log_message(reshade::log_level::info,
        ("[UI Scene] profile '" + selected->id + "' active for " + executable_name + ".").c_str());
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
