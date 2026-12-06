#pragma once

#include <reshade.hpp>
#include <cstdint>
#include <vector>

namespace EndfieldSceneStage
{
    constexpr uint32_t MAX_SRVS = 8;
struct SrvInfo
    {
        uint64_t resource = 0;
        uint64_t view = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t format = 0;
        uint32_t view_format = 0;
        uint32_t usage = 0;
        uint32_t bind_flags = 0;
        uint16_t mip_levels = 0;
        uint16_t array_size = 0;
        uint16_t samples = 0;
    };

    enum class TracePhase : uint32_t
    {
        unknown = 0,
        scene_geometry = 1,
        scene_color_copy = 2,
        pre_ui_overlay = 3,
        final_handoff = 4,
        post_ui = 5
    };

    enum class TraceTargetRole : uint32_t
    {
        unknown = 0,
        scene_color = 1,
        scene_copy = 2,
        composition = 3,
        backbuffer = 4,
        offscreen = 5
    };

    struct TraceDraw
    {
        uint64_t frame = 0;
        uint32_t ordinal = 0;
        uint32_t vertex_count = 0;
        uint32_t index_count = 0;
        uint32_t instance_count = 0;
        uint32_t topology = 0;
        uint64_t rt = 0;
        uint64_t dsv = 0;
        uint64_t pixel_shader = 0;
        uint64_t first_srv = 0;
        uint32_t first_srv_slot = 0;
        uint64_t srv_resources[MAX_SRVS] = {};
        uint64_t srv_views[MAX_SRVS] = {};
        uint32_t srv_slots[MAX_SRVS] = {};
        uint32_t srv_widths[MAX_SRVS] = {};
        uint32_t srv_heights[MAX_SRVS] = {};
        uint32_t srv_formats[MAX_SRVS] = {};
        uint32_t rt_count = 0;
        uint32_t rt_width = 0;
        uint32_t rt_height = 0;
        uint32_t rt_format = 0;
        uint32_t dsv_width = 0;
        uint32_t dsv_height = 0;
        uint32_t dsv_format = 0;
        uint32_t viewport_x = 0;
        uint32_t viewport_y = 0;
        uint32_t viewport_width = 0;
        uint32_t viewport_height = 0;
        uint32_t scissor_x = 0;
        uint32_t scissor_y = 0;
        uint32_t scissor_width = 0;
        uint32_t scissor_height = 0;
        uint32_t srv_count = 0;
        uint32_t srv_width = 0;
        uint32_t srv_height = 0;
        uint32_t srv_format = 0;
        uint32_t blend_src = 0;
        uint32_t blend_dst = 0;
        uint32_t depth_write_mask = 0;
        bool backbuffer = false;
        bool candidate = false;
        bool blend_enabled = false;
        bool depth_enabled = false;
        bool stencil_enabled = false;
        uint64_t rt_view = 0;
        uint64_t dsv_view = 0;
        uint32_t rt_view_format = 0;
        uint32_t dsv_view_format = 0;
        uint64_t vertex_shader = 0;
        uint64_t input_layout = 0;
        uint32_t blend_op = 0;
        uint32_t blend_src_alpha = 0;
        uint32_t blend_dst_alpha = 0;
        uint32_t color_write_mask = 0;
        uint32_t sample_mask = 0;
        uint32_t depth_func = 0;
        uint32_t stencil_read_mask = 0;
        uint32_t stencil_write_mask = 0;
        uint32_t stencil_front_func = 0;
        uint32_t stencil_back_func = 0;
        uint32_t stencil_reference = 0;
        uint32_t srv_view_formats[MAX_SRVS] = {};
        TracePhase phase = TracePhase::unknown;
        TraceTargetRole target_role = TraceTargetRole::unknown;
        bool scene_pending = false;
        bool scene_processed = false;
        bool scene_copy_recorded = false;
        bool direct_target_pending = false;
        bool fallback_rendered = false;
        bool scene_candidate = false;
        bool scene_color_copy_candidate = false;
        bool pre_ui_followup = false;
    };

    struct TraceCapture
    {
        uint64_t frame = 0;
        std::vector<TraceDraw> draws;
    };

    struct Stats
    {
        uint64_t bind_calls = 0;
        uint64_t draw_calls = 0;
        uint64_t depth_bind_calls = 0;
        uint64_t backbuffer_bind_calls = 0;
        uint64_t candidate_draws = 0;
        uint64_t fallback_renders = 0;
        uint64_t fallback_view_failures = 0;
        uint32_t last_vertex_count = 0;
        uint32_t last_index_count = 0;
        uint32_t last_rt_count = 0;
        uint64_t last_rt = 0;
        uint64_t last_dsv = 0;
        bool last_backbuffer = false;
        bool last_candidate = false;
        bool unity_mode = false;
        bool last_blend_enabled = false;
        uint64_t last_srv = 0;
        uint32_t last_srv_width = 0;
        uint32_t last_srv_height = 0;
        uint32_t last_srv_format = 0;
        uint32_t last_rt_format = 0;
        uint32_t last_srv_count = 0;
        SrvInfo last_srvs[MAX_SRVS] = {};
        uint32_t effect_techniques = 0;
        uint32_t enabled_techniques = 0;
        uint64_t last_scene_depth = 0;
        uint64_t last_scene_depth_draws = 0;
        uint64_t last_scene_depth_indices = 0;
        uint64_t last_generic_depth_selected = 0;
        uint64_t last_generic_depth_override = 0;
        uint32_t generic_depth_available = 0;
        uint32_t depth_override_matched = 0;
        uint32_t generic_depth_backup = 0;
        uint64_t scaled_effect_frames = 0;
        uint64_t blit_failures = 0;
        uint64_t source_view_failures = 0;
        uint64_t effect_target_failures = 0;
        uint64_t blitter_init_failures = 0;
        uint64_t blit_draw_failures = 0;
        uint64_t scene_effect_begin_calls = 0;
        uint64_t present_effect_begin_calls = 0;
        uint64_t ui_only_guard_frames = 0;
        uint64_t square_scene_skip_frames = 0;
        uint64_t composition_depth_captures = 0;
        uint64_t composition_depth_failures = 0;
        uint64_t composition_depth_effect_frames = 0;
        uint64_t composition_depth_effect_begins = 0;
        uint64_t composition_depth_source_resource = 0;
        uint32_t composition_depth_source_width = 0;
        uint32_t composition_depth_source_height = 0;
        uint32_t composition_depth_source_view_format = 0;
        uint32_t composition_depth_target_width = 0;
        uint32_t composition_depth_target_height = 0;
        uint64_t depth_flip_frames = 0;
        uint64_t depth_flip_failures = 0;
        uint64_t direct_depth_frames = 0;
        uint64_t direct_depth_failures = 0;
        uint64_t probe_before_nonzero = 0;
        uint64_t probe_before_checksum = 0;
        uint32_t probe_before_max = 0;
        uint64_t probe_after_nonzero = 0;
        uint64_t probe_after_checksum = 0;
        uint32_t probe_after_max = 0;
        int32_t depth_probe_identity_score = 0;
        int32_t depth_probe_flip_score = 0;
        uint32_t depth_probe_status = 0;
        uint32_t depth_probe_error = 0;
        uint32_t selected_depth_format = 0;
        uint32_t selected_depth_width = 0;
        uint32_t selected_depth_height = 0;
        uint32_t selected_depth_samples = 0;
        uint32_t target_depth_format = 0;
        uint32_t target_depth_width = 0;
        uint32_t target_depth_height = 0;
        uint32_t target_depth_samples = 0;
        uint32_t selected_depth_min_x = 0;
        uint32_t selected_depth_min_y = 0;
        uint32_t selected_depth_max_x = 0;
        uint32_t selected_depth_max_y = 0;
        uint64_t selected_depth_nonclear = 0;
        uint32_t target_depth_min_x = 0;
        uint32_t target_depth_min_y = 0;
        uint32_t target_depth_max_x = 0;
        uint32_t target_depth_max_y = 0;
        uint64_t target_depth_nonclear = 0;
        uint64_t endfield_candidate_frames = 0;
        uint64_t endfield_boundary_frames = 0;
        uint64_t endfield_scene_failures = 0;
        uint64_t endfield_depth_clear_resource = 0;
        bool endfield_scene_pending = false;
        bool endfield_scene_processed = false;
        uint64_t endfield_view_resets = 0;
        uint64_t endfield_destroy_events = 0;
        uint64_t endfield_cache_invalidations = 0;
        uint64_t endfield_scene_color_copy_candidates = 0;
        uint64_t endfield_pre_ui_followup_hits = 0;
    };
void SetRuntime(reshade::api::effect_runtime *runtime);
    void OnPresent();
    void OnBindRenderTargets(reshade::api::command_list *cmd_list, uint32_t count, const reshade::api::resource_view *rtvs, reshade::api::resource_view dsv);
    void OnClearDepthStencil(reshade::api::resource_view dsv);
    void OnDestroyResource(reshade::api::resource resource);
    void OnDestroyResourceView(reshade::api::resource_view view);
    void OnDraw(reshade::api::command_list *cmd_list, uint32_t vertex_count, uint32_t instance_count,
        uint32_t first_vertex, uint32_t instance_offset);
    void OnDrawIndexed(reshade::api::command_list *cmd_list, uint32_t index_count, uint32_t instance_count,
        uint32_t first_index, int32_t vertex_offset, uint32_t instance_offset);
    bool ConsumeSkipDraw();
    void OnEffectsReloaded(reshade::api::effect_runtime *runtime);
    void OnBeginEffects(reshade::api::effect_runtime *runtime);
    Stats GetStats();
    TraceCapture GetTrace();
}
