#include "EndfieldMcpTools.h"

#include "EndfieldModuleState.h"
#include "EndfieldMcpApi.h"
#include "EndfieldSceneStage.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <string>

using json = nlohmann::ordered_json;

namespace
{
    constexpr const char *TOOL_NAME = "ui_scene_get_status";
    constexpr const char *TRACE_TOOL_NAME = "ui_scene_get_trace";
    constexpr const char *STATUS_SCHEMA = "{\"type\":\"object\",\"properties\":{},\"required\":[],\"additionalProperties\":false}";

    bool write_result(const json &value, char *result_json, size_t *result_size)
    {
        if (result_size == nullptr)
            return false;

        const std::string text = value.dump();
        const size_t required_size = text.size() + 1;
        if (result_json == nullptr)
        {
            *result_size = required_size;
            return true;
        }
        if (*result_size < required_size)
        {
            *result_size = required_size;
            return false;
        }

        std::memcpy(result_json, text.c_str(), required_size);
        *result_size = required_size;
        return true;
    }

    std::string mode_name(const EndfieldModule::ProfileState &)
    {
        return "endfield_unity_pre_ui";
    }

    json status()
    {
        const EndfieldSceneStage::Stats fallback = EndfieldSceneStage::GetStats();
        const EndfieldModule::ProfileState profile = EndfieldModule::GetState();
        json profile_adapters = json::array();
        for (const std::string &adapter : profile.adapters)
            profile_adapters.push_back(adapter);
        json srvs = json::array();
        for (uint32_t index = 0; index < EndfieldSceneStage::MAX_SRVS; ++index)
        {
            const EndfieldSceneStage::SrvInfo &srv = fallback.last_srvs[index];
            if (srv.view == 0)
                continue;
            srvs.push_back(json {
                { "resource", srv.resource },
                { "view", srv.view },
                { "width", srv.width },
                { "height", srv.height },
                { "format", srv.format },
                { "view_format", srv.view_format },
                { "usage", srv.usage },
                { "bind_flags", srv.bind_flags },
                { "mip_levels", srv.mip_levels },
                { "array_size", srv.array_size },
                { "samples", srv.samples }
            });
        }
        return json {
            { "plugin", "屏蔽UI污染" },
            { "stage", "PROFILED_PRE_UI" },
            { "mode", mode_name(profile) },
            { "profile", json {
                { "initialized", profile.initialized },
                { "active", profile.active },
                { "executable", profile.executable_name },
                { "id", profile.profile_id },
                { "display_name", profile.display_name },
                { "path", profile.profile_path },
                { "adapters", profile_adapters },
                { "selection_error", profile.selection_error },
                { "last_fallback_reason", profile.last_fallback_reason }
            } },
            { "effect_techniques", fallback.effect_techniques },
            { "enabled_techniques", fallback.enabled_techniques },
            { "last_scene_depth", fallback.last_scene_depth },
            { "last_scene_depth_draws", fallback.last_scene_depth_draws },
            { "last_scene_depth_indices", fallback.last_scene_depth_indices },
            { "last_generic_depth_selected", fallback.last_generic_depth_selected },
            { "last_generic_depth_override", fallback.last_generic_depth_override },
            { "generic_depth_available", fallback.generic_depth_available },
            { "depth_override_matched", fallback.depth_override_matched },
            { "generic_depth_backup", fallback.generic_depth_backup },
            { "scaled_effect_frames", fallback.scaled_effect_frames },
            { "blit_failures", fallback.blit_failures },
            { "source_view_failures", fallback.source_view_failures },
            { "effect_target_failures", fallback.effect_target_failures },
            { "blitter_init_failures", fallback.blitter_init_failures },
            { "blit_draw_failures", fallback.blit_draw_failures },
            { "scene_effect_begin_calls", fallback.scene_effect_begin_calls },
            { "present_effect_begin_calls", fallback.present_effect_begin_calls },
            { "ui_only_guard_frames", fallback.ui_only_guard_frames },
            { "square_scene_skip_frames", fallback.square_scene_skip_frames },
            { "composition_depth_captures", fallback.composition_depth_captures },
            { "composition_depth_failures", fallback.composition_depth_failures },
            { "composition_depth_effect_frames", fallback.composition_depth_effect_frames },
            { "composition_depth_effect_begins", fallback.composition_depth_effect_begins },
            { "composition_depth_source_resource", fallback.composition_depth_source_resource },
            { "composition_depth_source_width", fallback.composition_depth_source_width },
            { "composition_depth_source_height", fallback.composition_depth_source_height },
            { "composition_depth_source_view_format", fallback.composition_depth_source_view_format },
            { "composition_depth_target_width", fallback.composition_depth_target_width },
            { "composition_depth_target_height", fallback.composition_depth_target_height },

            { "depth_flip_frames", fallback.depth_flip_frames },
            { "depth_flip_failures", fallback.depth_flip_failures },
            { "direct_depth_frames", fallback.direct_depth_frames },
            { "direct_depth_failures", fallback.direct_depth_failures },
            { "probe_before_nonzero", fallback.probe_before_nonzero },
            { "probe_before_checksum", fallback.probe_before_checksum },
            { "probe_before_max", fallback.probe_before_max },
            { "probe_after_nonzero", fallback.probe_after_nonzero },
            { "probe_after_checksum", fallback.probe_after_checksum },
            { "probe_after_max", fallback.probe_after_max },
            { "depth_probe_identity_score", fallback.depth_probe_identity_score },
            { "depth_probe_flip_score", fallback.depth_probe_flip_score },
            { "depth_probe_status", fallback.depth_probe_status },
            { "depth_probe_error", fallback.depth_probe_error },
            { "selected_depth_format", fallback.selected_depth_format },
            { "selected_depth_width", fallback.selected_depth_width },
            { "selected_depth_height", fallback.selected_depth_height },
            { "selected_depth_samples", fallback.selected_depth_samples },
            { "target_depth_format", fallback.target_depth_format },
            { "target_depth_width", fallback.target_depth_width },
            { "target_depth_height", fallback.target_depth_height },
            { "target_depth_samples", fallback.target_depth_samples },
            { "selected_depth_min_x", fallback.selected_depth_min_x },
            { "selected_depth_min_y", fallback.selected_depth_min_y },
            { "selected_depth_max_x", fallback.selected_depth_max_x },
            { "selected_depth_max_y", fallback.selected_depth_max_y },
            { "selected_depth_nonclear", fallback.selected_depth_nonclear },
            { "target_depth_min_x", fallback.target_depth_min_x },
            { "target_depth_min_y", fallback.target_depth_min_y },
            { "target_depth_max_x", fallback.target_depth_max_x },
            { "target_depth_max_y", fallback.target_depth_max_y },
            { "target_depth_nonclear", fallback.target_depth_nonclear },
            { "endfield_candidate_frames", fallback.endfield_candidate_frames },
            { "endfield_boundary_frames", fallback.endfield_boundary_frames },
            { "endfield_scene_failures", fallback.endfield_scene_failures },
            { "endfield_depth_clear_resource", fallback.endfield_depth_clear_resource },
            { "endfield_scene_pending", fallback.endfield_scene_pending },
            { "endfield_scene_processed", fallback.endfield_scene_processed },
            { "endfield_view_resets", fallback.endfield_view_resets },
            { "endfield_destroy_events", fallback.endfield_destroy_events },
            { "endfield_cache_invalidations", fallback.endfield_cache_invalidations },
            { "endfield_scene_color_copy_candidates", fallback.endfield_scene_color_copy_candidates },
            { "endfield_pre_ui_followup_hits", fallback.endfield_pre_ui_followup_hits },
            { "fallback", json {
                { "bind_calls", fallback.bind_calls },
                { "draw_calls", fallback.draw_calls },
                { "depth_bind_calls", fallback.depth_bind_calls },
                { "backbuffer_bind_calls", fallback.backbuffer_bind_calls },
                { "candidate_draws", fallback.candidate_draws },
                { "fallback_renders", fallback.fallback_renders },
                { "fallback_view_failures", fallback.fallback_view_failures },
                { "last_vertex_count", fallback.last_vertex_count },
                { "last_index_count", fallback.last_index_count },
                { "last_rt", fallback.last_rt },
                { "last_dsv", fallback.last_dsv },
                { "last_backbuffer", fallback.last_backbuffer },
                { "last_candidate", fallback.last_candidate },
                { "unity_mode", fallback.unity_mode },
                { "last_blend_enabled", fallback.last_blend_enabled },
                { "last_srv", fallback.last_srv },
                { "last_srv_width", fallback.last_srv_width },
                { "last_srv_height", fallback.last_srv_height },
                { "last_srv_format", fallback.last_srv_format },
                { "last_rt_format", fallback.last_rt_format },
                { "last_srv_count", fallback.last_srv_count },
                { "srvs", srvs }
            } }
        };
    }

    bool tool_callback(const char *, void *, char *result_json, size_t *result_size)
    {
        return write_result(status(), result_json, result_size);
    }

    const char *trace_phase_name(EndfieldSceneStage::TracePhase phase)
    {
        switch (phase)
        {
        case EndfieldSceneStage::TracePhase::scene_geometry: return "scene_geometry";
        case EndfieldSceneStage::TracePhase::scene_color_copy: return "scene_color_copy";
        case EndfieldSceneStage::TracePhase::pre_ui_overlay: return "pre_ui_overlay";
        case EndfieldSceneStage::TracePhase::final_handoff: return "final_handoff";
        case EndfieldSceneStage::TracePhase::post_ui: return "post_ui";
        default: return "unknown";
        }
    }

    const char *trace_target_role_name(EndfieldSceneStage::TraceTargetRole role)
    {
        switch (role)
        {
        case EndfieldSceneStage::TraceTargetRole::scene_color: return "scene_color";
        case EndfieldSceneStage::TraceTargetRole::scene_copy: return "scene_copy";
        case EndfieldSceneStage::TraceTargetRole::composition: return "composition";
        case EndfieldSceneStage::TraceTargetRole::backbuffer: return "backbuffer";
        case EndfieldSceneStage::TraceTargetRole::offscreen: return "offscreen";
        default: return "unknown";
        }
    }

    json trace()
    {
        const EndfieldSceneStage::TraceCapture capture = EndfieldSceneStage::GetTrace();
        json draws = json::array();
        for (const EndfieldSceneStage::TraceDraw &draw : capture.draws)
        {
            draws.push_back(json {
                { "ordinal", draw.ordinal },
                { "vertices", draw.vertex_count },
                { "indices", draw.index_count },
                { "instances", draw.instance_count },
                { "topology", draw.topology },
                { "rt", draw.rt },
                { "dsv", draw.dsv },
                { "pixel_shader", draw.pixel_shader },
                { "first_srv", draw.first_srv },
                { "first_srv_slot", draw.first_srv_slot },
                { "srv_slots", draw.srv_slots },
                { "rt_count", draw.rt_count },
                { "rt_width", draw.rt_width },
                { "rt_height", draw.rt_height },
                { "rt_format", draw.rt_format },
                { "dsv_width", draw.dsv_width },
                { "dsv_height", draw.dsv_height },
                { "dsv_format", draw.dsv_format },
                { "viewport_x", draw.viewport_x },
                { "viewport_y", draw.viewport_y },
                { "viewport_width", draw.viewport_width },
                { "viewport_height", draw.viewport_height },
                { "scissor_x", draw.scissor_x },
                { "scissor_y", draw.scissor_y },
                { "scissor_width", draw.scissor_width },
                { "scissor_height", draw.scissor_height },
                { "srv_count", draw.srv_count },
                { "srv_width", draw.srv_width },
                { "srv_height", draw.srv_height },
                { "srv_format", draw.srv_format },
                { "srv_resources", draw.srv_resources },
                { "srv_widths", draw.srv_widths },
                { "srv_heights", draw.srv_heights },
                { "srv_formats", draw.srv_formats },
                { "blend_src", draw.blend_src },
                { "blend_dst", draw.blend_dst },
                { "depth_write_mask", draw.depth_write_mask },
                { "backbuffer", draw.backbuffer },
                { "candidate", draw.candidate },
                { "blend_enabled", draw.blend_enabled },
                { "depth_enabled", draw.depth_enabled },
                { "stencil_enabled", draw.stencil_enabled },
                { "phase", trace_phase_name(draw.phase) },
                { "target_role", trace_target_role_name(draw.target_role) },
                { "rt_view", draw.rt_view },
                { "dsv_view", draw.dsv_view },
                { "rt_view_format", draw.rt_view_format },
                { "dsv_view_format", draw.dsv_view_format },
                { "vertex_shader", draw.vertex_shader },
                { "input_layout", draw.input_layout },
                { "blend_op", draw.blend_op },
                { "blend_src_alpha", draw.blend_src_alpha },
                { "blend_dst_alpha", draw.blend_dst_alpha },
                { "color_write_mask", draw.color_write_mask },
                { "sample_mask", draw.sample_mask },
                { "depth_func", draw.depth_func },
                { "stencil_read_mask", draw.stencil_read_mask },
                { "stencil_write_mask", draw.stencil_write_mask },
                { "stencil_front_func", draw.stencil_front_func },
                { "stencil_back_func", draw.stencil_back_func },
                { "stencil_reference", draw.stencil_reference },
                { "srv_view_formats", draw.srv_view_formats },
                { "scene_pending", draw.scene_pending },
                { "scene_processed", draw.scene_processed },
                { "scene_copy_recorded", draw.scene_copy_recorded },
                { "direct_target_pending", draw.direct_target_pending },
                { "fallback_rendered", draw.fallback_rendered },
                { "scene_candidate", draw.scene_candidate },
                { "scene_color_copy_candidate", draw.scene_color_copy_candidate },
                { "pre_ui_followup", draw.pre_ui_followup }
            });
        }
        return json {
            { "frame", capture.frame },
            { "draw_count", capture.draws.size() },
            { "draws", draws }
        };
    }

    bool trace_callback(const char *, void *, char *result_json, size_t *result_size)
    {
        return write_result(trace(), result_json, result_size);
    }
}

bool EndfieldMcpTools::Register(HMODULE module)
{
    const McpToolDesc tool {
        TOOL_NAME,
        "Read the matched game profile, fallback reason, and pre-UI rendering counters.",
        STATUS_SCHEMA,
        nullptr
    };
    const McpToolDesc trace_tool {
        TRACE_TOOL_NAME,
        "Read the most recent complete frame's draw order and render-state boundary data.",
        STATUS_SCHEMA,
        nullptr
    };
    const bool status_registered = McpApi::register_tool(module, tool, tool_callback);
    const bool trace_registered = McpApi::register_tool(module, trace_tool, trace_callback);
    return status_registered && trace_registered;
}

void EndfieldMcpTools::Unregister(HMODULE module)
{
    McpApi::unregister_tools(module);
}
