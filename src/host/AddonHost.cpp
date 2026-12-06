#include <imgui.h>
#include "GameModule.h"
#include "../games/azur_promilia/AzurModule.h"
#include "../games/endfield/EndfieldModule.h"
#include "../games/zenless_zone_zero/ZzzModule.h"

#include <reshade.hpp>
#include <Windows.h>

#include <string>
#include <string_view>

extern "C" __declspec(dllexport) const char *NAME = "屏蔽UI污染";
extern "C" __declspec(dllexport) const char *DESCRIPTION =
    "按当前游戏 exe 激活对应的独立单游戏模块，在 UI 合成分界前只处理 3D 场景。";

namespace
{
    const GameModuleDescriptor *g_active_module = nullptr;

    std::wstring current_executable_path()
    {
        std::wstring buffer(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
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

    bool equals_ci(std::wstring_view left, std::wstring_view right)
    {
        return CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
    }

    const GameModuleDescriptor *select_module(std::wstring_view executable)
    {
        const GameModuleDescriptor *selected = nullptr;
        for (const GameModuleDescriptor *module : { &AzurModule::GetDescriptor(), &EndfieldModule::GetDescriptor(), &ZzzModule::GetDescriptor() })
        {
            for (const std::wstring_view candidate : module->executables)
            {
                if (!equals_ci(candidate, executable))
                    continue;

                if (selected != nullptr)
                {
                    reshade::log_message(reshade::log_level::warning,
                        ("[UI Scene][Host] multiple modules match executable: " +
                            std::string(selected->id) + ", " + std::string(module->id)).c_str());
                    return nullptr;
                }
                selected = module;
                break;
            }
        }
        return selected;
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    switch (reason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(module);

        if (!reshade::register_addon(module))
            return FALSE;

        {
            const std::wstring path = current_executable_path();
            const std::wstring_view executable = path.empty() ? std::wstring_view {} : executable_filename(path);
            g_active_module = select_module(executable);
        }

        if (g_active_module == nullptr)
        {
            reshade::log_message(reshade::log_level::warning,
                "[UI Scene][Host] no isolated game module matched this executable; add-on inactive.");
            break;
        }

        if (!g_active_module->initialize(module))
        {
            reshade::log_message(reshade::log_level::warning,
                ("[UI Scene][Host] failed to initialize module: " + std::string(g_active_module->id)).c_str());
            g_active_module = nullptr;
            reshade::unregister_addon(module);
            return FALSE;
        }
        break;

    case DLL_PROCESS_DETACH:
        if (g_active_module != nullptr)
        {
            g_active_module->shutdown();
            g_active_module = nullptr;
        }
        reshade::unregister_addon(module);
        break;
    }

    return TRUE;
}