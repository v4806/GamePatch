#include <imgui.h>
#include "../../host/PluginInfo.h"
#include "EndfieldModule.h"
#include "EndfieldModuleState.h"
#include "EndfieldMcpTools.h"
#include "EndfieldSceneStage.h"
#include "EndfieldSceneStateTracking.hpp"

#include <reshade.hpp>
#include <Windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <string_view>

namespace
{
    constexpr std::wstring_view kExecutables[] = {
        L"Endfield.exe",
        L"Endfield.exe"
    };
    constexpr const char *kProfileId = "endfield";
    constexpr const char *kDisplayName = "终末地";
    constexpr const char *kModeName = "终末地 UI 合成前处理 (endfield_unity_pre_ui)";

    std::mutex g_state_mutex;
    EndfieldModule::ProfileState g_profile;
    std::atomic<bool> g_enabled { true };
    reshade::api::effect_runtime *g_runtime = nullptr;
    HMODULE g_addon_module = nullptr;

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

    bool matches_current_executable()
    {
        const std::wstring path = get_module_path(nullptr);
        if (path.empty())
            return false;
        const std::wstring_view filename = executable_filename(path);
        for (const std::wstring_view executable : kExecutables)
        {
            if (equals_ci(executable, filename))
                return true;
        }
        return false;
    }

    void apply_runtime_configuration(reshade::api::effect_runtime *runtime)
    {
        if (runtime == nullptr || !g_enabled.load(std::memory_order_acquire) || !EndfieldModule::IsActive())
        {
            EndfieldSceneStage::SetRuntime(nullptr);
            return;
        }
        EndfieldSceneStage::SetRuntime(runtime);
    }

    void draw_settings(reshade::api::effect_runtime *runtime)
    {
        bool enabled = g_enabled.load(std::memory_order_acquire);
        if (ImGui::Checkbox("启用插件", &enabled))
        {
            g_enabled.store(enabled, std::memory_order_release);
            if (runtime != nullptr)
                reshade::set_config_value(runtime, "ShieldUI", "Enabled", enabled);
            apply_runtime_configuration(runtime);
        }

        GamePatchInfo::draw_details();
        ImGui::SeparatorText("运行状态");
        const EndfieldModule::ProfileState state = EndfieldModule::GetState();
        ImGui::Text("当前游戏：%s", state.display_name.empty() ? "未匹配" : state.display_name.c_str());
        ImGui::Text("可执行文件：%s", state.executable_name.empty() ? "未获取" : state.executable_name.c_str());
        ImGui::TextWrapped("当前模式：%s", EndfieldModule::IsActive() ? kModeName : "未生效");
        if (!enabled)
            ImGui::TextDisabled("功能状态：已关闭");
        else if (state.active && g_runtime != nullptr)
            ImGui::TextDisabled("功能状态：已生效");
        else
            ImGui::TextDisabled("功能状态：未生效");
        if (!state.last_fallback_reason.empty())
            ImGui::TextWrapped("最近回退：%s", state.last_fallback_reason.c_str());
    }

    void load_enabled_setting(reshade::api::effect_runtime *runtime)
    {
        bool enabled = true;
        if (runtime != nullptr)
            reshade::get_config_value(runtime, "ShieldUI", "Enabled", enabled);
        g_enabled.store(enabled, std::memory_order_release);
    }

    void on_init_effect_runtime(reshade::api::effect_runtime *runtime)
    {
        g_runtime = runtime;
        load_enabled_setting(runtime);
        apply_runtime_configuration(runtime);
    }

    void on_destroy_effect_runtime(reshade::api::effect_runtime *runtime)
    {
        EndfieldSceneStage::SetRuntime(nullptr);
        if (g_runtime == runtime)
            g_runtime = nullptr;
    }

    void on_present(reshade::api::command_queue *, reshade::api::swapchain *, const reshade::api::rect *,
        const reshade::api::rect *, uint32_t, const reshade::api::rect *)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
            EndfieldSceneStage::OnPresent();
    }

    void on_effects_reloaded(reshade::api::effect_runtime *runtime)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
            EndfieldSceneStage::OnEffectsReloaded(runtime);
    }

    void on_begin_effects(reshade::api::effect_runtime *runtime, reshade::api::command_list *,
        reshade::api::resource_view, reshade::api::resource_view)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
            EndfieldSceneStage::OnBeginEffects(runtime);
    }

    void on_bind_render_targets(reshade::api::command_list *cmd_list, uint32_t count,
        const reshade::api::resource_view *rtvs, reshade::api::resource_view dsv)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
            EndfieldSceneStage::OnBindRenderTargets(cmd_list, count, rtvs, dsv);
    }

    bool on_clear_depth_stencil_view(reshade::api::command_list *, reshade::api::resource_view dsv,
        const float *, const uint8_t *, uint32_t, const reshade::api::rect *)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
            EndfieldSceneStage::OnClearDepthStencil(dsv);
        return false;
    }
    bool on_draw(reshade::api::command_list *cmd_list, uint32_t vertex_count, uint32_t instance_count,
        uint32_t first_vertex, uint32_t instance_offset)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
        {
            EndfieldSceneStage::OnDraw(cmd_list, vertex_count, instance_count, first_vertex, instance_offset);
            return EndfieldSceneStage::ConsumeSkipDraw();
        }
        return false;
    }

    bool on_draw_indexed(reshade::api::command_list *cmd_list, uint32_t index_count, uint32_t instance_count,
        uint32_t first_index, int32_t vertex_offset, uint32_t instance_offset)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
        {
            EndfieldSceneStage::OnDrawIndexed(cmd_list, index_count, instance_count, first_index, vertex_offset, instance_offset);
            return EndfieldSceneStage::ConsumeSkipDraw();
        }
        return false;
    }

    void on_destroy_resource(reshade::api::device *, reshade::api::resource resource)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
            EndfieldSceneStage::OnDestroyResource(resource);
    }

    void on_destroy_resource_view(reshade::api::device *, reshade::api::resource_view view)
    {
        if (g_enabled.load(std::memory_order_acquire) && EndfieldModule::IsActive())
            EndfieldSceneStage::OnDestroyResourceView(view);
    }
    bool initialize(HMODULE module)
    {
        if (!matches_current_executable())
            return false;

        const std::string executable = wide_to_utf8(executable_filename(get_module_path(nullptr)));
        g_addon_module = module;
        {
            std::lock_guard<std::mutex> lock(g_state_mutex);
            g_profile = {};
            g_profile.initialized = true;
            g_profile.active = true;
            g_profile.executable_name = executable;
            g_profile.profile_id = kProfileId;
            g_profile.display_name = kDisplayName;
            g_profile.profile_path = "<embedded>";
            g_profile.adapters = { "endfield_unity_pre_ui" };
        }

        reshade::register_overlay(nullptr, draw_settings);
        endfield_scene_state_tracking::register_events();
        EndfieldMcpTools::Register(module);

        reshade::register_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
        reshade::register_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
        reshade::register_event<reshade::addon_event::present>(on_present);
        reshade::register_event<reshade::addon_event::reshade_reloaded_effects>(on_effects_reloaded);
        reshade::register_event<reshade::addon_event::reshade_begin_effects>(on_begin_effects);
        reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(on_bind_render_targets);
        reshade::register_event<reshade::addon_event::clear_depth_stencil_view>(on_clear_depth_stencil_view);
        reshade::register_event<reshade::addon_event::destroy_resource>(on_destroy_resource);
        reshade::register_event<reshade::addon_event::destroy_resource_view>(on_destroy_resource_view);
        reshade::register_event<reshade::addon_event::draw>(on_draw);
        reshade::register_event<reshade::addon_event::draw_indexed>(on_draw_indexed);

        reshade::log_message(reshade::log_level::info,
            ("[UI Scene][ENDFIELD] isolated module active for " + executable + ".").c_str());
        return true;
    }

    void shutdown()
    {
        EndfieldSceneStage::SetRuntime(nullptr);
        EndfieldMcpTools::Unregister(g_addon_module);
        endfield_scene_state_tracking::unregister_events();

        reshade::unregister_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
        reshade::unregister_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
        reshade::unregister_event<reshade::addon_event::present>(on_present);
        reshade::unregister_event<reshade::addon_event::reshade_reloaded_effects>(on_effects_reloaded);
        reshade::unregister_event<reshade::addon_event::reshade_begin_effects>(on_begin_effects);
        reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(on_bind_render_targets);
        reshade::unregister_event<reshade::addon_event::clear_depth_stencil_view>(on_clear_depth_stencil_view);
        reshade::unregister_event<reshade::addon_event::destroy_resource>(on_destroy_resource);
        reshade::unregister_event<reshade::addon_event::destroy_resource_view>(on_destroy_resource_view);
        reshade::unregister_event<reshade::addon_event::draw>(on_draw);
        reshade::unregister_event<reshade::addon_event::draw_indexed>(on_draw_indexed);

        reshade::unregister_overlay(nullptr, draw_settings);
        std::lock_guard<std::mutex> lock(g_state_mutex);
        g_profile = {};
        g_runtime = nullptr;
        g_addon_module = nullptr;
    }
}

namespace EndfieldModule
{
    void SetFallbackReason(const char *reason)
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        g_profile.last_fallback_reason = reason != nullptr ? reason : "";
    }

    void ClearFallbackReason()
    {
        SetFallbackReason("");
    }

    ProfileState GetState()
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        return g_profile;
    }

    bool IsActive()
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        return g_profile.active;
    }

    const GameModuleDescriptor &GetDescriptor()
    {
        static const GameModuleDescriptor descriptor {
            kProfileId,
            kDisplayName,
            std::span<const std::wstring_view>(kExecutables),
            initialize,
            shutdown
        };
        return descriptor;
    }
}
