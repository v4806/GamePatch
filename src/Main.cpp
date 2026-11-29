#include <reshade.hpp>

#include "DlssStage.h"
#include "McpTools.h"

extern "C" __declspec(dllexport) const char *NAME = "屏蔽游戏UI渲染-DLSS";
extern "C" __declspec(dllexport) const char *DESCRIPTION =
    "将 ReShade 效果应用到 DLSS 的 3D 场景输出，在游戏合成 UI 之前完成渲染。";

namespace
{
    void on_init_effect_runtime(reshade::api::effect_runtime *runtime)
    {
        DlssStage::SetRuntime(runtime);
    }

    void on_destroy_effect_runtime(reshade::api::effect_runtime *)
    {
        DlssStage::SetRuntime(nullptr);
    }

    void on_present(reshade::api::command_queue *, reshade::api::swapchain *, const reshade::api::rect *,
        const reshade::api::rect *, uint32_t, const reshade::api::rect *)
    {
        DlssStage::TryInstall();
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

        McpTools::Register(module);

        reshade::register_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
        reshade::register_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
        reshade::register_event<reshade::addon_event::present>(on_present);
        break;

    case DLL_PROCESS_DETACH:
        DlssStage::Shutdown();
        McpTools::Unregister(module);

        reshade::unregister_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
        reshade::unregister_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
        reshade::unregister_event<reshade::addon_event::present>(on_present);

        reshade::unregister_addon(module);
        break;
    }

    return TRUE;
}
