#include "McpTools.h"

#include "DlssStage.h"
#include "GameProfile.h"
#include "McpApi.h"
#include "SceneStage.h"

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

    json status()
    {
        const DlssStage::Stats stats = DlssStage::GetStats();
        const SceneStage::Stats fallback = SceneStage::GetStats();
        const GameProfile::State profile = GameProfile::GetState();
        json profile_adapters = json::array();
        for (const std::string &adapter : profile.adapters)
            profile_adapters.push_back(adapter);
        json srvs = json::array();
        for (uint32_t index = 0; index < SceneStage::MAX_SRVS; ++index)
        {
            const SceneStage::SrvInfo &srv = fallback.last_srvs[index];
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
            { "hooked", DlssStage::IsHooked() },
            { "render_count", stats.render_calls },
            { "evaluate_calls", stats.evaluate_calls },
            { "output_present", stats.output_present },
            { "key_shape_matches", stats.key_shape_matches },
            { "size_matches", stats.size_matches },
            { "dimension_mismatches", stats.dimension_mismatches },
            { "view_failures", stats.view_failures },
            { "last_output_resource", stats.last_output_resource },
            { "output_width", stats.output_width },
            { "output_height", stats.output_height },
            { "back_buffer_width", stats.back_buffer_width },
            { "back_buffer_height", stats.back_buffer_height },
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

    json trace()
    {
        const SceneStage::TraceCapture capture = SceneStage::GetTrace();
        json draws = json::array();
        for (const SceneStage::TraceDraw &draw : capture.draws)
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
                { "stencil_enabled", draw.stencil_enabled }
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

bool McpTools::Register(HMODULE module)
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

void McpTools::Unregister(HMODULE module)
{
    McpApi::unregister_tools(module);
}
