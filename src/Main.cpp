#include <imgui.h>
#include <reshade.hpp>

#include <string>

#include "DlssStage.h"
#include "GameProfile.h"
#include "McpTools.h"
#include "SceneStage.h"
#include "SceneStateTracking.hpp"

extern "C" __declspec(dllexport) const char *NAME = "屏蔽UI污染";
extern "C" __declspec(dllexport) const char *DESCRIPTION =
    "根据游戏档案，在 DLSS 输出或 Unity Lens 的 UI 合成分界之前应用 ReShade 效果，只处理 3D 场景。";

namespace
{
    HMODULE g_addon_module = nullptr;
    reshade::api::effect_runtime *g_runtime = nullptr;
    bool g_enabled = true;

    bool uses_unity_lens()
    {
        return GameProfile::HasAdapter(GameProfile::Adapter::unity_lens_pre_ui);
    }

    bool uses_dlss_ngx()
    {
        return GameProfile::HasAdapter(GameProfile::Adapter::dlss_ngx_pre_ui);
    }

    bool uses_zzz_unity_pre_ui()
    {
        return GameProfile::HasAdapter(GameProfile::Adapter::zzz_unity_pre_ui);
    }

    bool uses_scene_stage()
    {
        return uses_unity_lens() || uses_zzz_unity_pre_ui();
    }

    bool has_active_mode()
    {
        return uses_unity_lens() || uses_dlss_ngx() || uses_zzz_unity_pre_ui();
    }

    void apply_runtime_configuration(reshade::api::effect_runtime *runtime)
    {
        if (runtime == nullptr || !g_enabled || !GameProfile::IsActive())
        {
            DlssStage::SetRuntime(nullptr);
            SceneStage::SetRuntime(nullptr);
            return;
        }

        if (uses_dlss_ngx())
            DlssStage::SetRuntime(runtime);
        else
            DlssStage::SetRuntime(nullptr);

        if (uses_scene_stage())
        {
            SceneStage::SetBoundaryMode(uses_zzz_unity_pre_ui()
                ? SceneStage::BoundaryMode::zzz_unity_pre_ui
                : SceneStage::BoundaryMode::unity_lens_pre_ui);
            SceneStage::SetRuntime(runtime);
        }
        else
        {
            SceneStage::SetRuntime(nullptr);
        }
    }

    std::string current_mode_name(const GameProfile::State &state)
    {
        if (!state.initialized)
            return "初始化中";
        if (!state.active)
            return "未匹配游戏档案";

        for (const std::string &adapter : state.adapters)
        {
            if (adapter == "zzz_unity_pre_ui")
                return "绝区零 UI 合成前处理 (zzz_unity_pre_ui)";
            if (adapter == "unity_lens_pre_ui")
                return "Unity Lens UI 合成前处理 (unity_lens_pre_ui)";
            if (adapter == "dlss_ngx_pre_ui")
                return "DLSS/NGX 3D 输出处理 (dlss_ngx_pre_ui)";
        }

        return "无可用处理模式";
    }

    void draw_settings(reshade::api::effect_runtime *runtime)
    {
        GameProfile::Initialize(g_addon_module);

        bool enabled = g_enabled;
        if (ImGui::Checkbox("启用插件", &enabled))
        {
            g_enabled = enabled;
            if (runtime != nullptr)
                reshade::set_config_value(runtime, "ShieldUI", "Enabled", g_enabled);
            apply_runtime_configuration(runtime);
        }

        ImGui::Separator();

        const GameProfile::State state = GameProfile::GetState();
        const std::string game_name = !state.display_name.empty()
            ? state.display_name
            : (!state.executable_name.empty() ? state.executable_name : "未匹配");
        const std::string mode_name = current_mode_name(state);
        const bool effectively_active = g_enabled && state.active && has_active_mode() && g_runtime != nullptr;

        ImGui::Text("当前游戏: %s", game_name.c_str());
        ImGui::Text("可执行文件: %s", state.executable_name.empty() ? "未获取" : state.executable_name.c_str());
        ImGui::Text("当前模式: %s", mode_name.c_str());

        if (!g_enabled)
            ImGui::TextDisabled("功能状态: 已关闭");
        else if (effectively_active)
            ImGui::TextDisabled("功能状态: 已生效");
        else if (!state.active)
            ImGui::TextDisabled("功能状态: 未生效（未匹配游戏档案）");
        else if (!has_active_mode())
            ImGui::TextDisabled("功能状态: 未生效（无可用处理模式）");
        else
            ImGui::TextDisabled("功能状态: 未生效（效果运行时尚未就绪）");

        if (!state.profile_id.empty())
            ImGui::TextDisabled("游戏档案: %s", state.profile_id.c_str());
        if (!state.selection_error.empty())
            ImGui::TextWrapped("档案错误: %s", state.selection_error.c_str());
    }

    void load_enabled_setting(reshade::api::effect_runtime *runtime)
    {
        bool enabled = true;
        if (runtime != nullptr)
            reshade::get_config_value(runtime, "ShieldUI", "Enabled", enabled);
        g_enabled = enabled;
    }

    void on_init_effect_runtime(reshade::api::effect_runtime *runtime)
    {
        g_runtime = runtime;
        load_enabled_setting(runtime);
        GameProfile::Initialize(g_addon_module);
        apply_runtime_configuration(runtime);
    }

    void on_destroy_effect_runtime(reshade::api::effect_runtime *runtime)
    {
        DlssStage::SetRuntime(nullptr);
        SceneStage::SetRuntime(nullptr);
        if (g_runtime == runtime)
            g_runtime = nullptr;
    }

    void on_present(reshade::api::command_queue *, reshade::api::swapchain *, const reshade::api::rect *,
        const reshade::api::rect *, uint32_t, const reshade::api::rect *)
    {
        GameProfile::Initialize(g_addon_module);
        if (!g_enabled || !GameProfile::IsActive())
            return;

        if (uses_dlss_ngx())
            DlssStage::BeginFrame();
        if (uses_scene_stage())
            SceneStage::OnPresent();
        if (uses_dlss_ngx())
            DlssStage::TryInstall();
    }

    void on_effects_reloaded(reshade::api::effect_runtime *runtime)
    {
        if (g_enabled && uses_scene_stage())
            SceneStage::OnEffectsReloaded(runtime);
    }

    void on_begin_effects(reshade::api::effect_runtime *runtime, reshade::api::command_list *,
        reshade::api::resource_view, reshade::api::resource_view)
    {
        if (g_enabled && uses_scene_stage())
            SceneStage::OnBeginEffects(runtime);
    }

    void on_bind_render_targets(reshade::api::command_list *cmd_list, uint32_t count,
        const reshade::api::resource_view *rtvs, reshade::api::resource_view dsv)
    {
        if (g_enabled && uses_scene_stage())
            SceneStage::OnBindRenderTargets(cmd_list, count, rtvs, dsv);
    }

    bool on_draw(reshade::api::command_list *cmd_list, uint32_t vertex_count, uint32_t instance_count,
        uint32_t first_vertex, uint32_t instance_offset)
    {
        if (g_enabled && uses_scene_stage())
        {
            SceneStage::OnDraw(cmd_list, vertex_count, instance_count, first_vertex, instance_offset);
            return SceneStage::ConsumeSkipDraw();
        }
        return false;
    }

    bool on_draw_indexed(reshade::api::command_list *cmd_list, uint32_t index_count, uint32_t instance_count,
        uint32_t first_index, int32_t vertex_offset, uint32_t instance_offset)
    {
        if (g_enabled && uses_scene_stage())
        {
            SceneStage::OnDrawIndexed(cmd_list, index_count, instance_count, first_index, vertex_offset, instance_offset);
            return SceneStage::ConsumeSkipDraw();
        }
        return false;
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    switch (reason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(module);
        g_addon_module = module;

        if (!reshade::register_addon(module))
            return FALSE;

        reshade::register_overlay(nullptr, draw_settings);
        scene_state_tracking::register_events();
        McpTools::Register(module);

        reshade::register_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
        reshade::register_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
        reshade::register_event<reshade::addon_event::present>(on_present);
        reshade::register_event<reshade::addon_event::reshade_reloaded_effects>(on_effects_reloaded);
        reshade::register_event<reshade::addon_event::reshade_begin_effects>(on_begin_effects);
        reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(on_bind_render_targets);
        reshade::register_event<reshade::addon_event::draw>(on_draw);
        reshade::register_event<reshade::addon_event::draw_indexed>(on_draw_indexed);
        break;

    case DLL_PROCESS_DETACH:
        DlssStage::Shutdown();
        McpTools::Unregister(module);

        reshade::unregister_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
        reshade::unregister_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
        reshade::unregister_event<reshade::addon_event::present>(on_present);
        reshade::unregister_event<reshade::addon_event::reshade_reloaded_effects>(on_effects_reloaded);
        reshade::unregister_event<reshade::addon_event::reshade_begin_effects>(on_begin_effects);
        reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(on_bind_render_targets);
        reshade::unregister_event<reshade::addon_event::draw>(on_draw);
        reshade::unregister_event<reshade::addon_event::draw_indexed>(on_draw_indexed);
        scene_state_tracking::unregister_events();
        reshade::unregister_overlay(nullptr, draw_settings);

        GameProfile::Shutdown();
        g_runtime = nullptr;
        reshade::unregister_addon(module);
        g_addon_module = nullptr;
        break;
    }

    return TRUE;
}