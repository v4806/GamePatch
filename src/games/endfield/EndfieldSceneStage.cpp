#include "EndfieldSceneStage.h"

#include "EndfieldModuleState.h"

#include <Windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace
{
    struct __declspec(uuid("7c6363c7-f94e-437a-9160-141782c44a98")) GenericDepthData
    {
        reshade::api::resource selected_depth_stencil {};
        reshade::api::resource override_depth_stencil {};
        reshade::api::resource_view selected_shader_resource {};
        bool using_backup_texture = false;
    };

    GenericDepthData *get_generic_depth_data(reshade::api::effect_runtime *runtime)
    {
        if (runtime == nullptr)
            return nullptr;
        uint64_t data = 0;
        runtime->get_private_data(reinterpret_cast<const uint8_t *>(&__uuidof(GenericDepthData)), &data);
        return reinterpret_cast<GenericDepthData *>(static_cast<uintptr_t>(data));
    }

    std::atomic<reshade::api::effect_runtime *> g_runtime { nullptr };
    std::atomic<bool> g_ready { false };
    std::atomic<bool> g_unity_mode { false };
std::atomic<uint64_t> g_back_buffer_handle { 0 };
    std::atomic<uint64_t> g_bind_calls { 0 };
    std::atomic<uint64_t> g_draw_calls { 0 };
    std::atomic<uint64_t> g_depth_bind_calls { 0 };
    std::atomic<uint64_t> g_backbuffer_bind_calls { 0 };
    std::atomic<uint64_t> g_candidate_draws { 0 };
    std::atomic<uint64_t> g_fallback_renders { 0 };
    std::atomic<uint64_t> g_fallback_view_failures { 0 };
    std::atomic<uint32_t> g_back_buffer_width { 0 };
    std::atomic<uint32_t> g_back_buffer_height { 0 };
    std::atomic<uint32_t> g_effect_techniques { 0 };
    std::atomic<uint32_t> g_enabled_techniques { 0 };
    std::atomic<uint64_t> g_last_scene_depth { 0 };
    std::atomic<uint64_t> g_last_generic_depth_selected { 0 };
    std::atomic<uint64_t> g_last_generic_depth_override { 0 };
    std::atomic<uint32_t> g_generic_depth_available { 0 };
    std::atomic<uint32_t> g_depth_override_matched { 0 };
    std::atomic<uint32_t> g_generic_depth_backup { 0 };
    std::atomic<uint64_t> g_generic_depth_view_handle { 0 };
    std::atomic<bool> g_generic_depth_view_valid { false };

    std::mutex g_trace_mutex;
    std::vector<EndfieldSceneStage::TraceDraw> g_frame_trace;
    std::vector<EndfieldSceneStage::TraceDraw> g_trace_snapshot;
    uint64_t g_trace_frame = 0;
    uint64_t g_trace_snapshot_frame = 0;

    struct SceneTargetViews
    {
        uint64_t resource = 0;
        uint32_t format = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        reshade::api::resource_view rtv {};
        reshade::api::resource_view rtv_srgb {};
    };

    struct DepthTargetView
    {
        uint64_t resource = 0;
        uint32_t format = 0;
        reshade::api::resource_view view {};
    };


    struct EffectTarget
    {
        uint32_t width = 0;
        uint32_t height = 0;
        reshade::api::format format = reshade::api::format::unknown;
        reshade::api::format view_format = reshade::api::format::unknown;
        reshade::api::resource resource {};
        ID3D11Texture2D *native_texture = nullptr;
        reshade::api::resource_view rtv {};
        reshade::api::resource_view rtv_srgb {};
        reshade::api::resource_view srv {};
    };

    struct SourceTargetView
    {
        uint64_t resource = 0;
        uint32_t format = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        ID3D11Texture2D *copy_texture = nullptr;
        ID3D11ShaderResourceView *view = nullptr;
    };

    struct CompositionDepthTarget
    {
        uint32_t width = 0;
        uint32_t height = 0;
        reshade::api::resource resource {};
        ID3D11Texture2D *native_texture = nullptr;
        reshade::api::resource_view rtv {};
        reshade::api::resource_view srv {};
    };

    class Blitter
    {
    public:
        bool initialize(ID3D11Device *device);
        void destroy();
        bool draw(ID3D11DeviceContext *context, ID3D11ShaderResourceView *source, ID3D11RenderTargetView *target,
            uint32_t width, uint32_t height, bool flip_y = false, bool preserve_target_state = false);
        bool draw_alpha(ID3D11DeviceContext *context, ID3D11ShaderResourceView *source,
            ID3D11RenderTargetView *target, uint32_t width, uint32_t height);
        bool draw_composition_depth(ID3D11DeviceContext *context, ID3D11ShaderResourceView *depth,
            ID3D11RenderTargetView *target, uint32_t width, uint32_t height,
            uint32_t index_count, uint32_t instance_count, uint32_t first_index, int32_t vertex_offset,
            uint32_t first_instance, bool replay_original_geometry = false, bool clear_target = true);


    private:
        HMODULE _compiler_module = nullptr;
        ID3D11VertexShader *_vertex_shader = nullptr;
        ID3D11PixelShader *_pixel_shader = nullptr;
        ID3D11PixelShader *_pixel_shader_flip = nullptr;
        ID3D11PixelShader *_pixel_shader_alpha = nullptr;
        ID3D11PixelShader *_pixel_shader_composition_depth = nullptr;
        ID3D11SamplerState *_sampler = nullptr;
        ID3D11SamplerState *_point_sampler = nullptr;
        ID3D11BlendState *_alpha_blend = nullptr;
    };

    std::mutex g_view_mutex;
    std::recursive_mutex g_runtime_lifecycle_mutex;
    SceneTargetViews g_scene_target_views;
    DepthTargetView g_depth_target_view;
    SourceTargetView g_source_target_view;
    CompositionDepthTarget g_composition_depth_target;
    CompositionDepthTarget g_scaled_depth_target;
    CompositionDepthTarget g_endfield_early_depth_target;
    EffectTarget g_effect_target;
    EffectTarget g_endfield_early_color_target;
    Blitter g_blitter;
    thread_local bool g_rendering_scene = false;

    std::mutex g_state_mutex;
    reshade::api::resource_view g_current_rtv {};
    reshade::api::resource g_current_rt {};
    reshade::api::resource g_current_dsv {};
    uint32_t g_current_rt_count = 0;
    uint64_t g_last_rt = 0;
    uint64_t g_last_dsv = 0;
    uint32_t g_last_vertex_count = 0;
    uint32_t g_last_index_count = 0;
    uint32_t g_last_rt_count = 0;
    bool g_last_backbuffer = false;
    bool g_last_candidate = false;
    bool g_last_blend_enabled = false;
    uint64_t g_last_srv = 0;
    uint32_t g_last_srv_width = 0;
    uint32_t g_last_srv_height = 0;
    uint32_t g_last_srv_format = 0;
    uint32_t g_last_rt_format = 0;
    uint32_t g_last_srv_count = 0;
    EndfieldSceneStage::SrvInfo g_last_srvs[EndfieldSceneStage::MAX_SRVS] = {};

    bool g_saw_depth_this_frame = false;
    bool g_fallback_rendered_this_frame = false;
    std::atomic<bool> g_frame_has_scene_geometry { false };
    std::atomic<bool> g_frame_has_offscreen_scene_target { false };
    std::atomic<bool> g_frame_has_non_handoff_scene_geometry { false };
    std::atomic<bool> g_skip_reshade_for_scene { false };
    bool g_scene_attempted_this_frame = false;
    bool g_has_pending_scene_target = false;
    reshade::api::resource g_pending_scene_target {};
    reshade::api::resource g_pending_scene_depth {};
    reshade::api::resource g_pending_scene_effect_depth {};
    bool g_pending_scene_depth_flip = false;
    bool g_endfield_handoff_seen_this_frame = false;
    bool g_endfield_second_handoff_seen_this_frame = false;
    bool g_endfield_two_stage_scene = false;
    reshade::api::resource g_endfield_first_handoff_target {};
    reshade::api::resource g_endfield_first_handoff_depth {};
    bool g_pending_scene_direct_target = false;
    bool g_direct_scene_composite_seen = false;
    reshade::api::resource g_endfield_handoff_target {};
    reshade::api::resource g_endfield_scene_copy_target {};
    uint64_t g_endfield_scene_copy_depth = 0;

    constexpr uint32_t ENDFIELD_FULL_FRAME_BYPASS_RELEASE_HOLD_FRAMES = 8;
    std::atomic<bool> g_endfield_full_frame_bypass_armed { false };
    bool g_endfield_full_frame_bypass_this_frame = false;
    bool g_endfield_full_frame_bypass_marker_seen = false;
    uint32_t g_endfield_full_frame_bypass_release_frames = 0;

    constexpr uint32_t TRACE_SCENE_COPY_SLOTS = 8;
    std::atomic<uint64_t> g_trace_scene_copy_targets[TRACE_SCENE_COPY_SLOTS] = {};
    std::atomic<uint64_t> g_trace_scene_copy_depths[TRACE_SCENE_COPY_SLOTS] = {};
    std::atomic<uint32_t> g_trace_scene_copy_candidate_count { 0 };
    std::atomic<uint32_t> g_trace_scene_copy_matched_mask { 0 };
    std::atomic<uint64_t> g_trace_scene_copy_target { 0 };
    std::atomic<uint64_t> g_trace_scene_copy_depth { 0 };
    std::atomic<bool> g_trace_scene_copy_pending { false };
    std::atomic<uint64_t> g_trace_scene_color_copy_candidates { 0 };
    std::atomic<uint64_t> g_trace_pre_ui_followup_hits { 0 };
    bool g_skip_current_draw = false;
    bool g_pending_composed_scene_effect = false;
    reshade::api::resource g_pending_composed_scene_target {};
    uint64_t g_composition_depth_override_view = 0;

    std::atomic<uint64_t> g_endfield_depth_clear_resource { 0 };
    bool g_endfield_scene_pending = false;
    bool g_endfield_scene_processed = false;
    reshade::api::resource g_endfield_scene_target {};
    reshade::api::resource g_endfield_scene_depth {};
    bool g_endfield_early_scene_pending = false;
    reshade::api::resource g_endfield_early_scene_target {};
    reshade::api::resource g_endfield_early_scene_draw_depth {};
    reshade::api::resource g_endfield_early_scene_effect_depth {};
    std::atomic<uint64_t> g_endfield_candidate_frames { 0 };
    std::atomic<uint64_t> g_endfield_boundary_frames { 0 };
    std::atomic<uint64_t> g_endfield_scene_failures { 0 };
    std::atomic<uint32_t> g_endfield_early_failure_stage { 0 };
    std::atomic<uint64_t> g_endfield_view_resets { 0 };
    std::atomic<uint64_t> g_endfield_destroy_events { 0 };
    std::atomic<uint64_t> g_endfield_cache_invalidations { 0 };
    std::atomic<bool> g_endfield_view_cache_invalidated { false };
    std::atomic<uint64_t> g_endfield_cached_target_resource { 0 };
    std::atomic<uint64_t> g_endfield_cached_depth_resource { 0 };

    // A/B switch: false samples Endfield state only; true enables the isolated handoff injection.
    constexpr bool kEndfieldInjectionEnabled = true;

    std::unordered_map<uint64_t, uint64_t> g_frame_depth_by_rt;
    std::unordered_map<uint64_t, uint64_t> g_frame_depth_by_size;

    struct DepthSrvView
    {
        uint64_t view = 0;
        uint32_t view_format = 0;
    };
    std::unordered_map<uint64_t, DepthSrvView> g_frame_depth_srv_by_size;

    struct DepthUsage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint64_t draws = 0;
        uint64_t vertices = 0;
        uint64_t indices = 0;
    };

    std::unordered_map<uint64_t, DepthUsage> g_frame_depth_usage;
    std::unordered_set<uint64_t> g_frame_processed_scene_sources;

    struct SquareSceneSource
    {
        uint64_t resource = 0;
        uint32_t width = 0;
        uint32_t height = 0;
    };
    std::vector<SquareSceneSource> g_frame_square_scene_sources;
    bool g_frame_has_square_scene_source = false;
    bool g_square_scene_batch_active = false;
    bool g_square_scene_batch_finalized = false;
    uint32_t g_square_scene_batch_expected = 0;
    uint32_t g_square_scene_batch_processed = 0;

    uint64_t g_pending_scene_depth_draws = 0;
    uint64_t g_pending_scene_depth_indices = 0;

    std::atomic<uint64_t> g_last_scene_depth_draws { 0 };
    std::atomic<uint64_t> g_last_scene_depth_indices { 0 };
    std::atomic<uint64_t> g_scaled_effect_frames { 0 };
    std::atomic<uint64_t> g_blit_failures { 0 };
    std::atomic<uint64_t> g_source_view_failures { 0 };
    std::atomic<uint64_t> g_effect_target_failures { 0 };
    std::atomic<uint64_t> g_blitter_init_failures { 0 };
    std::atomic<uint64_t> g_blit_draw_failures { 0 };
    std::atomic<uint64_t> g_scene_effect_begin_calls { 0 };
    std::atomic<uint64_t> g_present_effect_begin_calls { 0 };
    std::atomic<uint64_t> g_ui_only_guard_frames { 0 };
    std::atomic<uint64_t> g_square_scene_skip_frames { 0 };

    std::atomic<uint64_t> g_composition_depth_captures { 0 };
    std::atomic<uint32_t> g_depth_probe_runs { 0 };
    std::atomic<int32_t> g_depth_probe_identity_score { 0 };
    std::atomic<int32_t> g_depth_probe_flip_score { 0 };
    std::atomic<uint32_t> g_depth_probe_status { 0 };
    std::atomic<uint32_t> g_depth_probe_error { 0 };
    std::atomic<uint32_t> g_selected_depth_format { 0 };
    std::atomic<uint32_t> g_selected_depth_width { 0 };
    std::atomic<uint32_t> g_selected_depth_height { 0 };
    std::atomic<uint32_t> g_selected_depth_samples { 0 };
    std::atomic<uint32_t> g_target_depth_format { 0 };
    std::atomic<uint32_t> g_target_depth_width { 0 };
    std::atomic<uint32_t> g_target_depth_height { 0 };
    std::atomic<uint32_t> g_target_depth_samples { 0 };
    std::atomic<uint64_t> g_selected_depth_nonclear { 0 };
    std::atomic<uint64_t> g_target_depth_nonclear { 0 };
    std::atomic<uint64_t> g_probe_before_nonzero { 0 };
    std::atomic<uint64_t> g_probe_before_checksum { 0 };
    std::atomic<uint32_t> g_probe_before_max { 0 };
    std::atomic<uint64_t> g_probe_after_nonzero { 0 };
    std::atomic<uint64_t> g_probe_after_checksum { 0 };
    std::atomic<uint32_t> g_probe_after_max { 0 };
    std::atomic<uint64_t> g_composition_depth_failures { 0 };
    std::atomic<uint64_t> g_depth_flip_frames { 0 };
    std::atomic<uint64_t> g_depth_flip_failures { 0 };
    std::atomic<uint64_t> g_composition_depth_effect_frames { 0 };
    std::atomic<uint64_t> g_composition_depth_effect_begins { 0 };
    std::atomic<uint64_t> g_composition_depth_source_resource { 0 };
    std::atomic<uint32_t> g_composition_depth_source_width { 0 };
    std::atomic<uint32_t> g_composition_depth_source_height { 0 };
    std::atomic<uint32_t> g_composition_depth_source_view_format { 0 };
    std::atomic<uint32_t> g_composition_depth_target_width { 0 };
    std::atomic<uint32_t> g_composition_depth_target_height { 0 };

    void report_scene_failure(std::atomic<uint64_t> &counter, const char *reason)
    {
        const uint64_t count = counter.fetch_add(1, std::memory_order_relaxed) + 1;
        EndfieldModule::SetFallbackReason(reason);
        if (count == 1 || count % 300 == 0)
        {
            const std::string message = std::string("[UI Scene] ") + reason + " (count=" + std::to_string(count) + ")";
            reshade::log_message(reshade::log_level::warning, message.c_str());
        }
    }

    bool is_depth_resource_format(uint32_t format)
    {
        switch (format)
        {
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
        case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
        case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_D16_UNORM:
            return true;
        default:
            return false;
        }
    }

    bool is_depth_view_format(uint32_t format)
    {
        switch (format)
        {
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
        case DXGI_FORMAT_D16_UNORM:
            return true;
        default:
            return false;
        }
    }

    struct SavedBlitState
    {
        ID3D11InputLayout *input_layout = nullptr;
        D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
        ID3D11VertexShader *vertex_shader = nullptr;
        ID3D11PixelShader *pixel_shader = nullptr;
        ID3D11ShaderResourceView *pixel_srvs[8] = {};
        ID3D11SamplerState *pixel_samplers[16] = {};
        ID3D11RasterizerState *rasterizer_state = nullptr;
        UINT viewport_count = 0;
        D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
        UINT scissor_count = 0;
        D3D11_RECT scissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
        ID3D11BlendState *blend_state = nullptr;
        FLOAT blend_factor[4] = {};
        UINT sample_mask = 0;
        ID3D11DepthStencilState *depth_stencil_state = nullptr;
        UINT stencil_ref = 0;
        ID3D11RenderTargetView *render_targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
        ID3D11DepthStencilView *depth_stencil_view = nullptr;
        ID3D11Buffer *vertex_buffers[D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT] = {};
        UINT vertex_strides[D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT] = {};
        UINT vertex_offsets[D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT] = {};
        ID3D11Buffer *index_buffer = nullptr;
        DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
        UINT index_offset = 0;

        void capture(ID3D11DeviceContext *context)
        {
            viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
            scissor_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
            context->IAGetInputLayout(&input_layout);
            context->IAGetPrimitiveTopology(&topology);
            context->VSGetShader(&vertex_shader, nullptr, nullptr);
            context->PSGetShader(&pixel_shader, nullptr, nullptr);
            context->PSGetShaderResources(0, 8, pixel_srvs);
            context->PSGetSamplers(0, 16, pixel_samplers);
            context->RSGetState(&rasterizer_state);
            context->RSGetViewports(&viewport_count, viewports);
            context->RSGetScissorRects(&scissor_count, scissors);
            context->OMGetBlendState(&blend_state, blend_factor, &sample_mask);
            context->OMGetDepthStencilState(&depth_stencil_state, &stencil_ref);
            context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, render_targets, &depth_stencil_view);
            context->IAGetVertexBuffers(0, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT,
                vertex_buffers, vertex_strides, vertex_offsets);
            context->IAGetIndexBuffer(&index_buffer, &index_format, &index_offset);
        }

        void restore(ID3D11DeviceContext *context)
        {
            context->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, render_targets, depth_stencil_view);
            context->IASetInputLayout(input_layout);
            context->IASetPrimitiveTopology(topology);
            context->VSSetShader(vertex_shader, nullptr, 0);
            context->PSSetShader(pixel_shader, nullptr, 0);
            context->PSSetShaderResources(0, 8, pixel_srvs);
            context->PSSetSamplers(0, 16, pixel_samplers);
            context->RSSetState(rasterizer_state);
            context->RSSetViewports(viewport_count, viewports);
            context->RSSetScissorRects(scissor_count, scissors);
            context->OMSetBlendState(blend_state, blend_factor, sample_mask);
            context->OMSetDepthStencilState(depth_stencil_state, stencil_ref);
            context->IASetVertexBuffers(0, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT,
                vertex_buffers, vertex_strides, vertex_offsets);
            context->IASetIndexBuffer(index_buffer, index_format, index_offset);

            if (input_layout != nullptr) input_layout->Release();
            if (vertex_shader != nullptr) vertex_shader->Release();
            if (pixel_shader != nullptr) pixel_shader->Release();
            for (ID3D11ShaderResourceView *view : pixel_srvs)
                if (view != nullptr) view->Release();
            for (ID3D11SamplerState *sampler : pixel_samplers)
                if (sampler != nullptr) sampler->Release();
            if (rasterizer_state != nullptr) rasterizer_state->Release();
            if (blend_state != nullptr) blend_state->Release();
            if (depth_stencil_state != nullptr) depth_stencil_state->Release();
            for (ID3D11RenderTargetView *view : render_targets)
                if (view != nullptr) view->Release();
            if (depth_stencil_view != nullptr) depth_stencil_view->Release();
            for (ID3D11Buffer *buffer : vertex_buffers)
                if (buffer != nullptr) buffer->Release();
            if (index_buffer != nullptr) index_buffer->Release();
        }
    };

    bool Blitter::initialize(ID3D11Device *device)
    {
        if (_vertex_shader != nullptr && _pixel_shader != nullptr && _pixel_shader_flip != nullptr &&
            _pixel_shader_alpha != nullptr && _pixel_shader_composition_depth != nullptr &&
            _sampler != nullptr && _point_sampler != nullptr && _alpha_blend != nullptr)
            return true;

        _compiler_module = LoadLibraryW(L"d3dcompiler_47.dll");
        if (_compiler_module == nullptr)
            return false;

        using D3DCompileProc = HRESULT(WINAPI *)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *,
            LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
        const auto compile = reinterpret_cast<D3DCompileProc>(GetProcAddress(_compiler_module, "D3DCompile"));
        if (compile == nullptr)
            return false;

        static constexpr char shader_source[] = R"(
Texture2D Source : register(t0);
SamplerState SourceSampler : register(s0);
struct VSOut { float4 position : SV_Position; float2 uv : TEXCOORD0; };
VSOut VS(uint id : SV_VertexID)
{
    VSOut output;
    output.uv = float2((id << 1) & 2, id & 2);
    output.position = float4(output.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return output;
}
float4 PS(VSOut input) : SV_Target
{
    return Source.SampleLevel(SourceSampler, input.uv, 0);
}
float4 PSFlip(VSOut input) : SV_Target
{
    return Source.SampleLevel(SourceSampler, float2(input.uv.x, 1.0 - input.uv.y), 0);
}
float4 PSAlpha(VSOut input) : SV_Target
{
    return float4(0, 0, 0, Source.SampleLevel(SourceSampler, input.uv, 0).a);
}
struct CompositionDepthPSIn
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
    float4 data1 : TEXCOORD1;
    float4 data2 : TEXCOORD2;
};
float4 PSCompositionDepth(CompositionDepthPSIn input) : SV_Target
{
    // Keep the temporary depth in the same raw V orientation Generic Depth
    // exposes. Compare UV motion to SV_Position motion so the result does not
    // depend on the graphics API's derivative Y-axis convention.
    float source_v = input.uv.y;
    const float screen_dy = ddy(input.position.y);
    const float uv_dy = ddy(input.uv.y);
    if (screen_dy * uv_dy < 0.0)
        source_v = 1.0 - source_v;
    return float4(Source.SampleLevel(SourceSampler, float2(input.uv.x, source_v), 0).r, 0, 0, 1);
}
)";

        ID3DBlob *vertex_blob = nullptr;
        ID3DBlob *pixel_blob = nullptr;
        ID3DBlob *pixel_flip_blob = nullptr;
        ID3DBlob *pixel_alpha_blob = nullptr;
        ID3DBlob *pixel_composition_depth_blob = nullptr;
        ID3DBlob *errors = nullptr;
        const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        HRESULT result = compile(shader_source, sizeof(shader_source) - 1, "SceneStageBlit", nullptr, nullptr,
            "VS", "vs_5_0", flags, 0, &vertex_blob, &errors);
        if (SUCCEEDED(result))
            result = compile(shader_source, sizeof(shader_source) - 1, "SceneStageBlit", nullptr, nullptr,
                "PS", "ps_5_0", flags, 0, &pixel_blob, &errors);
        if (SUCCEEDED(result))
            result = compile(shader_source, sizeof(shader_source) - 1, "SceneStageBlit", nullptr, nullptr,
                "PSFlip", "ps_5_0", flags, 0, &pixel_flip_blob, &errors);
        if (SUCCEEDED(result))
            result = compile(shader_source, sizeof(shader_source) - 1, "SceneStageBlit", nullptr, nullptr,
                "PSAlpha", "ps_5_0", flags, 0, &pixel_alpha_blob, &errors);
        if (SUCCEEDED(result))
            result = compile(shader_source, sizeof(shader_source) - 1, "SceneStageBlit", nullptr, nullptr,
                "PSCompositionDepth", "ps_5_0", flags, 0, &pixel_composition_depth_blob, &errors);
        if (SUCCEEDED(result))
            result = device->CreateVertexShader(vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), nullptr, &_vertex_shader);
        if (SUCCEEDED(result))
            result = device->CreatePixelShader(pixel_blob->GetBufferPointer(), pixel_blob->GetBufferSize(), nullptr, &_pixel_shader);
        if (SUCCEEDED(result))
            result = device->CreatePixelShader(pixel_flip_blob->GetBufferPointer(), pixel_flip_blob->GetBufferSize(), nullptr, &_pixel_shader_flip);
        if (SUCCEEDED(result))
            result = device->CreatePixelShader(pixel_alpha_blob->GetBufferPointer(), pixel_alpha_blob->GetBufferSize(), nullptr, &_pixel_shader_alpha);
        if (SUCCEEDED(result))
            result = device->CreatePixelShader(pixel_composition_depth_blob->GetBufferPointer(), pixel_composition_depth_blob->GetBufferSize(), nullptr, &_pixel_shader_composition_depth);

        if (SUCCEEDED(result))
        {
            D3D11_SAMPLER_DESC desc = {};
            desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            desc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.MaxLOD = D3D11_FLOAT32_MAX;
            result = device->CreateSamplerState(&desc, &_sampler);
        }
        if (SUCCEEDED(result))
        {
            D3D11_SAMPLER_DESC desc = {};
            desc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
            desc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.MaxLOD = D3D11_FLOAT32_MAX;
            result = device->CreateSamplerState(&desc, &_point_sampler);
        }
        if (SUCCEEDED(result))
        {
            D3D11_BLEND_DESC desc = {};
            desc.RenderTarget[0].BlendEnable = TRUE;
            desc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
            desc.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
            desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            desc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
            desc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
            desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
            result = device->CreateBlendState(&desc, &_alpha_blend);
        }

        if (vertex_blob != nullptr) vertex_blob->Release();
        if (pixel_blob != nullptr) pixel_blob->Release();
        if (pixel_flip_blob != nullptr) pixel_flip_blob->Release();
        if (pixel_alpha_blob != nullptr) pixel_alpha_blob->Release();
        if (pixel_composition_depth_blob != nullptr) pixel_composition_depth_blob->Release();
        if (errors != nullptr) errors->Release();
        return SUCCEEDED(result) && _vertex_shader != nullptr && _pixel_shader != nullptr &&
            _pixel_shader_flip != nullptr && _pixel_shader_alpha != nullptr &&
            _pixel_shader_composition_depth != nullptr && _sampler != nullptr &&
            _point_sampler != nullptr && _alpha_blend != nullptr;
    }

    void Blitter::destroy()
    {
        if (_vertex_shader != nullptr) _vertex_shader->Release(), _vertex_shader = nullptr;
        if (_pixel_shader != nullptr) _pixel_shader->Release(), _pixel_shader = nullptr;
        if (_pixel_shader_flip != nullptr) _pixel_shader_flip->Release(), _pixel_shader_flip = nullptr;
        if (_pixel_shader_alpha != nullptr) _pixel_shader_alpha->Release(), _pixel_shader_alpha = nullptr;
        if (_pixel_shader_composition_depth != nullptr) _pixel_shader_composition_depth->Release(), _pixel_shader_composition_depth = nullptr;
        if (_sampler != nullptr) _sampler->Release(), _sampler = nullptr;
        if (_point_sampler != nullptr) _point_sampler->Release(), _point_sampler = nullptr;
        if (_alpha_blend != nullptr) _alpha_blend->Release(), _alpha_blend = nullptr;
        if (_compiler_module != nullptr) FreeLibrary(_compiler_module), _compiler_module = nullptr;
    }

    bool Blitter::draw(ID3D11DeviceContext *context, ID3D11ShaderResourceView *source, ID3D11RenderTargetView *target,
        uint32_t width, uint32_t height, bool flip_y, bool preserve_target_state)
    {
        if (context == nullptr || source == nullptr || target == nullptr || width == 0 || height == 0)
            return false;

        SavedBlitState state;
        state.capture(context);

        const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f };
        const D3D11_RECT scissor = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(_vertex_shader, nullptr, 0);
        context->PSSetShader(flip_y ? _pixel_shader_flip : _pixel_shader, nullptr, 0);
        context->OMSetRenderTargets(1, &target, preserve_target_state ? state.depth_stencil_view : nullptr);
        context->PSSetShaderResources(0, 1, &source);
        context->PSSetSamplers(0, 1, &_sampler);
        context->RSSetState(nullptr);
        context->RSSetViewports(1, &viewport);
        context->RSSetScissorRects(1, &scissor);
        if (!preserve_target_state)
        {
            context->OMSetBlendState(nullptr, nullptr, D3D11_DEFAULT_SAMPLE_MASK);
            context->OMSetDepthStencilState(nullptr, 0);
        }
        context->Draw(3, 0);

        state.restore(context);
        return true;
    }

    bool Blitter::draw_alpha(ID3D11DeviceContext *context, ID3D11ShaderResourceView *source,
        ID3D11RenderTargetView *target, uint32_t width, uint32_t height)
    {
        if (context == nullptr || source == nullptr || target == nullptr || width == 0 || height == 0)
            return false;

        SavedBlitState state;
        state.capture(context);

        const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f };
        const D3D11_RECT scissor = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(_vertex_shader, nullptr, 0);
        context->PSSetShader(_pixel_shader_alpha, nullptr, 0);
        context->OMSetRenderTargets(1, &target, nullptr);
        context->PSSetShaderResources(0, 1, &source);
        context->PSSetSamplers(0, 1, &_sampler);
        context->RSSetState(nullptr);
        context->RSSetViewports(1, &viewport);
        context->RSSetScissorRects(1, &scissor);
        context->OMSetBlendState(_alpha_blend, nullptr, D3D11_DEFAULT_SAMPLE_MASK);
        context->OMSetDepthStencilState(nullptr, 0);
        context->Draw(3, 0);

        state.restore(context);
        return true;
    }

    bool Blitter::draw_composition_depth(ID3D11DeviceContext *context, ID3D11ShaderResourceView *depth,
        ID3D11RenderTargetView *target, uint32_t width, uint32_t height,
        uint32_t index_count, uint32_t instance_count, uint32_t first_index, int32_t vertex_offset,
        uint32_t first_instance, bool replay_original_geometry, bool clear_target)
    {
        if (context == nullptr || depth == nullptr || target == nullptr || width == 0 || height == 0 ||
            index_count == 0 || instance_count == 0)
            return false;

        SavedBlitState state;
        state.capture(context);

        const D3D11_VIEWPORT viewport = {
            0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f
        };
        const D3D11_RECT scissor = {
            0, 0, static_cast<LONG>(width), static_cast<LONG>(height)
        };
        if (clear_target)
        {
            const FLOAT clear_value[4] = { 0, 0, 0, 0 };
            context->ClearRenderTargetView(target, clear_value);
        }

        if (replay_original_geometry)
        {
            // Original B path: replay the game's composition VS/IA so the
            // depth proxy is moved into the same final-screen coordinates as
            // the composed 3D color. Keep the original input layout and VS.
            context->PSSetShader(_pixel_shader_composition_depth, nullptr, 0);
            context->OMSetRenderTargets(1, &target, nullptr);
            context->PSSetShaderResources(0, 1, &depth);
            context->PSSetSamplers(0, 1, &_point_sampler);
            context->RSSetState(nullptr);
            context->RSSetViewports(1, &viewport);
            context->RSSetScissorRects(1, &scissor);
            context->OMSetBlendState(nullptr, nullptr, D3D11_DEFAULT_SAMPLE_MASK);
            context->OMSetDepthStencilState(nullptr, 0);
            context->DrawIndexedInstanced(index_count, instance_count, first_index, vertex_offset, first_instance);
        }
        else
        {
            // Scaled A path: source-space color and depth must both be copied
            // with the same fullscreen mapping.
            context->IASetInputLayout(nullptr);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(_vertex_shader, nullptr, 0);
            context->PSSetShader(_pixel_shader_composition_depth, nullptr, 0);
            context->OMSetRenderTargets(1, &target, nullptr);
            context->PSSetShaderResources(0, 1, &depth);
            context->PSSetSamplers(0, 1, &_point_sampler);
            context->RSSetState(nullptr);
            context->RSSetViewports(1, &viewport);
            context->RSSetScissorRects(1, &scissor);
            context->OMSetBlendState(nullptr, nullptr, D3D11_DEFAULT_SAMPLE_MASK);
            context->OMSetDepthStencilState(nullptr, 0);
            context->Draw(3, 0);
        }

        state.restore(context);
        return true;
    }

    bool is_backbuffer(reshade::api::resource resource)
    {
        return resource != 0 && resource.handle == g_back_buffer_handle.load(std::memory_order_acquire);
    }

    bool is_blend_enabled(reshade::api::command_list *cmd_list)
    {
        if (cmd_list == nullptr)
            return false;
        auto *context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
        if (context == nullptr)
            return false;

        ID3D11BlendState *state = nullptr;
        FLOAT factor[4] = {};
        UINT sample_mask = 0;
        context->OMGetBlendState(&state, factor, &sample_mask);
        if (state == nullptr)
            return false;

        D3D11_BLEND_DESC desc = {};
        state->GetDesc(&desc);
        state->Release();
        return desc.RenderTarget[0].BlendEnable != FALSE;
    }


    void get_texture_desc(ID3D11Resource *resource, uint32_t *width, uint32_t *height, uint32_t *format)
    {
        if (resource == nullptr)
            return;
        D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
        resource->GetType(&dimension);
        if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D)
            return;
        D3D11_TEXTURE2D_DESC desc = {};
        static_cast<ID3D11Texture2D *>(resource)->GetDesc(&desc);
        *width = desc.Width;
        *height = desc.Height;
        *format = static_cast<uint32_t>(desc.Format);
    }

    std::atomic<uint32_t> g_color_probe_runs { 0 };

    void probe_color_source(ID3D11Device *device, ID3D11DeviceContext *context,
        reshade::api::resource resource, const char *label)
    {
        if (device == nullptr || context == nullptr || resource == 0 ||
            g_color_probe_runs.fetch_add(1) >= 8)
            return;

        auto *const texture = reinterpret_cast<ID3D11Texture2D *>(resource.handle);
        D3D11_TEXTURE2D_DESC desc = {};
        texture->GetDesc(&desc);
        if (desc.Format != DXGI_FORMAT_R8G8B8A8_TYPELESS || desc.SampleDesc.Count != 1)
            return;

        D3D11_TEXTURE2D_DESC staging_desc = desc;
        staging_desc.Usage = D3D11_USAGE_STAGING;
        staging_desc.BindFlags = 0;
        staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        staging_desc.MiscFlags = 0;
        ID3D11Texture2D *staging = nullptr;
        if (FAILED(device->CreateTexture2D(&staging_desc, nullptr, &staging)))
            return;

        context->CopyResource(staging, texture);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped)))
        {
            staging->Release();
            return;
        }

        constexpr uint32_t columns = 64;
        constexpr uint32_t rows = 64;
        uint64_t rgb_nonzero = 0;
        uint64_t alpha_nonzero = 0;
        uint32_t min_x = desc.Width, min_y = desc.Height, max_x = 0, max_y = 0;
        for (uint32_t row = 0; row < rows; ++row)
        {
            const uint32_t py = (row * desc.Height) / rows;
            const uint8_t *const source_row = static_cast<const uint8_t *>(mapped.pData) + py * mapped.RowPitch;
            for (uint32_t column = 0; column < columns; ++column)
            {
                const uint32_t px = (column * desc.Width) / columns;
                const uint8_t *const pixel = source_row + px * 4;
                const bool has_rgb = pixel[0] > 4 || pixel[1] > 4 || pixel[2] > 4;
                const bool has_alpha = pixel[3] != 0;
                if (has_rgb)
                {
                    ++rgb_nonzero;
                    min_x = px < min_x ? px : min_x;
                    min_y = py < min_y ? py : min_y;
                    max_x = px > max_x ? px : max_x;
                    max_y = py > max_y ? py : max_y;
                }
                if (has_alpha)
                    ++alpha_nonzero;
            }
        }

        context->Unmap(staging, 0);
        staging->Release();

        const std::string message =
            "[UI Scene] color probe " + std::string(label) + ": " + std::to_string(desc.Width) + "x" +
            std::to_string(desc.Height) + " rgb=" + std::to_string(rgb_nonzero) +
            " alpha=" + std::to_string(alpha_nonzero) + " bbox=" + std::to_string(min_x) + "," +
            std::to_string(min_y) + "-" + std::to_string(max_x) + "," + std::to_string(max_y) + ".";
        reshade::log_message(reshade::log_level::info, message.c_str());
    }

    EndfieldSceneStage::TraceDraw capture_trace_draw(reshade::api::command_list *cmd_list, uint32_t vertex_count, uint32_t index_count, uint32_t instance_count)
    {
        auto *context = cmd_list != nullptr ? reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native()) : nullptr;
        if (context == nullptr)
            return {};

        EndfieldSceneStage::TraceDraw draw = {};
        draw.vertex_count = vertex_count;
        draw.index_count = index_count;
        draw.instance_count = instance_count;

        ID3D11RenderTargetView *rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
        ID3D11DepthStencilView *dsv = nullptr;
        context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
        for (ID3D11RenderTargetView *rtv : rtvs)
        {
            if (rtv == nullptr)
                continue;
            if (draw.rt_count == 0)
            {
                ID3D11Resource *resource = nullptr;
                rtv->GetResource(&resource);
                if (resource != nullptr)
                {
                    draw.rt = reinterpret_cast<uint64_t>(resource);
                    draw.rt_view = reinterpret_cast<uint64_t>(rtv);
                    D3D11_RENDER_TARGET_VIEW_DESC rtv_view_desc = {};
                    rtv->GetDesc(&rtv_view_desc);
                    draw.rt_view_format = static_cast<uint32_t>(rtv_view_desc.Format);
                    get_texture_desc(resource, &draw.rt_width, &draw.rt_height, &draw.rt_format);
                    resource->Release();
                }
            }
            ++draw.rt_count;
            rtv->Release();
        }
        if (dsv != nullptr)
        {
            ID3D11Resource *resource = nullptr;
            dsv->GetResource(&resource);
            if (resource != nullptr)
            {
                draw.dsv = reinterpret_cast<uint64_t>(resource);
                draw.dsv_view = reinterpret_cast<uint64_t>(dsv);
                D3D11_DEPTH_STENCIL_VIEW_DESC dsv_view_desc = {};
                dsv->GetDesc(&dsv_view_desc);
                draw.dsv_view_format = static_cast<uint32_t>(dsv_view_desc.Format);
                get_texture_desc(resource, &draw.dsv_width, &draw.dsv_height, &draw.dsv_format);
                resource->Release();
            }
            dsv->Release();
        }

        ID3D11BlendState *blend_state = nullptr;
        FLOAT blend_factor[4] = {};
        UINT sample_mask = 0;
        context->OMGetBlendState(&blend_state, blend_factor, &sample_mask);
        if (blend_state != nullptr)
        {
            D3D11_BLEND_DESC desc = {};
            blend_state->GetDesc(&desc);
            draw.blend_enabled = desc.RenderTarget[0].BlendEnable != FALSE;
            draw.blend_src = desc.RenderTarget[0].SrcBlend;
            draw.blend_dst = desc.RenderTarget[0].DestBlend;
            draw.blend_op = desc.RenderTarget[0].BlendOp;
            draw.blend_src_alpha = desc.RenderTarget[0].SrcBlendAlpha;
            draw.blend_dst_alpha = desc.RenderTarget[0].DestBlendAlpha;
            draw.color_write_mask = desc.RenderTarget[0].RenderTargetWriteMask;
            draw.sample_mask = sample_mask;
            blend_state->Release();
        }

        ID3D11DepthStencilState *depth_state = nullptr;
        UINT stencil_ref = 0;
        context->OMGetDepthStencilState(&depth_state, &stencil_ref);
        if (depth_state != nullptr)
        {
            D3D11_DEPTH_STENCIL_DESC desc = {};
            depth_state->GetDesc(&desc);
            draw.depth_enabled = desc.DepthEnable != FALSE;
            draw.depth_write_mask = desc.DepthWriteMask;
            draw.stencil_enabled = desc.StencilEnable != FALSE;
            draw.depth_func = desc.DepthFunc;
            draw.stencil_read_mask = desc.StencilReadMask;
            draw.stencil_write_mask = desc.StencilWriteMask;
            draw.stencil_front_func = desc.FrontFace.StencilFunc;
            draw.stencil_back_func = desc.BackFace.StencilFunc;
            draw.stencil_reference = stencil_ref;
            depth_state->Release();
        }

        D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
        context->IAGetPrimitiveTopology(&topology);
        draw.topology = static_cast<uint32_t>(topology);

        D3D11_VIEWPORT viewport = {};
        UINT viewport_count = 1;
        context->RSGetViewports(&viewport_count, &viewport);
        if (viewport_count != 0)
        {
            draw.viewport_x = viewport.TopLeftX > 0 ? static_cast<uint32_t>(viewport.TopLeftX) : 0;
            draw.viewport_y = viewport.TopLeftY > 0 ? static_cast<uint32_t>(viewport.TopLeftY) : 0;
            draw.viewport_width = viewport.Width > 0 ? static_cast<uint32_t>(viewport.Width) : 0;
            draw.viewport_height = viewport.Height > 0 ? static_cast<uint32_t>(viewport.Height) : 0;
        }

        ID3D11PixelShader *pixel_shader = nullptr;
        context->PSGetShader(&pixel_shader, nullptr, nullptr);
        draw.pixel_shader = reinterpret_cast<uint64_t>(pixel_shader);
        if (pixel_shader != nullptr)
            pixel_shader->Release();

        ID3D11VertexShader *vertex_shader = nullptr;
        context->VSGetShader(&vertex_shader, nullptr, nullptr);
        draw.vertex_shader = reinterpret_cast<uint64_t>(vertex_shader);
        if (vertex_shader != nullptr)
            vertex_shader->Release();

        ID3D11InputLayout *input_layout = nullptr;
        context->IAGetInputLayout(&input_layout);
        draw.input_layout = reinterpret_cast<uint64_t>(input_layout);
        if (input_layout != nullptr)
            input_layout->Release();

        ID3D11ShaderResourceView *srvs[8] = {};
        context->PSGetShaderResources(0, 8, srvs);
        for (uint32_t slot = 0; slot < 8; ++slot)
        {
            ID3D11ShaderResourceView *srv = srvs[slot];
            if (srv == nullptr)
                continue;

            ID3D11Resource *resource = nullptr;
            srv->GetResource(&resource);
            if (resource != nullptr)
            {
                const uint32_t index = draw.srv_count;
                draw.srv_slots[index] = slot;
                draw.srv_resources[index] = reinterpret_cast<uint64_t>(resource);
                draw.srv_views[index] = reinterpret_cast<uint64_t>(srv);
                get_texture_desc(resource, &draw.srv_widths[index], &draw.srv_heights[index], &draw.srv_formats[index]);
                D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
                srv->GetDesc(&view_desc);
                const uint32_t view_format = static_cast<uint32_t>(view_desc.Format);
                draw.srv_view_formats[index] = view_format;
                if (is_depth_resource_format(draw.srv_formats[index]) ||
                    is_depth_view_format(view_format))
                {
                    const uint64_t size_key =
                        (static_cast<uint64_t>(draw.srv_widths[index]) << 32) | draw.srv_heights[index];
                    std::lock_guard<std::mutex> depth_lock(g_state_mutex);
                    g_frame_depth_srv_by_size[size_key] = {
                        draw.srv_views[index], view_format
                    };
                }
                if (index == 0)
                {
                    draw.first_srv = draw.srv_resources[index];
                    draw.first_srv_slot = slot;
                    draw.srv_width = draw.srv_widths[index];
                    draw.srv_height = draw.srv_heights[index];
                    draw.srv_format = draw.srv_formats[index];
                }
                ++draw.srv_count;
                resource->Release();
            }
            srv->Release();
        }

        draw.backbuffer = is_backbuffer({ draw.rt });
        const bool small_indexed = index_count != 0 && index_count <= 12;
        const bool small_vertex = vertex_count != 0 && vertex_count <= 8;
        draw.candidate = draw.backbuffer && draw.rt_count == 1 && draw.dsv == 0 && (small_indexed || small_vertex);

        draw.target_role = draw.backbuffer ? EndfieldSceneStage::TraceTargetRole::backbuffer :
            (draw.rt != 0 && draw.dsv != 0 ? EndfieldSceneStage::TraceTargetRole::scene_color :
            (draw.rt != 0 && draw.dsv == 0 && draw.srv_count == 1 ? EndfieldSceneStage::TraceTargetRole::scene_copy :
            (draw.rt != 0 ? EndfieldSceneStage::TraceTargetRole::offscreen : EndfieldSceneStage::TraceTargetRole::unknown)));
        {
            std::lock_guard<std::mutex> state_lock(g_state_mutex);
            draw.scene_pending = g_endfield_scene_pending;
            draw.scene_processed = g_endfield_scene_processed;
            draw.scene_copy_recorded = g_endfield_scene_copy_target != 0;
            draw.direct_target_pending = g_pending_scene_direct_target;
            draw.fallback_rendered = g_fallback_rendered_this_frame;
        }
        draw.phase = (draw.scene_processed || draw.fallback_rendered) ? EndfieldSceneStage::TracePhase::post_ui :
            (draw.scene_pending ? EndfieldSceneStage::TracePhase::pre_ui_overlay : EndfieldSceneStage::TracePhase::scene_geometry);

        std::lock_guard<std::mutex> lock(g_trace_mutex);
        draw.frame = g_trace_frame;
        draw.ordinal = static_cast<uint32_t>(g_frame_trace.size());
        g_frame_trace.push_back(draw);
        return draw;
    }

    void annotate_trace_draw(uint32_t ordinal, EndfieldSceneStage::TracePhase phase, EndfieldSceneStage::TraceTargetRole role,
        bool scene_candidate = false, bool scene_color_copy = false, bool pre_ui_followup = false)
    {
        std::lock_guard<std::mutex> lock(g_trace_mutex);
        for (auto it = g_frame_trace.rbegin(); it != g_frame_trace.rend(); ++it)
        {
            if (it->ordinal != ordinal)
                continue;
            EndfieldSceneStage::TraceDraw &draw = *it;
            draw.phase = phase;
            draw.target_role = role;
            draw.scene_candidate = draw.scene_candidate || scene_candidate;
            draw.scene_color_copy_candidate = draw.scene_color_copy_candidate || scene_color_copy;
            draw.pre_ui_followup = draw.pre_ui_followup || pre_ui_followup;
            return;
        }
    }
    void release_effect_target(EffectTarget &target)
    {
        if (target.rtv != 0 && target.rtv != target.rtv_srgb)
            reinterpret_cast<ID3D11RenderTargetView *>(target.rtv.handle)->Release();
        if (target.rtv_srgb != 0)
            reinterpret_cast<ID3D11RenderTargetView *>(target.rtv_srgb.handle)->Release();
        if (target.srv != 0)
            reinterpret_cast<ID3D11ShaderResourceView *>(target.srv.handle)->Release();
        if (target.native_texture != nullptr)
            target.native_texture->Release();
        target = {};
    }

    void release_scene_target_views(reshade::api::effect_runtime *runtime)
    {
        std::lock_guard<std::mutex> lock(g_view_mutex);
        if (runtime != nullptr && runtime->get_device() != nullptr)
        {
            if (g_scene_target_views.rtv != 0 && g_scene_target_views.rtv != g_scene_target_views.rtv_srgb)
                runtime->get_device()->destroy_resource_view(g_scene_target_views.rtv);
            if (g_scene_target_views.rtv_srgb != 0)
                runtime->get_device()->destroy_resource_view(g_scene_target_views.rtv_srgb);
            if (g_depth_target_view.view != 0)
                runtime->get_device()->destroy_resource_view(g_depth_target_view.view);
        }
        g_scene_target_views = {};
        g_depth_target_view = {};
        if (g_source_target_view.view != nullptr)
            g_source_target_view.view->Release();
        if (g_source_target_view.copy_texture != nullptr)
            g_source_target_view.copy_texture->Release();
        g_source_target_view = {};
        release_effect_target(g_effect_target);
        release_effect_target(g_endfield_early_color_target);
    }

    bool get_scene_target_views(const EndfieldSceneStage::SrvInfo &srv, reshade::api::resource_view *rtv, reshade::api::resource_view *rtv_srgb)
    {
        reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
        if (runtime == nullptr || runtime->get_device() == nullptr || srv.resource == 0 || rtv == nullptr || rtv_srgb == nullptr)
            return false;

        const reshade::api::resource resource { srv.resource };
        const reshade::api::resource_desc desc = runtime->get_device()->get_resource_desc(resource);
        if (desc.type != reshade::api::resource_type::texture_2d || desc.texture.width == 0 || desc.texture.height == 0)
            return false;

        std::lock_guard<std::mutex> lock(g_view_mutex);
        if (g_scene_target_views.resource == srv.resource &&
            g_scene_target_views.format == static_cast<uint32_t>(desc.texture.format) &&
            g_scene_target_views.width == desc.texture.width &&
            g_scene_target_views.height == desc.texture.height)
        {
            *rtv = g_scene_target_views.rtv;
            *rtv_srgb = g_scene_target_views.rtv_srgb;
            return *rtv != 0;
        }

        if (g_scene_target_views.rtv != 0 && g_scene_target_views.rtv != g_scene_target_views.rtv_srgb)
            runtime->get_device()->destroy_resource_view(g_scene_target_views.rtv);
        if (g_scene_target_views.rtv_srgb != 0)
            runtime->get_device()->destroy_resource_view(g_scene_target_views.rtv_srgb);
        g_scene_target_views = {};

        const reshade::api::format linear_format = reshade::api::format_to_default_typed(desc.texture.format, 0);
        const reshade::api::format srgb_format = reshade::api::format_to_default_typed(desc.texture.format, 1);
        reshade::api::resource_view linear_view = {};
        if (!runtime->get_device()->create_resource_view(resource, reshade::api::resource_usage::render_target,
            reshade::api::resource_view_desc(linear_format), &linear_view))
            return false;

        reshade::api::resource_view srgb_view = linear_view;
        if (srgb_format != linear_format &&
            !runtime->get_device()->create_resource_view(resource, reshade::api::resource_usage::render_target,
                reshade::api::resource_view_desc(srgb_format), &srgb_view))
        {
            runtime->get_device()->destroy_resource_view(linear_view);
            return false;
        }

        g_scene_target_views.resource = srv.resource;
        g_scene_target_views.format = static_cast<uint32_t>(desc.texture.format);
        g_scene_target_views.width = desc.texture.width;
        g_scene_target_views.height = desc.texture.height;
        g_scene_target_views.rtv = linear_view;
        g_scene_target_views.rtv_srgb = srgb_view;
        *rtv = linear_view;
        *rtv_srgb = srgb_view;
        return true;
    }

    bool create_local_scene_target_views(reshade::api::device *device, reshade::api::resource resource,
        reshade::api::resource_view *rtv, reshade::api::resource_view *rtv_srgb)
    {
        if (device == nullptr || resource == 0 || rtv == nullptr || rtv_srgb == nullptr)
            return false;

        const reshade::api::resource_desc desc = device->get_resource_desc(resource);
        if (desc.type != reshade::api::resource_type::texture_2d ||
            desc.texture.width == 0 || desc.texture.height == 0)
            return false;

        const reshade::api::format linear_format = reshade::api::format_to_default_typed(desc.texture.format, 0);
        const reshade::api::format srgb_format = reshade::api::format_to_default_typed(desc.texture.format, 1);
        reshade::api::resource_view linear_view = {};
        if (!device->create_resource_view(resource, reshade::api::resource_usage::render_target,
            reshade::api::resource_view_desc(linear_format), &linear_view))
            return false;

        reshade::api::resource_view srgb_view = linear_view;
        if (srgb_format != linear_format &&
            !device->create_resource_view(resource, reshade::api::resource_usage::render_target,
                reshade::api::resource_view_desc(srgb_format), &srgb_view))
        {
            device->destroy_resource_view(linear_view);
            return false;
        }

        *rtv = linear_view;
        *rtv_srgb = srgb_view;
        return true;
    }

    void release_local_scene_target_views(reshade::api::device *device,
        reshade::api::resource_view *rtv, reshade::api::resource_view *rtv_srgb)
    {
        if (device == nullptr || rtv == nullptr || rtv_srgb == nullptr)
            return;
        if (*rtv != 0 && *rtv != *rtv_srgb)
            device->destroy_resource_view(*rtv);
        if (*rtv_srgb != 0)
            device->destroy_resource_view(*rtv_srgb);
        *rtv = {};
        *rtv_srgb = {};
    }

    reshade::api::resource_view create_local_depth_view(reshade::api::device *device, reshade::api::resource resource)
    {
        if (device == nullptr || resource == 0)
            return {};

        const reshade::api::resource_desc desc = device->get_resource_desc(resource);
        if (desc.type != reshade::api::resource_type::texture_2d)
            return {};

        const reshade::api::format view_format = reshade::api::format_to_default_typed(desc.texture.format, 0);
        reshade::api::resource_view view = {};
        if (!device->create_resource_view(resource, reshade::api::resource_usage::shader_resource_pixel,
            reshade::api::resource_view_desc(view_format), &view))
            return {};
        return view;
    }
    reshade::api::resource_view get_depth_target_view(reshade::api::resource resource)
    {
        reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
        if (runtime == nullptr || runtime->get_device() == nullptr || resource == 0)
            return {};

        const reshade::api::resource_desc desc = runtime->get_device()->get_resource_desc(resource);
        if (desc.type != reshade::api::resource_type::texture_2d)
            return {};

        std::lock_guard<std::mutex> lock(g_view_mutex);
        if (g_depth_target_view.resource == resource.handle &&
            g_depth_target_view.format == static_cast<uint32_t>(desc.texture.format))
            return g_depth_target_view.view;

        if (g_depth_target_view.view != 0)
            runtime->get_device()->destroy_resource_view(g_depth_target_view.view);
        g_depth_target_view = {};

        const reshade::api::format view_format = reshade::api::format_to_default_typed(desc.texture.format, 0);
        reshade::api::resource_view view = {};
        if (!runtime->get_device()->create_resource_view(resource, reshade::api::resource_usage::shader_resource_pixel,
            reshade::api::resource_view_desc(view_format), &view))
            return {};

        g_depth_target_view.resource = resource.handle;
        g_depth_target_view.format = static_cast<uint32_t>(desc.texture.format);
        g_depth_target_view.view = view;
        return view;
    }

    constexpr uint32_t DEPTH_PROBE_COLUMNS = 32;
    constexpr uint32_t DEPTH_PROBE_ROWS = 18;

    struct DepthProbeSamples
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t format = 0;
        uint32_t sample_count = 0;
        uint64_t nonzero = 0;
        uint64_t checksum = 0;
        uint32_t max_scaled = 0;
        float values[DEPTH_PROBE_COLUMNS * DEPTH_PROBE_ROWS] = {};
        bool valid[DEPTH_PROBE_COLUMNS * DEPTH_PROBE_ROWS] = {};
    };

    bool read_depth_probe_texture(ID3D11Device *device, ID3D11DeviceContext *context,
        ID3D11Texture2D *texture, DepthProbeSamples &result)
    {
        if (device == nullptr || context == nullptr || texture == nullptr)
            return false;

        D3D11_TEXTURE2D_DESC desc = {};
        texture->GetDesc(&desc);
        if (desc.SampleDesc.Count != 1)
            return false;

        DXGI_FORMAT staging_format = desc.Format;
        if (staging_format == DXGI_FORMAT_R32_TYPELESS)
            staging_format = DXGI_FORMAT_R32_FLOAT;
        if (staging_format != DXGI_FORMAT_R32_FLOAT && staging_format != DXGI_FORMAT_D32_FLOAT)
            return false;

        D3D11_TEXTURE2D_DESC staging_desc = desc;
        staging_desc.Format = staging_format;
        staging_desc.Usage = D3D11_USAGE_STAGING;
        staging_desc.BindFlags = 0;
        staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        staging_desc.MiscFlags = 0;

        ID3D11Texture2D *staging = nullptr;
        if (FAILED(device->CreateTexture2D(&staging_desc, nullptr, &staging)))
            return false;

        context->CopyResource(staging, texture);

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped)))
        {
            staging->Release();
            return false;
        }

        result.width = desc.Width;
        result.height = desc.Height;
        result.format = static_cast<uint32_t>(desc.Format);
        result.sample_count = desc.SampleDesc.Count;

        for (uint32_t y = 0; y < DEPTH_PROBE_ROWS; ++y)
        {
            const uint32_t py = static_cast<uint32_t>((y * desc.Height) / DEPTH_PROBE_ROWS);
            const float *row = reinterpret_cast<const float *>(
                static_cast<const uint8_t *>(mapped.pData) + py * mapped.RowPitch);
            for (uint32_t x = 0; x < DEPTH_PROBE_COLUMNS; ++x)
            {
                const uint32_t px = static_cast<uint32_t>((x * desc.Width) / DEPTH_PROBE_COLUMNS);
                const uint32_t index = y * DEPTH_PROBE_COLUMNS + x;
                const float value = row[px];
                result.values[index] = value;
                result.valid[index] = std::isfinite(value);
                if (!result.valid[index])
                    continue;

                if (value > 0.000001f)
                    ++result.nonzero;
                const float scaled = value * 1000000.0f;
                result.checksum += static_cast<uint64_t>(scaled > 0.0f ? scaled : 0.0f);
                const uint32_t scaled_max = static_cast<uint32_t>(scaled > 4294.0f ? 4294.0f : scaled);
                if (scaled_max > result.max_scaled)
                    result.max_scaled = scaled_max;
            }
        }

        context->Unmap(staging, 0);
        staging->Release();
        return true;
    }

    bool depth_probe_correlation(const DepthProbeSamples &source, const DepthProbeSamples &target,
        bool flip_source_y, double &correlation, uint32_t &pairs)
    {
        double sum_source = 0.0;
        double sum_target = 0.0;
        double min_source = 1e30;
        double max_source = -1e30;
        double min_target = 1e30;
        double max_target = -1e30;
        pairs = 0;

        float source_values[DEPTH_PROBE_COLUMNS * DEPTH_PROBE_ROWS] = {};
        float target_values[DEPTH_PROBE_COLUMNS * DEPTH_PROBE_ROWS] = {};

        for (uint32_t y = 0; y < DEPTH_PROBE_ROWS; ++y)
        {
            const uint32_t source_y = flip_source_y ? (DEPTH_PROBE_ROWS - 1 - y) : y;
            for (uint32_t x = 0; x < DEPTH_PROBE_COLUMNS; ++x)
            {
                const uint32_t target_index = y * DEPTH_PROBE_COLUMNS + x;
                const uint32_t source_index = source_y * DEPTH_PROBE_COLUMNS + x;
                if (!source.valid[source_index] || !target.valid[target_index])
                    continue;

                const double source_value = source.values[source_index];
                const double target_value = target.values[target_index];
                source_values[pairs] = static_cast<float>(source_value);
                target_values[pairs] = static_cast<float>(target_value);
                sum_source += source_value;
                sum_target += target_value;
                if (source_value < min_source) min_source = source_value;
                if (source_value > max_source) max_source = source_value;
                if (target_value < min_target) min_target = target_value;
                if (target_value > max_target) max_target = target_value;
                ++pairs;
            }
        }

        if (pairs < 32 || min_source > max_source || min_target > max_target ||
            max_source - min_source < 0.0001 || max_target - min_target < 0.0001)
            return false;

        const double mean_source = sum_source / pairs;
        const double mean_target = sum_target / pairs;
        double covariance = 0.0;
        double variance_source = 0.0;
        double variance_target = 0.0;
        for (uint32_t i = 0; i < pairs; ++i)
        {
            const double ds = source_values[i] - mean_source;
            const double dt = target_values[i] - mean_target;
            covariance += ds * dt;
            variance_source += ds * ds;
            variance_target += dt * dt;
        }

        if (variance_source <= 0.0 || variance_target <= 0.0)
            return false;

        correlation = covariance / std::sqrt(variance_source * variance_target);
        return std::isfinite(correlation);
    }

    void run_depth_probe(ID3D11Device *device, ID3D11DeviceContext *context,
        ID3D11Texture2D *source_texture, ID3D11Texture2D *target_texture)
    {
        if (g_depth_probe_runs.fetch_add(1) >= 3)
            return;

        DepthProbeSamples source = {};
        DepthProbeSamples target = {};
        const bool source_ok = read_depth_probe_texture(device, context, source_texture, source);
        const bool target_ok = read_depth_probe_texture(device, context, target_texture, target);

        uint32_t status = 0;
        uint32_t error = 0;
        if (source_ok) status |= 1; else error |= 1;
        if (target_ok) status |= 2; else error |= 2;

        g_selected_depth_format.store(source.format, std::memory_order_relaxed);
        g_selected_depth_width.store(source.width, std::memory_order_relaxed);
        g_selected_depth_height.store(source.height, std::memory_order_relaxed);
        g_selected_depth_samples.store(source.sample_count, std::memory_order_relaxed);
        g_target_depth_format.store(target.format, std::memory_order_relaxed);
        g_target_depth_width.store(target.width, std::memory_order_relaxed);
        g_target_depth_height.store(target.height, std::memory_order_relaxed);
        g_target_depth_samples.store(target.sample_count, std::memory_order_relaxed);
        g_selected_depth_nonclear.store(source.nonzero, std::memory_order_relaxed);
        g_target_depth_nonclear.store(target.nonzero, std::memory_order_relaxed);
        g_probe_before_nonzero.store(source.nonzero, std::memory_order_relaxed);
        g_probe_before_checksum.store(source.checksum, std::memory_order_relaxed);
        g_probe_before_max.store(source.max_scaled, std::memory_order_relaxed);
        g_probe_after_nonzero.store(target.nonzero, std::memory_order_relaxed);
        g_probe_after_checksum.store(target.checksum, std::memory_order_relaxed);
        g_probe_after_max.store(target.max_scaled, std::memory_order_relaxed);

        int32_t identity_score = 0;
        int32_t flip_score = 0;
        if (source_ok && target_ok)
        {
            double identity = 0.0;
            double flipped = 0.0;
            uint32_t identity_pairs = 0;
            uint32_t flip_pairs = 0;
            const bool identity_ok = depth_probe_correlation(source, target, false, identity, identity_pairs);
            const bool flip_ok = depth_probe_correlation(source, target, true, flipped, flip_pairs);
            if (identity_ok)
            {
                identity_score = static_cast<int32_t>(std::lround(identity * 1000000.0));
                status |= 4;
            }
            if (flip_ok)
            {
                flip_score = static_cast<int32_t>(std::lround(flipped * 1000000.0));
                status |= 8;
            }
            if (identity_ok && identity > 0.5 && identity > flipped + 0.15)
                status |= 16;
            else if (flip_ok && flipped > 0.5 && flipped > identity + 0.15)
                status |= 32;
            else
                status |= 64;
        }

        g_depth_probe_identity_score.store(identity_score, std::memory_order_relaxed);
        g_depth_probe_flip_score.store(flip_score, std::memory_order_relaxed);
        g_depth_probe_status.store(status, std::memory_order_relaxed);
        g_depth_probe_error.store(error, std::memory_order_relaxed);

        const char *decision = (status & 16) ? "identity" : (status & 32) ? "flip" :
            (status & 64) ? "inconclusive" : "read-failed";
        std::string message = "[UI Scene] depth probe: source=" + std::to_string(source.width) +
            "x" + std::to_string(source.height) + " target=" + std::to_string(target.width) + "x" +
            std::to_string(target.height) + " identity=" + std::to_string(identity_score) +
            " flip=" + std::to_string(flip_score) + " status=" + std::to_string(status) +
            " error=" + std::to_string(error) + " decision=" + decision + ".";
        reshade::log_message(reshade::log_level::info, message.c_str());
    }
    reshade::api::resource_view get_composition_depth_source_view(
        reshade::api::effect_runtime *runtime, reshade::api::resource scene_depth)
    {
        if (runtime == nullptr || runtime->get_device() == nullptr || scene_depth == 0)
            return {};

        const reshade::api::device *const device = runtime->get_device();
        const reshade::api::resource_desc scene_desc = device->get_resource_desc(scene_depth);
        if (scene_desc.type != reshade::api::resource_type::texture_2d)
            return {};

        const uint64_t size_key =
            (static_cast<uint64_t>(scene_desc.texture.width) << 32) | scene_desc.texture.height;
        {
            std::lock_guard<std::mutex> depth_lock(g_state_mutex);
            if (const auto it = g_frame_depth_srv_by_size.find(size_key);
                it != g_frame_depth_srv_by_size.end() &&
                it->second.view != 0 &&
                is_depth_view_format(it->second.view_format))
            {
                const reshade::api::resource_view candidate_view { it->second.view };
                const reshade::api::resource candidate_resource =
                    device->get_resource_from_view(candidate_view);
                if (candidate_resource != 0)
                {
                    const reshade::api::resource_desc candidate_desc =
                        device->get_resource_desc(candidate_resource);
                    if (candidate_desc.type == reshade::api::resource_type::texture_2d &&
                        candidate_desc.texture.width == scene_desc.texture.width &&
                        candidate_desc.texture.height == scene_desc.texture.height)
                    {
                        g_composition_depth_source_resource.store(
                            candidate_resource.handle, std::memory_order_relaxed);
                        g_composition_depth_source_view_format.store(
                            it->second.view_format, std::memory_order_relaxed);
                        return candidate_view;
                    }
                }
            }
        }

        GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
        if (generic_depth != nullptr && generic_depth->selected_shader_resource != 0)
        {
            const reshade::api::resource source = device->get_resource_from_view(generic_depth->selected_shader_resource);
            if (source != 0)
            {
                const reshade::api::resource_desc source_desc = device->get_resource_desc(source);
                if (source_desc.type == reshade::api::resource_type::texture_2d &&
                    source_desc.texture.width == scene_desc.texture.width &&
                    source_desc.texture.height == scene_desc.texture.height)
                {
                    g_composition_depth_source_resource.store(source.handle, std::memory_order_relaxed);
                    g_composition_depth_source_view_format.store(
                        static_cast<uint32_t>(device->get_resource_view_desc(generic_depth->selected_shader_resource).format),
                        std::memory_order_relaxed);
                    return generic_depth->selected_shader_resource;
                }
            }
        }

        const reshade::api::resource_view fallback = get_depth_target_view(scene_depth);
        if (fallback != 0)
        {
            g_composition_depth_source_resource.store(scene_depth.handle, std::memory_order_relaxed);
            g_composition_depth_source_view_format.store(
                static_cast<uint32_t>(reshade::api::format_to_default_typed(scene_desc.texture.format, 0)),
                std::memory_order_relaxed);
        }
        return fallback;
    }

    reshade::api::resource_view get_source_target_view(reshade::api::effect_runtime *runtime,
        reshade::api::command_list *cmd_list, reshade::api::resource resource)
    {
        if (runtime == nullptr || runtime->get_device() == nullptr || cmd_list == nullptr || resource == 0)
            return {};

        const reshade::api::resource_desc desc = runtime->get_device()->get_resource_desc(resource);
        auto *const native_device = reinterpret_cast<ID3D11Device *>(runtime->get_device()->get_native());
        auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
        if (native_device == nullptr || native_context == nullptr || desc.type != reshade::api::resource_type::texture_2d)
            return {};

        std::lock_guard<std::mutex> lock(g_view_mutex);
        if (g_source_target_view.resource == resource.handle &&
            g_source_target_view.format == static_cast<uint32_t>(desc.texture.format) &&
            g_source_target_view.width == desc.texture.width &&
            g_source_target_view.height == desc.texture.height)
        {
            native_context->CopyResource(g_source_target_view.copy_texture, reinterpret_cast<ID3D11Resource *>(resource.handle));
            return { reinterpret_cast<uint64_t>(g_source_target_view.view) };
        }

        if (g_source_target_view.view != nullptr)
            g_source_target_view.view->Release();
        if (g_source_target_view.copy_texture != nullptr)
            g_source_target_view.copy_texture->Release();
        g_source_target_view = {};

        D3D11_TEXTURE2D_DESC copy_desc = {};
        copy_desc.Width = desc.texture.width;
        copy_desc.Height = desc.texture.height;
        copy_desc.MipLevels = 1;
        copy_desc.ArraySize = 1;
        copy_desc.Format = static_cast<DXGI_FORMAT>(desc.texture.format);
        copy_desc.SampleDesc.Count = 1;
        copy_desc.Usage = D3D11_USAGE_DEFAULT;
        copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(native_device->CreateTexture2D(&copy_desc, nullptr, &g_source_target_view.copy_texture)))
            return {};

        const reshade::api::format view_format = reshade::api::format_to_default_typed(desc.texture.format, 0);
        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {};
        srv_desc.Format = static_cast<DXGI_FORMAT>(view_format);
        srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Texture2D.MipLevels = 1;
        if (FAILED(native_device->CreateShaderResourceView(g_source_target_view.copy_texture, &srv_desc, &g_source_target_view.view)))
        {
            g_source_target_view.copy_texture->Release();
            g_source_target_view.copy_texture = nullptr;
            return {};
        }

        g_source_target_view.resource = resource.handle;
        g_source_target_view.format = static_cast<uint32_t>(desc.texture.format);
        g_source_target_view.width = desc.texture.width;
        g_source_target_view.height = desc.texture.height;
        native_context->CopyResource(g_source_target_view.copy_texture, reinterpret_cast<ID3D11Resource *>(resource.handle));
        return { reinterpret_cast<uint64_t>(g_source_target_view.view) };
    }

    bool ensure_effect_target(EffectTarget &target, reshade::api::effect_runtime *runtime, uint32_t width,
        uint32_t height, reshade::api::format format, reshade::api::format view_format = reshade::api::format::unknown)
    {
        if (runtime == nullptr || runtime->get_device() == nullptr || width == 0 || height == 0 || format == reshade::api::format::unknown)
            return false;

        if (view_format == reshade::api::format::unknown)
            view_format = reshade::api::format_to_default_typed(format, 0);

        std::lock_guard<std::mutex> lock(g_view_mutex);
        if (target.resource != 0 && target.width == width && target.height == height &&
            target.format == format && target.view_format == view_format)
            return true;

        release_effect_target(target);

        auto *const native_device = reinterpret_cast<ID3D11Device *>(runtime->get_device()->get_native());
        if (native_device == nullptr)
            return false;

        D3D11_TEXTURE2D_DESC texture_desc = {};
        texture_desc.Width = width;
        texture_desc.Height = height;
        texture_desc.MipLevels = 1;
        texture_desc.ArraySize = 1;
        texture_desc.Format = static_cast<DXGI_FORMAT>(reshade::api::format_to_typeless(format));
        texture_desc.SampleDesc.Count = 1;
        texture_desc.Usage = D3D11_USAGE_DEFAULT;
        texture_desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D *native_texture = nullptr;
        if (FAILED(native_device->CreateTexture2D(&texture_desc, nullptr, &native_texture)))
            return false;
        const reshade::api::resource resource { reinterpret_cast<uint64_t>(native_texture) };

        const reshade::api::format linear_format = reshade::api::format_to_default_typed(format, 0);
        const reshade::api::format srgb_format = reshade::api::format_to_default_typed(format, 1);
        D3D11_RENDER_TARGET_VIEW_DESC rtv_desc = {};
        rtv_desc.Format = static_cast<DXGI_FORMAT>(linear_format);
        rtv_desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        ID3D11RenderTargetView *native_rtv = nullptr;
        ID3D11RenderTargetView *native_rtv_srgb = nullptr;
        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {};
        srv_desc.Format = static_cast<DXGI_FORMAT>(view_format);
        srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Texture2D.MipLevels = 1;
        ID3D11ShaderResourceView *native_srv = nullptr;
        if (FAILED(native_device->CreateRenderTargetView(native_texture, &rtv_desc, &native_rtv)) ||
            FAILED(native_device->CreateShaderResourceView(native_texture, &srv_desc, &native_srv)))
        {
            if (native_rtv != nullptr) native_rtv->Release();
            if (native_srv != nullptr) native_srv->Release();
            native_texture->Release();
            return false;
        }
        native_rtv_srgb = native_rtv;
        native_rtv_srgb->AddRef();
        if (srgb_format != linear_format)
        {
            native_rtv_srgb->Release();
            native_rtv_srgb = nullptr;
            rtv_desc.Format = static_cast<DXGI_FORMAT>(srgb_format);
            if (FAILED(native_device->CreateRenderTargetView(native_texture, &rtv_desc, &native_rtv_srgb)))
            {
                native_rtv->Release();
                native_srv->Release();
                native_texture->Release();
                return false;
            }
        }

        target.width = width;
        target.height = height;
        target.format = format;
        target.view_format = view_format;
        target.resource = resource;
        target.native_texture = native_texture;
        target.rtv = { reinterpret_cast<uint64_t>(native_rtv) };
        target.rtv_srgb = { reinterpret_cast<uint64_t>(native_rtv_srgb) };
        target.srv = { reinterpret_cast<uint64_t>(native_srv) };
        return true;
    }

    bool ensure_effect_target(reshade::api::effect_runtime *runtime, uint32_t width, uint32_t height,
        reshade::api::format format, reshade::api::format view_format = reshade::api::format::unknown)
    {
        return ensure_effect_target(g_effect_target, runtime, width, height, format, view_format);
    }

    void release_depth_target(CompositionDepthTarget &target)
    {
        if (target.rtv != 0)
            reinterpret_cast<ID3D11RenderTargetView *>(target.rtv.handle)->Release();
        if (target.srv != 0)
            reinterpret_cast<ID3D11ShaderResourceView *>(target.srv.handle)->Release();
        if (target.native_texture != nullptr)
            target.native_texture->Release();
        target = {};
    }

    void release_composition_depth_target()
    {
        std::lock_guard<std::mutex> lock(g_view_mutex);
        release_depth_target(g_composition_depth_target);
    }

    void release_scaled_depth_target()
    {
        std::lock_guard<std::mutex> lock(g_view_mutex);
        release_depth_target(g_scaled_depth_target);
    }

    void release_endfield_early_depth_target()
    {
        std::lock_guard<std::mutex> lock(g_view_mutex);
        release_depth_target(g_endfield_early_depth_target);
    }

    bool ensure_depth_target(CompositionDepthTarget &target, reshade::api::effect_runtime *runtime,
        uint32_t width, uint32_t height)
    {
        if (runtime == nullptr || runtime->get_device() == nullptr || width == 0 || height == 0)
            return false;

        std::lock_guard<std::mutex> lock(g_view_mutex);
        if (target.resource != 0 && target.width == width && target.height == height)
            return true;

        release_depth_target(target);

        auto *const native_device = reinterpret_cast<ID3D11Device *>(runtime->get_device()->get_native());
        if (native_device == nullptr)
            return false;

        D3D11_TEXTURE2D_DESC texture_desc = {};
        texture_desc.Width = width;
        texture_desc.Height = height;
        texture_desc.MipLevels = 1;
        texture_desc.ArraySize = 1;
        texture_desc.Format = DXGI_FORMAT_R32_FLOAT;
        texture_desc.SampleDesc.Count = 1;
        texture_desc.Usage = D3D11_USAGE_DEFAULT;
        texture_desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

        ID3D11Texture2D *texture = nullptr;
        ID3D11RenderTargetView *rtv = nullptr;
        ID3D11ShaderResourceView *srv = nullptr;
        if (FAILED(native_device->CreateTexture2D(&texture_desc, nullptr, &texture)) ||
            FAILED(native_device->CreateRenderTargetView(texture, nullptr, &rtv)) ||
            FAILED(native_device->CreateShaderResourceView(texture, nullptr, &srv)))
        {
            if (srv != nullptr) srv->Release();
            if (rtv != nullptr) rtv->Release();
            if (texture != nullptr) texture->Release();
            return false;
        }

        target.width = width;
        target.height = height;
        target.resource = { reinterpret_cast<uint64_t>(texture) };
        target.native_texture = texture;
        target.rtv = { reinterpret_cast<uint64_t>(rtv) };
        target.srv = { reinterpret_cast<uint64_t>(srv) };
        return true;
    }

    bool ensure_composition_depth_target(reshade::api::effect_runtime *runtime, uint32_t width, uint32_t height)
    {
        return ensure_depth_target(g_composition_depth_target, runtime, width, height);
    }

    bool bind_flipped_depth_to_target(reshade::api::effect_runtime *runtime, reshade::api::command_list *cmd_list,
        reshade::api::resource scene_depth, uint32_t width, uint32_t height, CompositionDepthTarget &target)
    {
        if (runtime == nullptr || cmd_list == nullptr || scene_depth == 0 || width == 0 || height == 0)
            return false;
        if (!ensure_depth_target(target, runtime, width, height))
            return false;

        reshade::api::resource_view source_view = {};
        GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
        if (generic_depth != nullptr &&
            generic_depth->selected_depth_stencil == scene_depth &&
            generic_depth->selected_shader_resource != 0)
        {
            source_view = generic_depth->selected_shader_resource;
        }
        if (source_view == 0)
            source_view = get_depth_target_view(scene_depth);
        if (source_view == 0)
            return false;

        if (runtime->get_device() == nullptr)
            return false;
        auto *const native_device = reinterpret_cast<ID3D11Device *>(runtime->get_device()->get_native());
        auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
        if (native_device == nullptr || native_context == nullptr || !g_blitter.initialize(native_device))
            return false;

        return g_blitter.draw(native_context,
            reinterpret_cast<ID3D11ShaderResourceView *>(source_view.handle),
            reinterpret_cast<ID3D11RenderTargetView *>(target.rtv.handle),
            width, height, true);
    }

    bool bind_flipped_depth(reshade::api::effect_runtime *runtime, reshade::api::command_list *cmd_list,
        reshade::api::resource scene_depth, uint32_t width, uint32_t height)
    {
        return bind_flipped_depth_to_target(runtime, cmd_list, scene_depth, width, height, g_composition_depth_target);
    }
    bool capture_endfield_composition_depth(reshade::api::effect_runtime *runtime, reshade::api::command_list *cmd_list,
        reshade::api::resource scene_depth, uint32_t target_width, uint32_t target_height,
        uint32_t index_count, uint32_t instance_count, uint32_t first_index, int32_t vertex_offset, uint32_t first_instance,
        uint64_t scene_depth_draws, uint64_t scene_depth_indices, bool replay_original_geometry = false,
        bool clear_target = true)
    {
        if (runtime == nullptr || cmd_list == nullptr || runtime->get_device() == nullptr || scene_depth == 0 ||
            target_width == 0 || target_height == 0 || index_count == 0)
            return false;
        if (!runtime->get_effects_state())
            return false;

        auto *const native_device = reinterpret_cast<ID3D11Device *>(runtime->get_device()->get_native());
        auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
        if (native_device == nullptr || native_context == nullptr || !g_blitter.initialize(native_device))
        {
            report_scene_failure(g_blitter_init_failures, "endfield composition depth blitter initialization failed; native Present fallback");
            return false;
        }

        if (!ensure_composition_depth_target(runtime, target_width, target_height))
        {
            report_scene_failure(g_effect_target_failures, "endfield composition depth target creation failed; native Present fallback");
            return false;
        }

        const reshade::api::resource_view depth_view = get_composition_depth_source_view(runtime, scene_depth);
        if (depth_view == 0)
        {
            report_scene_failure(g_source_view_failures, "endfield composition depth view creation failed; native Present fallback");
            return false;
        }

        if (!g_blitter.draw_composition_depth(native_context,
                reinterpret_cast<ID3D11ShaderResourceView *>(depth_view.handle),
                reinterpret_cast<ID3D11RenderTargetView *>(g_composition_depth_target.rtv.handle),
                target_width, target_height, index_count, instance_count, first_index, vertex_offset, first_instance,
                replay_original_geometry, clear_target))
        {
            report_scene_failure(g_blit_draw_failures, "endfield composition depth transform failed; native Present fallback");
            return false;
        }

        const reshade::api::resource_desc scene_desc = runtime->get_device()->get_resource_desc(scene_depth);
        g_composition_depth_source_width.store(scene_desc.texture.width, std::memory_order_relaxed);
        g_composition_depth_source_height.store(scene_desc.texture.height, std::memory_order_relaxed);
        g_composition_depth_target_width.store(target_width, std::memory_order_relaxed);
        g_composition_depth_target_height.store(target_height, std::memory_order_relaxed);
        const uint64_t capture_count = g_composition_depth_captures.fetch_add(1, std::memory_order_relaxed) + 1;
        if (capture_count <= 3)
        {
            const reshade::api::resource source_resource =
                runtime->get_device()->get_resource_from_view(depth_view);
            auto *const source_texture = reinterpret_cast<ID3D11Texture2D *>(source_resource.handle);
            run_depth_probe(native_device, native_context, source_texture, g_composition_depth_target.native_texture);
        }
        if (capture_count == 1)
        {
            D3D11_VIEWPORT viewport = {};
            UINT viewport_count = 1;
            native_context->RSGetViewports(&viewport_count, &viewport);
            const std::string message =
                "[UI Scene] endfield composition depth replay active: source=" + std::to_string(scene_desc.texture.width) +
                "x" + std::to_string(scene_desc.texture.height) + ", target=" + std::to_string(target_width) +
                "x" + std::to_string(target_height) + ", viewport=" + std::to_string(static_cast<uint32_t>(viewport.Width)) +
                "x" + std::to_string(static_cast<uint32_t>(viewport.Height)) + ".";
            reshade::log_message(reshade::log_level::info, message.c_str());
        }

        GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
        g_generic_depth_available.store(generic_depth != nullptr ? 1 : 0, std::memory_order_relaxed);
        g_last_scene_depth.store(scene_depth.handle, std::memory_order_relaxed);
        g_last_scene_depth_draws.store(scene_depth_draws, std::memory_order_relaxed);
        g_last_scene_depth_indices.store(scene_depth_indices, std::memory_order_relaxed);

        if (generic_depth != nullptr)
        {
            g_last_generic_depth_selected.store(generic_depth->selected_depth_stencil.handle, std::memory_order_relaxed);
            g_last_generic_depth_override.store(generic_depth->override_depth_stencil.handle, std::memory_order_relaxed);
            g_depth_override_matched.store(generic_depth->selected_depth_stencil == scene_depth ? 1 : 0, std::memory_order_relaxed);
            g_generic_depth_backup.store(generic_depth->using_backup_texture ? 1 : 0, std::memory_order_relaxed);
        }

        return true;
    }

    bool process_endfield_composed_scene_effect(reshade::api::effect_runtime *runtime, reshade::api::command_list *cmd_list,
        reshade::api::resource target)
    {
        std::lock_guard<std::recursive_mutex> lifecycle_lock(g_runtime_lifecycle_mutex);
        if (runtime == nullptr || cmd_list == nullptr || runtime->get_device() == nullptr || target == 0)
            return false;
        if (!runtime->get_effects_state() || g_composition_depth_target.srv == 0)
            return false;

        EndfieldSceneStage::SrvInfo target_info = {};
        target_info.resource = target.handle;
        const reshade::api::resource_desc target_desc = runtime->get_device()->get_resource_desc(target);
        target_info.width = target_desc.texture.width;
        target_info.height = target_desc.texture.height;
        target_info.format = static_cast<uint32_t>(target_desc.texture.format);

        reshade::api::resource_view target_rtv = {};
        reshade::api::resource_view target_rtv_srgb = {};
        if (!get_scene_target_views(target_info, &target_rtv, &target_rtv_srgb))
        {
            report_scene_failure(g_fallback_view_failures, "endfield composed scene target view creation failed; native Present fallback");
            return false;
        }

        g_composition_depth_override_view = g_composition_depth_target.srv.handle;
        runtime->render_effects(cmd_list, target_rtv, target_rtv_srgb);
        ++g_composition_depth_effect_frames;
        g_composition_depth_override_view = 0;

        GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
        const reshade::api::resource_view restore_view = generic_depth != nullptr
            ? generic_depth->selected_shader_resource
            : reshade::api::resource_view {};
        runtime->update_texture_bindings("DEPTH", restore_view, restore_view);
        return true;
    }

    bool process_endfield_handoff(reshade::api::effect_runtime *runtime, reshade::api::command_list *cmd_list,
        reshade::api::resource source, reshade::api::resource target, reshade::api::resource scene_depth,
        uint64_t scene_depth_draws, uint64_t scene_depth_indices,
        bool use_composition_depth = false, bool preserve_target_state = false,
        bool replay_composition_draw = false, bool indexed_draw = false,
        uint32_t vertex_count = 0, uint32_t first_vertex = 0,
        uint32_t index_count = 0, uint32_t first_index = 0, int32_t vertex_offset = 0,
        uint32_t source_srv_slot = 0, uint64_t source_view_override = 0, uint64_t depth_view_override = 0)
    {
        std::lock_guard<std::recursive_mutex> lifecycle_lock(g_runtime_lifecycle_mutex);
        if (runtime == nullptr || cmd_list == nullptr || runtime->get_device() == nullptr || source == 0 || target == 0)
            return false;

        reshade::api::device *const device = runtime->get_device();
        const reshade::api::resource_desc source_desc = device->get_resource_desc(source);
        const reshade::api::resource_desc target_desc = device->get_resource_desc(target);
        if (source_desc.type != reshade::api::resource_type::texture_2d ||
            target_desc.type != reshade::api::resource_type::texture_2d)
            return false;
        const bool flip_y = source_desc.texture.width < target_desc.texture.width;

        const reshade::api::resource_view source_view = source_view_override != 0
            ? reshade::api::resource_view { source_view_override }
            : get_source_target_view(runtime, cmd_list, source);
        if (source_view == 0)
        {
            report_scene_failure(g_source_view_failures, "endfield source texture view creation failed; native Present fallback");
            return false;
        }

        if (!ensure_effect_target(runtime, target_desc.texture.width, target_desc.texture.height, target_desc.texture.format))
        {
            report_scene_failure(g_effect_target_failures, "endfield effect target creation failed; native Present fallback");
            return false;
        }

        auto *const native_device = reinterpret_cast<ID3D11Device *>(device->get_native());
        auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
        if (native_device == nullptr || native_context == nullptr || !g_blitter.initialize(native_device))
        {
            report_scene_failure(g_blitter_init_failures, "endfield blitter initialization failed; native Present fallback");
            return false;
        }

        SavedBlitState composition_state;
        if (replay_composition_draw)
            composition_state.capture(native_context);

        // Copy the pure 3D source once into the effect target. The game's
        // composition transform is intentionally not applied here; otherwise
        // B's crop/scale/V transform would be applied twice (once for the
        // effect input and once for the final composition).
        if (!g_blitter.draw(native_context, reinterpret_cast<ID3D11ShaderResourceView *>(source_view.handle),
                reinterpret_cast<ID3D11RenderTargetView *>(g_effect_target.rtv.handle),
                g_effect_target.width, g_effect_target.height))
        {
            report_scene_failure(g_blit_draw_failures, "endfield source scale failed; native Present fallback");
            return false;
        }

        reshade::api::resource_view target_rtv = {};
        reshade::api::resource_view target_rtv_srgb = {};
        const bool owns_target_views = !replay_composition_draw;
        if (owns_target_views &&
            !create_local_scene_target_views(device, target, &target_rtv, &target_rtv_srgb))
        {
            report_scene_failure(g_fallback_view_failures, "endfield composite target view creation failed; native Present fallback");
            return false;
        }

        GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
        g_generic_depth_available.store(generic_depth != nullptr ? 1 : 0, std::memory_order_relaxed);
        g_last_scene_depth.store(scene_depth.handle, std::memory_order_relaxed);
        g_last_scene_depth_draws.store(scene_depth_draws, std::memory_order_relaxed);
        g_last_scene_depth_indices.store(scene_depth_indices, std::memory_order_relaxed);

        reshade::api::resource_view scene_depth_view = {};
        bool owns_depth_view = false;
        if (depth_view_override != 0)
        {
            scene_depth_view = reshade::api::resource_view { depth_view_override };
        }
        else if (use_composition_depth)
        {
            scene_depth_view = g_composition_depth_target.srv;
        }
        else if (scene_depth != 0)
        {
            scene_depth_view = create_local_depth_view(device, scene_depth);
            owns_depth_view = scene_depth_view != 0;
        }

        g_composition_depth_override_view = scene_depth_view != 0 ? scene_depth_view.handle : 0;
        runtime->render_effects(cmd_list, g_effect_target.rtv, g_effect_target.rtv_srgb);
        g_composition_depth_override_view = 0;

        // ReShade effects may replace the scene alpha (uFakeHDR is known to
        // write alpha=1). The game's final composition still uses the source
        // scene alpha, so restore only that channel after the effects; RGB is
        // left exactly as ReShade produced it.
        if (replay_composition_draw &&
            !g_blitter.draw_alpha(native_context,
                reinterpret_cast<ID3D11ShaderResourceView *>(source_view.handle),
                reinterpret_cast<ID3D11RenderTargetView *>(g_effect_target.rtv.handle),
                g_effect_target.width, g_effect_target.height))
        {
            report_scene_failure(g_blit_draw_failures, "endfield scene alpha restore failed; native Present fallback");
            return false;
        }

        if (scene_depth_view != 0)
        {
            runtime->update_texture_bindings("DEPTH", {}, {});
            if (owns_depth_view)
                device->destroy_resource_view(scene_depth_view);
            scene_depth_view = {};
            owns_depth_view = false;
        }

        if (replay_composition_draw)
        {
            // Restore the original composition state, then replay the same
            // vertex/index draw with the effect result in the detected source slot.
            composition_state.restore(native_context);
            SavedBlitState final_state;
            final_state.capture(native_context);
            ID3D11ShaderResourceView *effect_srv =
                reinterpret_cast<ID3D11ShaderResourceView *>(g_effect_target.srv.handle);
            native_context->PSSetShaderResources(source_srv_slot, 1, &effect_srv);
            if (indexed_draw)
                native_context->DrawIndexed(index_count, first_index, vertex_offset);
            else
                native_context->Draw(vertex_count, first_vertex);
            final_state.restore(native_context);
        }
        else if (!g_blitter.draw(native_context,
                reinterpret_cast<ID3D11ShaderResourceView *>(g_effect_target.srv.handle),
                reinterpret_cast<ID3D11RenderTargetView *>(target_rtv_srgb.handle),
                target_desc.texture.width, target_desc.texture.height, flip_y, preserve_target_state))
        {
            report_scene_failure(g_blit_failures, "endfield composite target write failed; native Present fallback");
            return false;
        }

        if (generic_depth != nullptr)
        {
            g_last_generic_depth_selected.store(generic_depth->selected_depth_stencil.handle, std::memory_order_relaxed);
            g_last_generic_depth_override.store(generic_depth->override_depth_stencil.handle, std::memory_order_relaxed);
            g_depth_override_matched.store(generic_depth->selected_depth_stencil == scene_depth ? 1 : 0, std::memory_order_relaxed);
            g_generic_depth_backup.store(generic_depth->using_backup_texture ? 1 : 0, std::memory_order_relaxed);
        }

        if (owns_target_views)
            release_local_scene_target_views(device, &target_rtv, &target_rtv_srgb);

        ++g_scaled_effect_frames;
        return true;
    }
    bool process_endfield_direct(reshade::api::effect_runtime *runtime, reshade::api::command_list *cmd_list,
        reshade::api::resource target, reshade::api::resource scene_depth,
        uint64_t target_rtv_override = 0, uint64_t target_rtv_srgb_override = 0,
        uint64_t depth_view_override = 0, bool use_linear_srgb_intermediate = false)
    {
        std::lock_guard<std::recursive_mutex> lifecycle_lock(g_runtime_lifecycle_mutex);
        if (runtime == nullptr || cmd_list == nullptr || runtime->get_device() == nullptr ||
            target == 0 || scene_depth == 0)
            return false;

        reshade::api::device *const device = runtime->get_device();
        const reshade::api::resource_desc target_desc = device->get_resource_desc(target);
        if (target_desc.type != reshade::api::resource_type::texture_2d ||
            target_desc.texture.width == 0 || target_desc.texture.height == 0)
            return false;

        auto *const native_device = reinterpret_cast<ID3D11Device *>(device->get_native());
        auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
        if (native_device == nullptr || native_context == nullptr)
            return false;

        reshade::api::resource_view target_rtv = {};
        reshade::api::resource_view target_rtv_srgb = {};
        bool owns_target_views = false;
        bool copied_to_intermediate = false;

        if (use_linear_srgb_intermediate)
        {
            if (target_desc.texture.format != reshade::api::format::r8g8b8a8_unorm ||
                target_desc.texture.samples != 1 || is_backbuffer(target))
            {
                EndfieldModule::SetFallbackReason(
                    "endfield early scene: unsupported target for isolated linear/sRGB output");
                return false;
            }

            if (!ensure_effect_target(g_endfield_early_color_target, runtime,
                    target_desc.texture.width, target_desc.texture.height, target_desc.texture.format))
            {
                EndfieldModule::SetFallbackReason("endfield early scene: isolated color target creation failed");
                return false;
            }

            native_context->CopyResource(g_endfield_early_color_target.native_texture,
                reinterpret_cast<ID3D11Resource *>(target.handle));
            target_rtv = g_endfield_early_color_target.rtv;
            target_rtv_srgb = g_endfield_early_color_target.rtv_srgb;
            copied_to_intermediate = true;
        }
        else
        {
            target_rtv = target_rtv_override != 0
                ? reshade::api::resource_view { target_rtv_override }
                : reshade::api::resource_view {};
            target_rtv_srgb = target_rtv_srgb_override != 0
                ? reshade::api::resource_view { target_rtv_srgb_override }
                : target_rtv;
            owns_target_views = target_rtv == 0;
            if (owns_target_views &&
                !create_local_scene_target_views(device, target, &target_rtv, &target_rtv_srgb))
            {
                EndfieldModule::SetFallbackReason("endfield direct scene: local target view creation failed");
                return false;
            }
        }

        reshade::api::resource_view local_depth_view = {};
        reshade::api::resource_view depth_view = {};
        if (depth_view_override != 0)
        {
            depth_view = reshade::api::resource_view { depth_view_override };
        }
        else
        {
            local_depth_view = create_local_depth_view(device, scene_depth);
            depth_view = local_depth_view;
        }
        ID3D11ShaderResourceView *held_depth_view = nullptr;
        GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
        g_generic_depth_available.store(generic_depth != nullptr ? 1 : 0, std::memory_order_relaxed);
        g_last_scene_depth.store(scene_depth.handle, std::memory_order_relaxed);
        if (generic_depth != nullptr)
        {
            g_last_generic_depth_selected.store(generic_depth->selected_depth_stencil.handle, std::memory_order_relaxed);
            g_last_generic_depth_override.store(generic_depth->override_depth_stencil.handle, std::memory_order_relaxed);
            g_depth_override_matched.store(generic_depth->selected_depth_stencil == scene_depth ? 1 : 0, std::memory_order_relaxed);
            g_generic_depth_backup.store(generic_depth->using_backup_texture ? 1 : 0, std::memory_order_relaxed);
        }

        if (depth_view == 0 && generic_depth != nullptr && generic_depth->selected_shader_resource != 0)
        {
            const uint64_t selected_handle = generic_depth->selected_shader_resource.handle;
            const uint64_t previous_handle = g_generic_depth_view_handle.exchange(selected_handle, std::memory_order_acq_rel);
            if (previous_handle != selected_handle)
                g_generic_depth_view_valid.store(true, std::memory_order_release);

            if (g_generic_depth_view_valid.load(std::memory_order_acquire))
            {
                auto *const selected_view = reinterpret_cast<ID3D11ShaderResourceView *>(selected_handle);
                selected_view->AddRef();
                const reshade::api::resource selected_resource = device->get_resource_from_view(generic_depth->selected_shader_resource);
                if (selected_resource != 0)
                {
                    const reshade::api::resource_desc selected_desc = device->get_resource_desc(selected_resource);
                    if (selected_desc.type == reshade::api::resource_type::texture_2d &&
                        selected_desc.texture.width == target_desc.texture.width &&
                        selected_desc.texture.height == target_desc.texture.height)
                    {
                        depth_view = generic_depth->selected_shader_resource;
                        held_depth_view = selected_view;
                    }
                }
                if (held_depth_view == nullptr)
                    selected_view->Release();
            }
        }

        g_composition_depth_override_view = depth_view != 0 ? depth_view.handle : 0;
        runtime->render_effects(cmd_list, target_rtv, target_rtv_srgb);
        g_composition_depth_override_view = 0;
        if (depth_view != 0)
            runtime->update_texture_bindings("DEPTH", {}, {});

        if (copied_to_intermediate)
            native_context->CopyResource(reinterpret_cast<ID3D11Resource *>(target.handle),
                g_endfield_early_color_target.native_texture);

        if (held_depth_view != nullptr)
            held_depth_view->Release();
        if (local_depth_view != 0)
            device->destroy_resource_view(local_depth_view);
        if (owns_target_views)
            release_local_scene_target_views(device, &target_rtv, &target_rtv_srgb);
        ++g_scaled_effect_frames;
        return true;
    }
    void inspect_candidate_resources(reshade::api::command_list *cmd_list)
    {
        auto *context = cmd_list != nullptr ? reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native()) : nullptr;
        if (context == nullptr)
            return;

        ID3D11RenderTargetView *rtv = nullptr;
        ID3D11DepthStencilView *dsv = nullptr;
        context->OMGetRenderTargets(1, &rtv, &dsv);
        if (rtv != nullptr)
        {
            ID3D11Resource *resource = nullptr;
            rtv->GetResource(&resource);
            if (resource != nullptr)
            {
                D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
                resource->GetType(&dimension);
                if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D)
                {
                    D3D11_TEXTURE2D_DESC desc = {};
                    static_cast<ID3D11Texture2D *>(resource)->GetDesc(&desc);
                    g_last_rt_format = static_cast<uint32_t>(desc.Format);
                }
                resource->Release();
            }
            rtv->Release();
        }
        if (dsv != nullptr)
            dsv->Release();

        ID3D11ShaderResourceView *srvs[8] = {};
        context->PSGetShaderResources(0, 8, srvs);
        g_last_srv_count = 0;
        for (EndfieldSceneStage::SrvInfo &info : g_last_srvs)
            info = {};
        for (ID3D11ShaderResourceView *srv : srvs)
        {
            if (srv == nullptr)
                continue;
            EndfieldSceneStage::SrvInfo &info = g_last_srvs[g_last_srv_count];
            info.view = reinterpret_cast<uint64_t>(srv);
            D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
            srv->GetDesc(&view_desc);
            info.view_format = static_cast<uint32_t>(view_desc.Format);
            if (g_last_srv_count == 0)
            {
                ID3D11Resource *resource = nullptr;
                srv->GetResource(&resource);
                if (resource != nullptr)
                {
                    D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
                    resource->GetType(&dimension);
                    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D)
                    {
                        D3D11_TEXTURE2D_DESC desc = {};
                        static_cast<ID3D11Texture2D *>(resource)->GetDesc(&desc);
                        g_last_srv = reinterpret_cast<uint64_t>(resource);
                        g_last_srv_width = desc.Width;
                        g_last_srv_height = desc.Height;
                        g_last_srv_format = static_cast<uint32_t>(desc.Format);
                    }
                    resource->Release();
                }
            }
            ID3D11Resource *resource = nullptr;
            srv->GetResource(&resource);
            if (resource != nullptr)
            {
                info.resource = reinterpret_cast<uint64_t>(resource);
                D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
                resource->GetType(&dimension);
                if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D)
                {
                    D3D11_TEXTURE2D_DESC desc = {};
                    static_cast<ID3D11Texture2D *>(resource)->GetDesc(&desc);
                    info.width = desc.Width;
                    info.height = desc.Height;
                    info.format = static_cast<uint32_t>(desc.Format);
                    info.bind_flags = desc.BindFlags;
                    info.mip_levels = static_cast<uint16_t>(desc.MipLevels);
                    info.array_size = desc.ArraySize;
                    info.samples = static_cast<uint16_t>(desc.SampleDesc.Count);
                }
                reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
                if (runtime != nullptr && runtime->get_device() != nullptr)
                {
                    const reshade::api::resource_desc desc = runtime->get_device()->get_resource_desc({ reinterpret_cast<uint64_t>(resource) });
                    info.usage = static_cast<uint32_t>(desc.usage);
                }
                resource->Release();
            }
            ++g_last_srv_count;
            srv->Release();
        }
    }

    bool process_endfield_early_flipped_scene(reshade::api::effect_runtime *runtime,
        reshade::api::command_list *cmd_list, reshade::api::resource target,
        reshade::api::resource scene_depth, uint64_t target_rtv)
    {
        g_endfield_early_failure_stage.store(12, std::memory_order_relaxed);
        std::lock_guard<std::recursive_mutex> lifecycle_lock(g_runtime_lifecycle_mutex);
        if (runtime == nullptr || cmd_list == nullptr || runtime->get_device() == nullptr ||
            target == 0 || scene_depth == 0 || target_rtv == 0)
            return false;

        reshade::api::device *const device = runtime->get_device();
        const reshade::api::resource_desc target_desc = device->get_resource_desc(target);
        if (target_desc.type != reshade::api::resource_type::texture_2d ||
            target_desc.texture.width == 0 || target_desc.texture.height == 0)
            return false;

        auto *const native_device = reinterpret_cast<ID3D11Device *>(device->get_native());
        auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
        if (native_device == nullptr || native_context == nullptr || !g_blitter.initialize(native_device))
            return false;
        if (!ensure_effect_target(runtime, target_desc.texture.width, target_desc.texture.height,
                target_desc.texture.format))
            return false;

        ID3D11Texture2D *copy_texture = nullptr;
        ID3D11ShaderResourceView *copy_srv = nullptr;
        D3D11_TEXTURE2D_DESC copy_desc = {};
        copy_desc.Width = target_desc.texture.width;
        copy_desc.Height = target_desc.texture.height;
        copy_desc.MipLevels = 1;
        copy_desc.ArraySize = 1;
        copy_desc.Format = static_cast<DXGI_FORMAT>(target_desc.texture.format);
        copy_desc.SampleDesc.Count = 1;
        copy_desc.Usage = D3D11_USAGE_DEFAULT;
        copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(native_device->CreateTexture2D(&copy_desc, nullptr, &copy_texture)))
            return false;

        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {};
        srv_desc.Format = static_cast<DXGI_FORMAT>(
            reshade::api::format_to_default_typed(target_desc.texture.format, 0));
        srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Texture2D.MipLevels = 1;
        if (FAILED(native_device->CreateShaderResourceView(copy_texture, &srv_desc, &copy_srv)))
        {
            copy_texture->Release();
            return false;
        }
        native_context->CopyResource(copy_texture, reinterpret_cast<ID3D11Resource *>(target.handle));

        SavedBlitState original_state;
        original_state.capture(native_context);
        bool success = false;
        reshade::api::resource_view depth_view = {};
        if (g_blitter.draw(native_context, copy_srv,
                reinterpret_cast<ID3D11RenderTargetView *>(g_effect_target.rtv.handle),
                g_effect_target.width, g_effect_target.height, true, false))
        {
            depth_view = create_local_depth_view(device, scene_depth);
            if (depth_view != 0)
            {
                g_composition_depth_override_view = depth_view.handle;
                runtime->render_effects(cmd_list, g_effect_target.rtv, g_effect_target.rtv_srgb);
                g_composition_depth_override_view = 0;
                runtime->update_texture_bindings("DEPTH", {}, {});
                device->destroy_resource_view(depth_view);
                depth_view = {};
                success = g_blitter.draw(native_context,
                    reinterpret_cast<ID3D11ShaderResourceView *>(g_effect_target.srv.handle),
                    reinterpret_cast<ID3D11RenderTargetView *>(target_rtv),
                    target_desc.texture.width, target_desc.texture.height, true, false);
            }
        }
        g_composition_depth_override_view = 0;
        original_state.restore(native_context);
        if (copy_srv != nullptr)
            copy_srv->Release();
        if (copy_texture != nullptr)
            copy_texture->Release();
        if (success)
            g_endfield_early_failure_stage.store(0, std::memory_order_relaxed);
            ++g_scaled_effect_frames;
        return success;
    }
    void evaluate_draw(reshade::api::command_list *cmd_list, uint32_t vertex_count, uint32_t index_count,
        uint32_t instance_count, uint32_t first_index, int32_t vertex_offset, uint32_t first_instance)
    {
        ++g_draw_calls;
        g_skip_current_draw = false;

        const bool full_frame_bypass_armed =
            g_endfield_full_frame_bypass_armed.load(std::memory_order_acquire);
        if (!full_frame_bypass_armed && g_skip_reshade_for_scene.load(std::memory_order_acquire))
            return;

        reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
        if (!g_ready.load(std::memory_order_acquire) || cmd_list == nullptr || runtime == nullptr || g_rendering_scene)
            return;

        const EndfieldSceneStage::TraceDraw draw_state = capture_trace_draw(cmd_list, vertex_count, index_count, 1);

        const bool full_frame_bypass_marker =
            draw_state.scene_pending &&
            draw_state.backbuffer &&
            draw_state.rt_count == 1 &&
            draw_state.vertex_count == 0 &&
            draw_state.index_count != 0 &&
            draw_state.srv_count == 2 &&
            draw_state.blend_enabled &&
            draw_state.depth_enabled &&
            draw_state.depth_write_mask == 0 &&
            draw_state.rt_width == g_back_buffer_width.load(std::memory_order_relaxed) &&
            draw_state.rt_height == g_back_buffer_height.load(std::memory_order_relaxed) &&
            draw_state.dsv_width == draw_state.rt_width &&
            draw_state.dsv_height == draw_state.rt_height;
        if (full_frame_bypass_marker)
        {
            g_endfield_full_frame_bypass_armed.store(true, std::memory_order_release);
            g_endfield_full_frame_bypass_this_frame = true;
            g_endfield_full_frame_bypass_marker_seen = true;
            g_endfield_full_frame_bypass_release_frames = 0;
            return;
        }
        if (full_frame_bypass_armed || g_endfield_full_frame_bypass_this_frame)
        {
            g_endfield_full_frame_bypass_this_frame = true;
            return;
        }
        if (g_skip_reshade_for_scene.load(std::memory_order_acquire))
            return;

        if (g_endfield_early_scene_pending)
        {
            const bool same_target =
                draw_state.rt == g_endfield_early_scene_target.handle &&
                draw_state.dsv == g_endfield_early_scene_draw_depth.handle;
            const bool ui_followup =
                same_target &&
                draw_state.rt_count == 1 &&
                draw_state.blend_enabled &&
                draw_state.depth_enabled &&
                draw_state.depth_write_mask == 0 &&
                draw_state.first_srv != 0 &&
                draw_state.srv_count >= 3 &&
                draw_state.index_count > 0 &&
                draw_state.index_count <= 128;
            if (ui_followup)
            {
                g_endfield_early_failure_stage.store(17, std::memory_order_relaxed);
                const reshade::api::resource target = g_endfield_early_scene_target;
                const reshade::api::resource effect_depth = g_endfield_early_scene_effect_depth;
                g_endfield_early_scene_pending = false;
                g_endfield_early_scene_target = {};
                g_endfield_early_scene_draw_depth = {};
                g_endfield_early_scene_effect_depth = {};

                uint64_t flipped_depth_view = 0;
                if (bind_flipped_depth_to_target(runtime, cmd_list, effect_depth,
                        draw_state.rt_width, draw_state.rt_height, g_endfield_early_depth_target))
                {
                    flipped_depth_view = g_endfield_early_depth_target.srv.handle;
                }

                g_rendering_scene = true;
                const bool rendered = process_endfield_direct(runtime, cmd_list, target, effect_depth,
                    0, 0, flipped_depth_view, true);
                g_rendering_scene = false;
                if (rendered)
                {
                    g_endfield_scene_processed = true;
                    g_scene_attempted_this_frame = true;
                    g_fallback_rendered_this_frame = true;
                    ++g_endfield_boundary_frames;
                    EndfieldModule::ClearFallbackReason();
                }
                else
                {
                    ++g_endfield_scene_failures;
                    EndfieldModule::SetFallbackReason("endfield early depth-oriented boundary injection failed; native Present fallback");
                }
                return;
            }
            if (!same_target)
            {
                g_endfield_early_scene_pending = false;
                g_endfield_early_scene_target = {};
                g_endfield_early_scene_draw_depth = {};
                g_endfield_early_scene_effect_depth = {};
            }
        }        if (draw_state.rt != 0)
        {
            const uint32_t trace_candidate_count =
                (std::min)(g_trace_scene_copy_candidate_count.load(std::memory_order_acquire), TRACE_SCENE_COPY_SLOTS);
            for (uint32_t candidate_index = 0; candidate_index < trace_candidate_count; ++candidate_index)
            {
                if (g_trace_scene_copy_targets[candidate_index].load(std::memory_order_acquire) != draw_state.rt)
                    continue;

                const uint32_t candidate_bit = 1u << candidate_index;
                const uint32_t previous_mask =
                    g_trace_scene_copy_matched_mask.fetch_or(candidate_bit, std::memory_order_acq_rel);
                if ((previous_mask & candidate_bit) == 0)
                {
                    g_trace_pre_ui_followup_hits.fetch_add(1, std::memory_order_relaxed);
                    g_trace_scene_copy_target.store(draw_state.rt, std::memory_order_release);
                    g_trace_scene_copy_depth.store(
                        g_trace_scene_copy_depths[candidate_index].load(std::memory_order_acquire),
                        std::memory_order_release);
                    annotate_trace_draw(draw_state.ordinal, EndfieldSceneStage::TracePhase::pre_ui_overlay,
                        EndfieldSceneStage::TraceTargetRole::composition, false, false, true);
                }
                break;
            }
        }

        const uint32_t back_buffer_width = g_back_buffer_width.load(std::memory_order_relaxed);
        const uint32_t back_buffer_height = g_back_buffer_height.load(std::memory_order_relaxed);

        const bool endfield_scene_candidate =
            g_unity_mode.load(std::memory_order_relaxed) &&
            draw_state.rt_count == 1 &&
            draw_state.dsv != 0 &&
            draw_state.dsv_width == draw_state.rt_width &&
            draw_state.dsv_height == draw_state.rt_height &&
            draw_state.rt_width == back_buffer_width &&
            draw_state.rt_height == back_buffer_height &&
            draw_state.viewport_width == draw_state.rt_width &&
            draw_state.viewport_height == draw_state.rt_height &&
            draw_state.vertex_count == 3 &&
            draw_state.index_count == 0 &&
            draw_state.instance_count == 1 &&
            draw_state.depth_enabled &&
            !draw_state.blend_enabled &&
            draw_state.srv_count == 1 &&
            draw_state.first_srv != 0 &&
            draw_state.srv_width == draw_state.rt_width &&
            draw_state.srv_height == draw_state.rt_height &&
            draw_state.srv_format == draw_state.rt_format &&
            g_endfield_depth_clear_resource.load(std::memory_order_acquire) == draw_state.dsv;

        if (endfield_scene_candidate && !g_endfield_scene_processed)
        {
            annotate_trace_draw(draw_state.ordinal, EndfieldSceneStage::TracePhase::final_handoff,
                EndfieldSceneStage::TraceTargetRole::backbuffer, true, false, false);
            ++g_endfield_candidate_frames;
            if (kEndfieldInjectionEnabled)
            {
                g_endfield_scene_pending = true;
                g_endfield_scene_target = { draw_state.rt };
                g_endfield_scene_depth = { draw_state.dsv };
                g_endfield_cached_target_resource.store(draw_state.rt, std::memory_order_release);
                g_endfield_cached_depth_resource.store(draw_state.dsv, std::memory_order_release);
            }
            return;
        }

        if (g_endfield_scene_pending && !g_endfield_scene_processed &&
            draw_state.rt == g_endfield_scene_target.handle &&
            draw_state.dsv == g_endfield_scene_depth.handle)
        {
            g_endfield_scene_pending = false;
            g_endfield_scene_processed = true;
            g_scene_attempted_this_frame = true;
            g_fallback_rendered_this_frame = true;

            // Create short-lived views from the resources identified on this
            // exact draw. Do not reuse a view handle across interface
            // transitions; those handles can be destroyed and recycled as a
            // different view type before ReShade consumes them.
            g_rendering_scene = true;
            const bool rendered = process_endfield_direct(runtime, cmd_list,
                g_endfield_scene_target, g_endfield_scene_depth);
            g_rendering_scene = false;
            g_endfield_view_cache_invalidated.store(false, std::memory_order_release);

            if (rendered)
            {
                ++g_fallback_renders;
                ++g_endfield_boundary_frames;
                EndfieldModule::ClearFallbackReason();
            }
            else
            {
                ++g_endfield_scene_failures;
                EndfieldModule::SetFallbackReason("endfield scene boundary injection failed; native Present fallback");
            }
            return;
        }

        // A full-size non-blended copy can be a UI handoff as well as a scene
        // handoff. Identify it by resource relationships, never by screen
        // resolution or a source-count threshold.
        const bool full_size_copy_handoff =
            true &&
            g_unity_mode.load(std::memory_order_relaxed) &&
            draw_state.rt_count == 1 &&
            draw_state.dsv != 0 &&
            draw_state.dsv_width == draw_state.rt_width &&
            draw_state.dsv_height == draw_state.rt_height &&
            draw_state.index_count == 6 &&
            !draw_state.blend_enabled &&
            draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
            draw_state.srv_width == draw_state.rt_width &&
            draw_state.srv_height == draw_state.rt_height &&
            draw_state.srv_format == draw_state.rt_format;

        const bool scene_geometry_signal =
            draw_state.dsv != 0 &&
            draw_state.rt_count == 1 &&
            draw_state.rt_width >= 320 &&
            draw_state.rt_height >= 180 &&
            (vertex_count > 8 || index_count > 12) &&
            (!draw_state.blend_enabled ||
                draw_state.rt_width != back_buffer_width ||
                draw_state.rt_height != back_buffer_height);
        if (scene_geometry_signal)
        {
            g_frame_has_scene_geometry.store(true, std::memory_order_release);
            if (!full_size_copy_handoff)
                g_frame_has_non_handoff_scene_geometry.store(true, std::memory_order_release);
        }
        if (draw_state.dsv != 0 &&
            (draw_state.rt_width != back_buffer_width || draw_state.rt_height != back_buffer_height))
        {
            g_frame_has_offscreen_scene_target.store(true, std::memory_order_release);
        }

        // This is the current UI-only composition shape: the final UI image
        // is copied full-size into the final target, with no offscreen 3D
        // target and no non-handoff 3D geometry in the frame.
        if (full_size_copy_handoff &&
            g_frame_square_scene_sources.empty() &&
            !g_frame_has_offscreen_scene_target.load(std::memory_order_acquire) &&
            !g_frame_has_non_handoff_scene_geometry.load(std::memory_order_acquire))
        {
            g_skip_reshade_for_scene.store(true, std::memory_order_release);
            ++g_ui_only_guard_frames;
            return;
        }

        // Render scale can be below the window size on ENDFIELD UI-composite
        // screens. A source/target copy is accepted only when a matching
        // scene depth exists below.
        if (true &&
            g_unity_mode.load(std::memory_order_relaxed) &&
            draw_state.dsv == 0 &&
            draw_state.index_count == 6 &&
            !draw_state.blend_enabled &&
            draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
            draw_state.srv_format == DXGI_FORMAT_R16G16B16A16_TYPELESS &&
            draw_state.rt_width == draw_state.srv_width &&
            draw_state.rt_height == draw_state.srv_height)
        {
            uint64_t scene_copy_depth = 0;
            if (const auto depth_it = g_frame_depth_by_rt.find(draw_state.first_srv);
                depth_it != g_frame_depth_by_rt.end())
            {
                scene_copy_depth = depth_it->second;
            }
            else if (const auto size_it = g_frame_depth_by_size.find(
                (static_cast<uint64_t>(draw_state.srv_width) << 32) | draw_state.srv_height);
                size_it != g_frame_depth_by_size.end())
            {
                scene_copy_depth = size_it->second;
            }
            if (scene_copy_depth != 0)
            {
                g_endfield_scene_copy_target = { draw_state.rt };
                g_endfield_scene_copy_depth = scene_copy_depth;
            }
        }

        // Observation only: record a full-size scene-color copy that has a
        // real depth association. This does not change injection behavior.
        const bool trace_scene_color_copy_shape =
            g_unity_mode.load(std::memory_order_relaxed) &&
            draw_state.rt_count == 1 &&
            !draw_state.backbuffer &&
            draw_state.dsv == 0 &&
            draw_state.first_srv != 0 &&
            draw_state.srv_count == 1 &&
            !draw_state.blend_enabled &&
            draw_state.rt_width == draw_state.srv_width &&
            draw_state.rt_height == draw_state.srv_height &&
            draw_state.rt_width == g_back_buffer_width.load(std::memory_order_relaxed) &&
            draw_state.rt_height == g_back_buffer_height.load(std::memory_order_relaxed) &&
            draw_state.rt_format == draw_state.srv_format &&
            (draw_state.index_count == 6 || (draw_state.index_count == 0 && draw_state.vertex_count == 3));
        if (trace_scene_color_copy_shape)
        {
            uint64_t trace_scene_depth = 0;
            if (const auto depth_it = g_frame_depth_by_rt.find(draw_state.first_srv);
                depth_it != g_frame_depth_by_rt.end())
            {
                trace_scene_depth = depth_it->second;
            }
            else if (const auto size_it = g_frame_depth_by_size.find(
                (static_cast<uint64_t>(draw_state.srv_width) << 32) | draw_state.srv_height);
                size_it != g_frame_depth_by_size.end())
            {
                trace_scene_depth = size_it->second;
            }
            const auto usage_it = g_frame_depth_usage.find(trace_scene_depth);
            if (trace_scene_depth != 0 && usage_it != g_frame_depth_usage.end() &&
                usage_it->second.vertices + usage_it->second.indices >= 512)
            {
                const uint32_t candidate_index =
                    g_trace_scene_copy_candidate_count.fetch_add(1, std::memory_order_acq_rel);
                if (candidate_index < TRACE_SCENE_COPY_SLOTS)
                {
                    g_trace_scene_copy_targets[candidate_index].store(draw_state.rt, std::memory_order_release);
                    g_trace_scene_copy_depths[candidate_index].store(trace_scene_depth, std::memory_order_release);
                }
                g_trace_scene_copy_pending.store(true, std::memory_order_release);
                g_trace_scene_color_copy_candidates.fetch_add(1, std::memory_order_relaxed);
            }
            annotate_trace_draw(draw_state.ordinal, EndfieldSceneStage::TracePhase::scene_color_copy,
                EndfieldSceneStage::TraceTargetRole::scene_copy, false, true, false);
        }

        // Endfield final scene composition. FrameAnalysis confirmed that this
        // full-size composition is followed by the 3D-anchored UI batch only
        // while those labels are present. Keep the color target untouched and
        // only orient the real depth to match ReShade's depth convention.
        const bool endfield_early_scene_copy =
            g_unity_mode.load(std::memory_order_relaxed) &&
            draw_state.rt_count == 1 &&
            !draw_state.backbuffer &&
            draw_state.dsv != 0 &&
            draw_state.dsv_width == draw_state.rt_width &&
            draw_state.dsv_height == draw_state.rt_height &&
            draw_state.rt_width == g_back_buffer_width.load(std::memory_order_relaxed) &&
            draw_state.rt_height == g_back_buffer_height.load(std::memory_order_relaxed) &&
            draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_UNORM &&
            draw_state.dsv_format == DXGI_FORMAT_R24G8_TYPELESS &&
            draw_state.viewport_width == draw_state.rt_width &&
            draw_state.viewport_height == draw_state.rt_height &&
            draw_state.vertex_count == 3 &&
            draw_state.index_count == 0 &&
            draw_state.instance_count == 1 &&
            draw_state.depth_enabled &&
            !draw_state.blend_enabled &&
            draw_state.depth_write_mask == 0 &&
            draw_state.srv_count == 3 &&
            draw_state.srv_widths[0] == draw_state.rt_width &&
            draw_state.srv_heights[0] == draw_state.rt_height &&
            draw_state.srv_formats[0] == DXGI_FORMAT_R16G16B16A16_FLOAT &&
            draw_state.srv_widths[1] * 2 == draw_state.rt_width &&
            draw_state.srv_heights[1] * 2 == draw_state.rt_height &&
            draw_state.srv_formats[1] == DXGI_FORMAT_R11G11B10_FLOAT &&
            draw_state.srv_widths[2] == 1024 &&
            draw_state.srv_heights[2] == 32 &&
            draw_state.srv_formats[2] == DXGI_FORMAT_R16G16B16A16_FLOAT;

        g_endfield_early_failure_stage.store(11, std::memory_order_relaxed);
        if (endfield_early_scene_copy && !g_endfield_scene_processed &&
            !g_endfield_scene_pending && !g_endfield_early_scene_pending &&
            !g_fallback_rendered_this_frame)
        {
            g_endfield_early_failure_stage.store(14, std::memory_order_relaxed);
            uint64_t early_scene_depth = 0;
            uint64_t early_scene_score = 0;
            {
                std::lock_guard<std::mutex> lock(g_state_mutex);
                for (const auto &[depth, usage] : g_frame_depth_usage)
                {
                    if (depth == draw_state.dsv || usage.width != draw_state.rt_width ||
                        usage.height != draw_state.rt_height)
                        continue;
                    const uint64_t score = usage.indices + usage.vertices;
                    if (score >= 512 && score > early_scene_score)
                    {
                        early_scene_score = score;
                        early_scene_depth = depth;
                    }
                }
            }
            if (early_scene_depth == 0)
            {
                GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
                if (generic_depth != nullptr && generic_depth->selected_depth_stencil != 0)
                {
                    const reshade::api::resource_desc depth_desc =
                        runtime->get_device()->get_resource_desc(generic_depth->selected_depth_stencil);
                    if (depth_desc.type == reshade::api::resource_type::texture_2d &&
                        depth_desc.texture.width == draw_state.rt_width &&
                        depth_desc.texture.height == draw_state.rt_height &&
                        generic_depth->selected_depth_stencil.handle != draw_state.dsv)
                    {
                        early_scene_depth = generic_depth->selected_depth_stencil.handle;
                    }
                }
            }
            if (early_scene_depth != 0) g_endfield_early_failure_stage.store(15, std::memory_order_relaxed);
            if (early_scene_depth != 0)
            {
                g_endfield_early_failure_stage.store(16, std::memory_order_relaxed);
                g_endfield_early_scene_pending = true;
                g_endfield_early_scene_target = { draw_state.rt };
                g_endfield_early_scene_draw_depth = { draw_state.dsv };
                g_endfield_early_scene_effect_depth = { early_scene_depth };
            }
        }
        if (g_pending_composed_scene_effect && !g_fallback_rendered_this_frame &&
            draw_state.rt_count == 1 && draw_state.blend_enabled &&
            draw_state.rt == g_pending_composed_scene_target.handle)
        {
            g_scene_attempted_this_frame = true;
            g_rendering_scene = true;
            const bool rendered = process_endfield_composed_scene_effect(runtime, cmd_list,
                g_pending_composed_scene_target);
            g_rendering_scene = false;

            g_pending_composed_scene_effect = false;
            g_pending_composed_scene_target = {};
            g_composition_depth_override_view = 0;
            g_fallback_rendered_this_frame = true;
            if (rendered)
            {
                ++g_fallback_renders;
                EndfieldModule::ClearFallbackReason();
            }
        }

        EndfieldSceneStage::SrvInfo scene_srv = {};
        reshade::api::resource scene_depth {};
        bool attempt_scene_render = false;
        bool scene_depth_flip = false;
        bool attempt_composition_depth_capture = false;
        bool composition_depth_replay_geometry = false;
        bool attempt_scaled_scene_consumer = false;
        bool scaled_scene_use_composition_depth = true;
        bool scaled_scene_depth_needs_flip = false;
        bool attempt_square_scene_batch = false;
        bool finalize_square_scene_batch = false;
        reshade::api::resource scaled_scene_source {};
        reshade::api::resource scaled_scene_target {};
        reshade::api::resource scaled_scene_depth {};
        uint32_t scaled_scene_source_slot = 0;
        uint64_t scaled_scene_source_view = 0;
        uint64_t scaled_scene_depth_draws = 0;
        uint64_t scaled_scene_depth_indices = 0;
        uint64_t composition_scene_depth_draws = 0;
        uint64_t composition_scene_depth_indices = 0;
        constexpr bool endfield_mode = true;
        const bool unity_lens_scene_handoff =
            !endfield_mode &&
            g_unity_mode.load(std::memory_order_relaxed) &&
            draw_state.rt_count == 1 &&
            draw_state.dsv == 0 &&
            draw_state.index_count == 6 &&
            !draw_state.blend_enabled &&
            draw_state.rt_format == DXGI_FORMAT_R16G16B16A16_TYPELESS &&
            draw_state.first_srv != 0 &&
            draw_state.rt_width == draw_state.srv_width &&
            draw_state.rt_height == draw_state.srv_height &&
            draw_state.rt_width >= 320 &&
            draw_state.rt_height >= 180;
        const bool endfield_scene_handoff =
            endfield_mode &&
            g_unity_mode.load(std::memory_order_relaxed) &&
            draw_state.rt_count == 1 &&
            draw_state.dsv != 0 &&
            draw_state.index_count == 6 &&
            !draw_state.blend_enabled &&
            draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
            draw_state.first_srv != 0 &&
            draw_state.rt_width == g_back_buffer_width.load(std::memory_order_relaxed) &&
            draw_state.rt_height == g_back_buffer_height.load(std::memory_order_relaxed) &&
            draw_state.srv_width * 10 >= draw_state.rt_width * 9 &&
            draw_state.srv_height * 10 >= draw_state.rt_height * 9;
        const bool endfield_direct_target_candidate =
            endfield_mode &&
            g_unity_mode.load(std::memory_order_relaxed) &&
            draw_state.rt_count == 1 &&
            draw_state.dsv != 0 &&
            !draw_state.blend_enabled &&
            draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
            draw_state.rt_width == g_back_buffer_width.load(std::memory_order_relaxed) &&
            draw_state.rt_height == g_back_buffer_height.load(std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(g_state_mutex);
            if (g_current_dsv != 0)
            {
                DepthUsage &usage = g_frame_depth_usage[g_current_dsv.handle];
                usage.draws++;
                usage.vertices += vertex_count;
                usage.indices += index_count;
            }

            const bool square_scene_source_copy =
                endfield_mode &&
                draw_state.rt_count == 1 &&
                draw_state.dsv == 0 &&
                draw_state.index_count == 6 &&
                !draw_state.blend_enabled &&
                draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
                draw_state.srv_width == draw_state.srv_height &&
                draw_state.rt_width == draw_state.srv_width &&
                draw_state.rt_height == draw_state.srv_height &&
                draw_state.srv_format == DXGI_FORMAT_R16G16B16A16_TYPELESS;
            if (square_scene_source_copy)
            {
                g_frame_has_square_scene_source = true;
                const bool already_recorded = std::any_of(
                    g_frame_square_scene_sources.begin(), g_frame_square_scene_sources.end(),
                    [&](const SquareSceneSource &source) { return source.resource == draw_state.rt; });
                if (!already_recorded)
                {
                    g_frame_square_scene_sources.push_back({
                        draw_state.rt, draw_state.rt_width, draw_state.rt_height
                    });
                }
            }

            // This square multi-source scene is handled by the game itself.
            // Sources can be opened or closed independently, so the scene
            // identity is the observed source resource plus its matching
            // depth-backed composition draw. No screen-resolution comparison
            // is used here; the active target follows the game resolution.
            bool square_scene_composition = false;
            if (!g_frame_square_scene_sources.empty() &&
                draw_state.rt_count == 1 &&
                draw_state.dsv != 0 &&
                draw_state.dsv_width == draw_state.rt_width &&
                draw_state.dsv_height == draw_state.rt_height &&
                draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
                draw_state.blend_enabled &&
                draw_state.index_count == 6)
            {
                for (uint32_t index = 0; index < draw_state.srv_count; ++index)
                {
                    if (draw_state.srv_resources[index] == 0 ||
                        draw_state.srv_slots[index] != draw_state.first_srv_slot ||
                        draw_state.srv_formats[index] != draw_state.rt_format)
                        continue;

                    const bool matches_scene_source = std::any_of(
                        g_frame_square_scene_sources.begin(), g_frame_square_scene_sources.end(),
                        [&](const SquareSceneSource &source) {
                            return source.resource == draw_state.srv_resources[index] &&
                                source.width == draw_state.srv_widths[index] &&
                                source.height == draw_state.srv_heights[index];
                        });
                    if (matches_scene_source)
                    {
                        square_scene_composition = true;
                        break;
                    }
                }
            }
            if (square_scene_composition)
            {
                g_skip_reshade_for_scene.store(true, std::memory_order_release);
                return;
            }

            const auto direct_depth_it = g_frame_depth_usage.find(draw_state.dsv);
            const bool endfield_direct_scene_target =
                endfield_direct_target_candidate &&
                direct_depth_it != g_frame_depth_usage.end() &&
                direct_depth_it->second.vertices >= 512;
            const bool backbuffer = is_backbuffer(g_current_rt);
            const bool candidate = g_unity_mode.load(std::memory_order_relaxed) && g_saw_depth_this_frame && backbuffer && g_current_dsv == 0 &&
                g_current_rtv != 0 && g_current_rt_count == 1 && vertex_count != 0 && vertex_count <= 8 && index_count == 0;
            const bool indexed_candidate = g_unity_mode.load(std::memory_order_relaxed) && g_saw_depth_this_frame && backbuffer && g_current_dsv == 0 &&
                g_current_rtv != 0 && g_current_rt_count == 1 && vertex_count == 0 && index_count != 0 && index_count <= 12;
            g_last_rt = g_current_rt.handle;
            g_last_dsv = g_current_dsv.handle;
            g_last_vertex_count = vertex_count;
            g_last_index_count = index_count;
            g_last_rt_count = g_current_rt_count;
            g_last_backbuffer = backbuffer;
            g_last_candidate = candidate || indexed_candidate;
            if (g_last_candidate)
            {
                g_last_blend_enabled = is_blend_enabled(cmd_list);
                inspect_candidate_resources(cmd_list);
                ++g_candidate_draws;
            }
            const bool pending_scene_target =
                g_has_pending_scene_target &&
                draw_state.rt != 0 &&
                g_pending_scene_target.handle == draw_state.rt;
            const bool unity_lens_ui_overlay_start =
                !endfield_mode &&
                pending_scene_target &&
                draw_state.dsv != 0 &&
                draw_state.blend_enabled &&
                draw_state.first_srv != 0 &&
                (draw_state.srv_width < draw_state.rt_width ||
                    draw_state.srv_height < draw_state.rt_height ||
                    draw_state.srv_count >= 2);
            const bool direct_scene_composite_draw =
                endfield_mode &&
                g_pending_scene_direct_target &&
                pending_scene_target &&
                g_pending_scene_depth != 0 &&
                draw_state.dsv == g_pending_scene_depth.handle &&
                draw_state.blend_enabled &&
                draw_state.srv_width * 4 >= draw_state.rt_width * 3 &&
                draw_state.srv_height * 4 >= draw_state.rt_height * 3 &&
                draw_state.srv_format == draw_state.rt_format;
            const bool endfield_ui_overlay_start =
                endfield_mode &&
                !g_pending_scene_direct_target &&
                pending_scene_target &&
                g_pending_scene_depth != 0 &&
                draw_state.dsv == g_pending_scene_depth.handle &&
                draw_state.blend_enabled &&
                draw_state.first_srv != 0;
            const bool endfield_direct_scene_ready =
                endfield_mode &&
                g_pending_scene_direct_target &&
                g_direct_scene_composite_seen &&
                pending_scene_target &&
                g_pending_scene_depth != 0 &&
                draw_state.dsv == g_pending_scene_depth.handle &&
                !direct_scene_composite_draw;
            int32_t composition_srv_index = -1;
            uint64_t composition_srv_area = 0;
            bool composition_srv_preferred = false;

            // The scene copy target is the exact resource produced by the
            // 3D-scene-to-color copy earlier in this frame. Prefer that
            // dependency over a same-sized UI placement SRV.
            if (g_endfield_scene_copy_target != 0)
            {
                for (uint32_t i = 0; i < draw_state.srv_count; ++i)
                {
                    if (draw_state.srv_resources[i] == g_endfield_scene_copy_target.handle)
                    {
                        composition_srv_index = static_cast<int32_t>(i);
                        composition_srv_area =
                            static_cast<uint64_t>(draw_state.srv_widths[i]) * draw_state.srv_heights[i];
                        composition_srv_preferred = true;
                        break;
                    }
                }
            }

            if (composition_srv_index < 0)
            {
                for (uint32_t i = 0; i < draw_state.srv_count; ++i)
                {
                    const uint64_t area = static_cast<uint64_t>(draw_state.srv_widths[i]) * draw_state.srv_heights[i];
                    if (draw_state.srv_resources[i] == 0 ||
                        draw_state.srv_widths[i] <= draw_state.rt_width ||
                        draw_state.srv_heights[i] <= draw_state.rt_height ||
                        draw_state.srv_formats[i] != draw_state.rt_format)
                        continue;

                    // Fallback for older layouts: prefer the structural
                    // non-zero scene slot over a same-sized UI placement.
                    const bool preferred = draw_state.srv_slots[i] != 0;
                    if (!composition_srv_preferred && preferred)
                    {
                        composition_srv_index = static_cast<int32_t>(i);
                        composition_srv_area = area;
                        composition_srv_preferred = true;
                    }
                    else if (composition_srv_preferred == preferred && area > composition_srv_area)
                    {
                        composition_srv_index = static_cast<int32_t>(i);
                        composition_srv_area = area;
                    }
                }
            }

            int32_t short_composition_srv_index = -1;
            if (composition_srv_index < 0)
            {
                for (uint32_t i = 0; i < draw_state.srv_count; ++i)
                {
                    if (draw_state.srv_resources[i] == 0 ||
                        draw_state.srv_slots[i] != draw_state.first_srv_slot ||
                        draw_state.srv_formats[i] != draw_state.rt_format ||
                        draw_state.srv_widths[i] != draw_state.rt_width ||
                        draw_state.srv_heights[i] + 1 != draw_state.rt_height)
                        continue;

                    short_composition_srv_index = static_cast<int32_t>(i);
                    break;
                }
            }

            int32_t square_composition_srv_index = -1;
            uint64_t square_scene_depth = 0;
            uint64_t square_scene_usage_score = 0;
            if (composition_srv_index < 0 && short_composition_srv_index < 0)
            {
                for (uint32_t i = 0; i < draw_state.srv_count; ++i)
                {
                    if (draw_state.srv_resources[i] == 0 ||
                        draw_state.srv_slots[i] != draw_state.first_srv_slot ||
                        draw_state.srv_formats[i] != draw_state.rt_format ||
                        draw_state.srv_widths[i] >= draw_state.rt_width ||
                        draw_state.srv_heights[i] <= draw_state.rt_height ||
                        draw_state.srv_widths[i] != draw_state.srv_heights[i])
                        continue;

                    // Square off-screen scene images are composed into the
                    // final target through a full-screen draw, with the scene
                    // depth still associated by resource size. Some screens
                    // have multiple square sources; choose the depth backed by
                    // the largest geometry batch so a background layer does not
                    // hide the detailed 3D model layer.
                    uint64_t candidate_depth = 0;
                    uint64_t candidate_score = 0;
                    for (const auto &[depth, usage] : g_frame_depth_usage)
                    {
                        if (usage.width != draw_state.srv_widths[i] ||
                            usage.height != draw_state.srv_heights[i])
                            continue;
                        const uint64_t score = usage.indices + usage.vertices;
                        if (score > candidate_score)
                        {
                            candidate_depth = depth;
                            candidate_score = score;
                        }
                    }

                    if (candidate_depth != 0 && candidate_score >= 512 &&
                        candidate_score > square_scene_usage_score)
                    {
                        square_composition_srv_index = static_cast<int32_t>(i);
                        square_scene_depth = candidate_depth;
                        square_scene_usage_score = candidate_score;
                    }
                }
            }

            uint64_t offscreen_scene_depth = 0;
            if (composition_srv_index >= 0 && composition_srv_preferred && g_endfield_scene_copy_depth != 0)
            {
                offscreen_scene_depth = g_endfield_scene_copy_depth;
            }
            else if (composition_srv_index >= 0)
            {
                const uint64_t source = draw_state.srv_resources[composition_srv_index];
                if (const auto offscreen_depth_by_rt = g_frame_depth_by_rt.find(source);
                    offscreen_depth_by_rt != g_frame_depth_by_rt.end())
                {
                    offscreen_scene_depth = offscreen_depth_by_rt->second;
                }
                else if (const auto offscreen_depth_by_size = g_frame_depth_by_size.find(
                    (static_cast<uint64_t>(draw_state.srv_widths[composition_srv_index]) << 32) |
                    draw_state.srv_heights[composition_srv_index]);
                    offscreen_depth_by_size != g_frame_depth_by_size.end())
                {
                    offscreen_scene_depth = offscreen_depth_by_size->second;
                }
            }

            uint64_t short_scene_depth = 0;
            if (short_composition_srv_index >= 0)
            {
                const uint64_t source = draw_state.srv_resources[short_composition_srv_index];
                if (const auto depth_by_rt = g_frame_depth_by_rt.find(source);
                    depth_by_rt != g_frame_depth_by_rt.end())
                {
                    short_scene_depth = depth_by_rt->second;
                }
                else if (const auto depth_by_size = g_frame_depth_by_size.find(
                    (static_cast<uint64_t>(draw_state.srv_widths[short_composition_srv_index]) << 32) |
                    draw_state.srv_heights[short_composition_srv_index]);
                    depth_by_size != g_frame_depth_by_size.end())
                {
                    short_scene_depth = depth_by_size->second;
                }
            }

            if (endfield_scene_handoff)
            {
                g_frame_has_scene_geometry.store(true, std::memory_order_release);
                if (!g_endfield_handoff_seen_this_frame)
                {
                    g_endfield_handoff_seen_this_frame = true;
                    g_endfield_first_handoff_target = { draw_state.rt };
                    g_endfield_first_handoff_depth = { draw_state.dsv };
                }
                else if (draw_state.rt != g_endfield_first_handoff_target.handle ||
                    draw_state.dsv != g_endfield_first_handoff_depth.handle)
                {
                    g_endfield_second_handoff_seen_this_frame = true;
                }
            }

            const bool endfield_composition_draw =
                endfield_mode &&
                g_unity_mode.load(std::memory_order_relaxed) &&
                draw_state.rt_count == 1 &&
                draw_state.dsv != 0 &&
                draw_state.rt_width == g_back_buffer_width.load(std::memory_order_relaxed) &&
                draw_state.rt_height == g_back_buffer_height.load(std::memory_order_relaxed) &&
                draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
                draw_state.blend_enabled &&
                composition_srv_index >= 0;
            // ENDFIELD B-scene only: the game composes an oversized off-screen
            // 3D source into the final target with its own geometry/UV
            // transform. This is a B-specific coordinate handoff, not a
            // generic UI boundary. Keep the source copy separate and replay
            // the original composition draw only for the final write.
            const uint64_t composition_source_width = composition_srv_index >= 0
                ? draw_state.srv_widths[composition_srv_index] : 0;
            const uint64_t composition_source_height = composition_srv_index >= 0
                ? draw_state.srv_heights[composition_srv_index] : 0;
            // The original B path is used when the off-screen 3D image is
            // substantially larger than the final target and the game's
            // compositor transform is therefore required for depth too.
            const bool endfield_short_scene_composite =
                endfield_mode &&
                g_unity_mode.load(std::memory_order_relaxed) &&
                draw_state.rt_count == 1 &&
                draw_state.dsv != 0 &&
                draw_state.rt_width == g_back_buffer_width.load(std::memory_order_relaxed) &&
                draw_state.rt_height == g_back_buffer_height.load(std::memory_order_relaxed) &&
                draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
                draw_state.blend_enabled &&
                draw_state.index_count == 6 &&
                short_composition_srv_index >= 0 &&
                short_scene_depth != 0;
            const bool endfield_square_scene_composite =
                endfield_mode &&
                g_unity_mode.load(std::memory_order_relaxed) &&
                draw_state.rt_count == 1 &&
                draw_state.dsv != 0 &&
                draw_state.rt_width == g_back_buffer_width.load(std::memory_order_relaxed) &&
                draw_state.rt_height == g_back_buffer_height.load(std::memory_order_relaxed) &&
                draw_state.rt_format == DXGI_FORMAT_R8G8B8A8_TYPELESS &&
                draw_state.blend_enabled &&
                draw_state.index_count == 6 &&
                square_composition_srv_index >= 0 &&
                square_scene_depth != 0 &&
                g_frame_processed_scene_sources.find(
                    draw_state.srv_resources[square_composition_srv_index]) ==
                    g_frame_processed_scene_sources.end();
            if (endfield_composition_draw || short_composition_srv_index >= 0 ||
                square_composition_srv_index >= 0)
                g_frame_has_scene_geometry.store(true, std::memory_order_release);

            const bool endfield_b_scene_composite =
                endfield_composition_draw &&
                offscreen_scene_depth != 0 &&
                g_endfield_scene_copy_target != 0 &&
                composition_srv_preferred &&
                composition_source_width * 100 >= static_cast<uint64_t>(draw_state.rt_width) * 120 &&
                composition_source_height * 100 >= static_cast<uint64_t>(draw_state.rt_height) * 120;
            const bool endfield_offscreen_scene_composite =
                endfield_composition_draw &&
                offscreen_scene_depth != 0 &&
                g_endfield_scene_copy_target != 0 &&
                composition_srv_preferred &&
                !endfield_b_scene_composite;
            const bool ui_overlay_start =
                !g_frame_has_square_scene_source &&
                (unity_lens_ui_overlay_start || endfield_ui_overlay_start || endfield_direct_scene_ready);

            if (endfield_short_scene_composite && !g_fallback_rendered_this_frame)
            {
                scaled_scene_source = { draw_state.srv_resources[short_composition_srv_index] };
                scaled_scene_source_slot = draw_state.srv_slots[short_composition_srv_index];
                scaled_scene_source_view = draw_state.srv_views[short_composition_srv_index];
                scaled_scene_target = { draw_state.rt };
                scaled_scene_depth = { short_scene_depth };
                if (const auto short_usage = g_frame_depth_usage.find(short_scene_depth);
                    short_usage != g_frame_depth_usage.end())
                {
                    scaled_scene_depth_draws = short_usage->second.draws;
                    scaled_scene_depth_indices = short_usage->second.indices;
                }
                else
                {
                    scaled_scene_depth_draws = g_pending_scene_depth_draws;
                    scaled_scene_depth_indices = g_pending_scene_depth_indices;
                }
                attempt_scaled_scene_consumer = true;
            }
            else if (endfield_square_scene_composite)
            {
                const uint64_t square_source = draw_state.srv_resources[square_composition_srv_index];
                const bool source_is_recorded = std::any_of(
                    g_frame_square_scene_sources.begin(), g_frame_square_scene_sources.end(),
                    [&](const SquareSceneSource &source) { return source.resource == square_source; });
                if (source_is_recorded && g_frame_square_scene_sources.size() > 1 &&
                    !g_square_scene_batch_finalized)
                {
                    if (!g_square_scene_batch_active)
                    {
                        g_square_scene_batch_active = true;
                        g_square_scene_batch_expected =
                            static_cast<uint32_t>(g_frame_square_scene_sources.size());
                        g_square_scene_batch_processed = 0;
                    }
                    ++g_square_scene_batch_processed;
                    finalize_square_scene_batch =
                        g_square_scene_batch_processed >= g_square_scene_batch_expected;
                    scaled_scene_source = { square_source };
                    scaled_scene_source_slot = draw_state.srv_slots[square_composition_srv_index];
                    scaled_scene_source_view = draw_state.srv_views[square_composition_srv_index];
                    scaled_scene_target = { draw_state.rt };
                    scaled_scene_depth = { square_scene_depth };
                    if (const auto scene_usage = g_frame_depth_usage.find(square_scene_depth);
                        scene_usage != g_frame_depth_usage.end())
                    {
                        scaled_scene_depth_draws = scene_usage->second.draws;
                        scaled_scene_depth_indices = scene_usage->second.indices;
                    }
                    else
                    {
                        scaled_scene_depth_draws = g_pending_scene_depth_draws;
                        scaled_scene_depth_indices = g_pending_scene_depth_indices;
                    }
                    attempt_square_scene_batch = true;
                }
                else if (!g_square_scene_batch_finalized)
                {
                    scaled_scene_source = { square_source };
                    scaled_scene_source_slot = draw_state.srv_slots[square_composition_srv_index];
                    scaled_scene_source_view = draw_state.srv_views[square_composition_srv_index];
                    scaled_scene_target = { draw_state.rt };
                    scaled_scene_depth = { square_scene_depth };
                    if (const auto scene_usage = g_frame_depth_usage.find(square_scene_depth);
                        scene_usage != g_frame_depth_usage.end())
                    {
                        scaled_scene_depth_draws = scene_usage->second.draws;
                        scaled_scene_depth_indices = scene_usage->second.indices;
                    }
                    else
                    {
                        scaled_scene_depth_draws = g_pending_scene_depth_draws;
                        scaled_scene_depth_indices = g_pending_scene_depth_indices;
                    }
                    attempt_scaled_scene_consumer = true;
                }
            }
            else if (endfield_b_scene_composite && !g_fallback_rendered_this_frame)
            {
                scene_srv.resource = draw_state.rt;
                scene_depth = { offscreen_scene_depth };
                if (const auto offscreen_usage = g_frame_depth_usage.find(offscreen_scene_depth);
                    offscreen_usage != g_frame_depth_usage.end())
                {
                    composition_scene_depth_draws = offscreen_usage->second.draws;
                    composition_scene_depth_indices = offscreen_usage->second.indices;
                }
                else
                {
                    composition_scene_depth_draws = g_pending_scene_depth_draws;
                    composition_scene_depth_indices = g_pending_scene_depth_indices;
                }
                composition_depth_replay_geometry = true;
                attempt_composition_depth_capture = true;
            }
            else if (endfield_offscreen_scene_composite && !g_fallback_rendered_this_frame)
            {
                scaled_scene_source = { draw_state.srv_resources[composition_srv_index] };
                scaled_scene_source_slot = draw_state.srv_slots[composition_srv_index];
                scaled_scene_source_view = draw_state.srv_views[composition_srv_index];
                scaled_scene_target = { draw_state.rt };
                scaled_scene_depth = { offscreen_scene_depth };
                if (const auto offscreen_usage = g_frame_depth_usage.find(offscreen_scene_depth);
                    offscreen_usage != g_frame_depth_usage.end())
                {
                    scaled_scene_depth_draws = offscreen_usage->second.draws;
                    scaled_scene_depth_indices = offscreen_usage->second.indices;
                }
                else
                {
                    scaled_scene_depth_draws = g_pending_scene_depth_draws;
                    scaled_scene_depth_indices = g_pending_scene_depth_indices;
                }
                scaled_scene_use_composition_depth = false;
                scaled_scene_depth_needs_flip =
                    draw_state.srv_widths[composition_srv_index] < draw_state.rt_width &&
                    draw_state.srv_heights[composition_srv_index] < draw_state.rt_height;
                attempt_scaled_scene_consumer = true;
            }
            else if (ui_overlay_start && !g_fallback_rendered_this_frame)
            {
                scene_srv.resource = draw_state.rt;
                scene_depth = g_pending_scene_effect_depth != 0 ? g_pending_scene_effect_depth : g_pending_scene_depth;
                scene_depth_flip = g_pending_scene_depth_flip;
                attempt_scene_render = true;
                g_fallback_rendered_this_frame = true;
                g_has_pending_scene_target = false;
                g_pending_scene_target = {};
                g_pending_scene_depth = {};
                g_pending_scene_effect_depth = {};
                g_pending_scene_depth_flip = false;
                g_pending_scene_direct_target = false;
                g_direct_scene_composite_seen = false;
            }
            // A full-size indexed handoff also matches the direct-target shape.
            // It must win; otherwise direct-target handling waits for a
            // composite that this render path never emits.
            if (endfield_direct_scene_target && !endfield_scene_handoff &&
                !g_has_pending_scene_target && !g_fallback_rendered_this_frame)
            {
                g_has_pending_scene_target = true;
                g_pending_scene_target = { draw_state.rt };
                g_pending_scene_depth = { draw_state.dsv };
                g_pending_scene_effect_depth = { draw_state.dsv };
                g_pending_scene_depth_flip = false;
                g_pending_scene_depth_draws = direct_depth_it->second.draws;
                g_pending_scene_depth_indices = direct_depth_it->second.indices;
                g_pending_scene_direct_target = true;
                g_direct_scene_composite_seen = false;
            }
            else if (unity_lens_scene_handoff && !g_fallback_rendered_this_frame)
            {
                g_has_pending_scene_target = true;
                g_pending_scene_target = { draw_state.rt };
                g_pending_scene_depth = {};
                g_pending_scene_effect_depth = {};
                g_pending_scene_depth_flip = false;
                g_pending_scene_depth_draws = 0;
                g_pending_scene_depth_indices = 0;

                uint64_t best_score = 0;
                for (const auto &[depth, usage] : g_frame_depth_usage)
                {
                    if (usage.width != draw_state.srv_width || usage.height != draw_state.srv_height)
                        continue;
                    const uint64_t score = usage.indices + usage.vertices;
                    if (score > best_score || (score == best_score && usage.draws > g_pending_scene_depth_draws))
                    {
                        best_score = score;
                        g_pending_scene_depth = { depth };
                        g_pending_scene_depth_draws = usage.draws;
                        g_pending_scene_depth_indices = usage.indices;
                    }
                }

                if (g_pending_scene_depth == 0)
                {
                    if (const auto it = g_frame_depth_by_rt.find(draw_state.first_srv); it != g_frame_depth_by_rt.end())
                        g_pending_scene_depth = { it->second };
                    else if (const auto size_it = g_frame_depth_by_size.find(
                        (static_cast<uint64_t>(draw_state.srv_width) << 32) | draw_state.srv_height); size_it != g_frame_depth_by_size.end())
                        g_pending_scene_depth = { size_it->second };

                }
            }
            else if (endfield_scene_handoff && !g_fallback_rendered_this_frame)
            {
                // The handoff DSV is a composition depth, not the actual 3D scene
                // depth. Prefer the off-screen scene depth found from the source
                // SRV/size; only fall back when no matching scene depth exists.
                uint64_t handoff_scene_depth = offscreen_scene_depth;

                // Generic pre-UI handoffs still need the actual scene depth
                // even when the composition source format differs from the
                // final target. A/B scene-copy paths keep their existing
                // composition-depth decision.
                if (handoff_scene_depth == 0 &&
                    g_endfield_scene_copy_target == 0 &&
                    composition_srv_index < 0)
                {
                    if (const auto depth_by_rt = g_frame_depth_by_rt.find(draw_state.first_srv);
                        depth_by_rt != g_frame_depth_by_rt.end())
                    {
                        handoff_scene_depth = depth_by_rt->second;
                    }
                    else if (const auto depth_by_size = g_frame_depth_by_size.find(
                        (static_cast<uint64_t>(draw_state.srv_width) << 32) | draw_state.srv_height);
                        depth_by_size != g_frame_depth_by_size.end())
                    {
                        handoff_scene_depth = depth_by_size->second;
                    }
                }

                if (handoff_scene_depth == 0)
                    handoff_scene_depth = draw_state.dsv;

                g_has_pending_scene_target = true;
                g_pending_scene_target = { draw_state.rt };
                g_pending_scene_depth = { draw_state.dsv };
                g_pending_scene_effect_depth = { handoff_scene_depth };
                g_pending_scene_depth_flip = g_endfield_two_stage_scene;
                g_pending_scene_depth_draws = 0;
                g_pending_scene_depth_indices = 0;
                if (const auto it = g_frame_depth_usage.find(handoff_scene_depth); it != g_frame_depth_usage.end())
                {
                    g_pending_scene_depth_draws = it->second.draws;
                    g_pending_scene_depth_indices = it->second.indices;
                }
                g_pending_scene_direct_target = false;
                g_direct_scene_composite_seen = false;
            }
            if (direct_scene_composite_draw)
                g_direct_scene_composite_seen = true;
        }

        if (attempt_square_scene_batch)
        {
            auto *const native_device = reinterpret_cast<ID3D11Device *>(runtime->get_device()->get_native());
            auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
            const reshade::api::resource_desc target_desc =
                runtime->get_device()->get_resource_desc(scaled_scene_target);
            const bool first_batch_source = g_square_scene_batch_processed == 1;

            if (native_device == nullptr || native_context == nullptr ||
                target_desc.type != reshade::api::resource_type::texture_2d ||
                !ensure_effect_target(runtime, target_desc.texture.width, target_desc.texture.height,
                    target_desc.texture.format))
            {
                report_scene_failure(g_effect_target_failures,
                    "endfield square scene batch target creation failed; native Present fallback");
                return;
            }

            SavedBlitState source_state;
            source_state.capture(native_context);
            ID3D11RenderTargetView *const effect_rtv =
                reinterpret_cast<ID3D11RenderTargetView *>(g_effect_target.rtv.handle);
            if (first_batch_source)
            {
                const FLOAT clear_value[4] = { 0, 0, 0, 0 };
                native_context->ClearRenderTargetView(effect_rtv, clear_value);
            }
            native_context->OMSetRenderTargets(1, &effect_rtv, nullptr);
            native_context->OMSetDepthStencilState(nullptr, 0);
            ID3D11ShaderResourceView *const source_srv =
                reinterpret_cast<ID3D11ShaderResourceView *>(scaled_scene_source_view);
            native_context->PSSetShaderResources(scaled_scene_source_slot, 1, &source_srv);
            if (index_count != 0)
                native_context->DrawIndexed(index_count, first_index, vertex_offset);
            else
                native_context->Draw(vertex_count, first_index);
            source_state.restore(native_context);

            const bool depth_captured = capture_endfield_composition_depth(runtime, cmd_list,
                scaled_scene_depth, target_desc.texture.width, target_desc.texture.height,
                index_count, instance_count, first_index, vertex_offset, first_instance,
                scaled_scene_depth_draws, scaled_scene_depth_indices, true, first_batch_source);
            if (!depth_captured)
            {
                ++g_composition_depth_failures;
                return;
            }

            if (!finalize_square_scene_batch)
                return;

            std::lock_guard<std::recursive_mutex> lifecycle_lock(g_runtime_lifecycle_mutex);
            g_square_scene_batch_finalized = true;
            g_scene_attempted_this_frame = true;
            g_rendering_scene = true;
            g_composition_depth_override_view = g_composition_depth_target.srv.handle;
            runtime->render_effects(cmd_list, g_effect_target.rtv, g_effect_target.rtv_srgb);
            g_composition_depth_override_view = 0;
            g_rendering_scene = false;

            GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
            const reshade::api::resource_view restore_view = generic_depth != nullptr
                ? generic_depth->selected_shader_resource
                : reshade::api::resource_view {};
            runtime->update_texture_bindings("DEPTH", restore_view, restore_view);

            SavedBlitState output_state;
            output_state.capture(native_context);
            native_context->OMSetDepthStencilState(nullptr, 0);
            const bool output_ok = g_blitter.draw(native_context,
                reinterpret_cast<ID3D11ShaderResourceView *>(g_effect_target.srv.handle),
                output_state.render_targets[0], target_desc.texture.width, target_desc.texture.height,
                false, true);
            output_state.restore(native_context);
            if (!output_ok)
            {
                report_scene_failure(g_blit_draw_failures, "endfield square scene batch output failed; native Present fallback");
                return;
            }

            g_skip_current_draw = true;
            g_fallback_rendered_this_frame = true;
            ++g_fallback_renders;
            ++g_scaled_effect_frames;
            ++g_composition_depth_effect_frames;
            EndfieldModule::ClearFallbackReason();
            return;
        }

        if (attempt_scaled_scene_consumer)
        {
            g_scene_attempted_this_frame = true;
            g_rendering_scene = true;
            const bool depth_ready = scaled_scene_use_composition_depth
                ? capture_endfield_composition_depth(runtime, cmd_list, scaled_scene_depth,
                    draw_state.rt_width, draw_state.rt_height,
                    index_count, instance_count, first_index, vertex_offset, first_instance,
                    scaled_scene_depth_draws, scaled_scene_depth_indices)
                : scaled_scene_depth != 0;

            bool use_scaled_depth_target = false;
            bool depth_input_ready = depth_ready;
            if (depth_ready && scaled_scene_depth_needs_flip)
            {
                const reshade::api::resource_desc depth_desc =
                    runtime->get_device()->get_resource_desc(scaled_scene_depth);
                if (depth_desc.type == reshade::api::resource_type::texture_2d &&
                    bind_flipped_depth_to_target(runtime, cmd_list, scaled_scene_depth,
                        depth_desc.texture.width, depth_desc.texture.height, g_scaled_depth_target))
                {
                    use_scaled_depth_target = true;
                    ++g_depth_flip_frames;
                }
                else
                {
                    depth_input_ready = false;
                    ++g_depth_flip_failures;
                }
            }

            bool rendered = false;
            if (depth_input_ready)
            {
                rendered = process_endfield_handoff(runtime, cmd_list,
                    scaled_scene_source, scaled_scene_target, scaled_scene_depth,
                    scaled_scene_depth_draws, scaled_scene_depth_indices,
                    scaled_scene_use_composition_depth, true,
                    true, index_count != 0, vertex_count, index_count == 0 ? first_index : 0,
                    index_count, first_index, vertex_offset, scaled_scene_source_slot,
                    scaled_scene_source_view,
                    use_scaled_depth_target ? g_scaled_depth_target.srv.handle : 0);
            }
            g_rendering_scene = false;

            if (rendered)
            {
                {
                    std::lock_guard<std::mutex> state_lock(g_state_mutex);
                    g_frame_processed_scene_sources.insert(scaled_scene_source.handle);
                }
                g_skip_current_draw = true;
                g_fallback_rendered_this_frame = true;
                ++g_fallback_renders;
                ++g_composition_depth_effect_frames;
                EndfieldModule::ClearFallbackReason();
            }
            else
            {
                ++g_composition_depth_failures;
                g_fallback_rendered_this_frame = true;
            }
            return;
        }
        if (attempt_composition_depth_capture)
        {
            g_scene_attempted_this_frame = true;
            g_rendering_scene = true;
            const bool depth_captured = capture_endfield_composition_depth(runtime, cmd_list, scene_depth,
                draw_state.rt_width, draw_state.rt_height,
                index_count, instance_count, first_index, vertex_offset, first_instance,
                composition_scene_depth_draws, composition_scene_depth_indices, composition_depth_replay_geometry);
            g_rendering_scene = false;

            if (depth_captured)
            {
                g_pending_composed_scene_effect = true;
                g_pending_composed_scene_target = { draw_state.rt };
                g_has_pending_scene_target = false;
                g_pending_scene_target = {};
                g_pending_scene_depth = {};
                g_pending_scene_effect_depth = {};
                g_pending_scene_depth_flip = false;
                g_pending_scene_direct_target = false;
                g_direct_scene_composite_seen = false;
            }
            else
            {
                ++g_composition_depth_failures;
                g_fallback_rendered_this_frame = true;
            }
            return;
        }

        if (attempt_scene_render)
        {
            g_scene_attempted_this_frame = true;

            if (endfield_mode && g_endfield_handoff_target != 0)
            {
                g_rendering_scene = true;
                const bool rendered = process_endfield_handoff(runtime, cmd_list, reshade::api::resource { scene_srv.resource }, g_endfield_handoff_target,
                    scene_depth,
                    g_last_scene_depth_draws.load(std::memory_order_relaxed),
                    g_last_scene_depth_indices.load(std::memory_order_relaxed));
                g_rendering_scene = false;
                g_endfield_handoff_target = {};

                if (rendered)
                {
                    g_fallback_rendered_this_frame = true;
                    g_skip_current_draw = true;
                    ++g_fallback_renders;
                    EndfieldModule::ClearFallbackReason();
                }
                return;
            }

            reshade::api::resource_view scene_rtv = {};
            reshade::api::resource_view scene_rtv_srgb = {};
            if (!get_scene_target_views(scene_srv, &scene_rtv, &scene_rtv_srgb))
            {
                g_rendering_scene = false;
                report_scene_failure(g_fallback_view_failures, "unity_lens scene target view creation failed; native Present fallback");
                return;
            }

            // The handoff target now contains the complete 3D image, but no UI
            // has been drawn into it yet. Process it immediately before the
            // first UI overlay draw.
            std::lock_guard<std::recursive_mutex> lifecycle_lock(g_runtime_lifecycle_mutex);
            g_rendering_scene = true;
            bool completed_scene_render = false;

            const reshade::api::resource scene_resource { scene_srv.resource };
            reshade::api::resource_view effect_rtv = scene_rtv;
            reshade::api::resource_view effect_rtv_srgb = scene_rtv_srgb;
            bool scaled_target = false;
            const reshade::api::resource_desc scene_desc = runtime->get_device()->get_resource_desc(scene_resource);
            const reshade::api::resource back_buffer = runtime->get_current_back_buffer();
            const reshade::api::resource_desc back_buffer_desc = runtime->get_device()->get_resource_desc(back_buffer);
            if (!endfield_mode && (scene_desc.texture.width != back_buffer_desc.texture.width || scene_desc.texture.height != back_buffer_desc.texture.height))
            {
                const reshade::api::resource_view source_view = get_source_target_view(runtime, cmd_list, scene_resource);
                if (source_view == 0)
                {
                    report_scene_failure(g_source_view_failures, "unity_lens source texture view creation failed; native Present fallback");
                }
                else if (!ensure_effect_target(runtime, back_buffer_desc.texture.width, back_buffer_desc.texture.height, back_buffer_desc.texture.format))
                {
                    report_scene_failure(g_effect_target_failures, "unity_lens effect target creation failed; native Present fallback");
                }
                else
                {
                    auto *const native_device = reinterpret_cast<ID3D11Device *>(runtime->get_device()->get_native());
                    auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
                    if (native_device == nullptr || native_context == nullptr || !g_blitter.initialize(native_device))
                    {
                        report_scene_failure(g_blitter_init_failures, "unity_lens blitter initialization failed; native Present fallback");
                    }
                    else if (g_blitter.draw(native_context, reinterpret_cast<ID3D11ShaderResourceView *>(source_view.handle),
                            reinterpret_cast<ID3D11RenderTargetView *>(g_effect_target.rtv.handle),
                            g_effect_target.width, g_effect_target.height))
                    {
                        effect_rtv = g_effect_target.rtv;
                        effect_rtv_srgb = g_effect_target.rtv_srgb;
                        scaled_target = true;
                    }
                    else
                    {
                        report_scene_failure(g_blit_draw_failures, "unity_lens scale draw failed; native Present fallback");
                    }
                }
                if (!scaled_target)
                {
                    ++g_blit_failures;
                    g_rendering_scene = false;
                    return;
                }
            }

            GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
            g_generic_depth_available.store(generic_depth != nullptr ? 1 : 0, std::memory_order_relaxed);

            g_last_scene_depth.store(scene_depth.handle, std::memory_order_relaxed);
            reshade::api::resource_view scene_depth_view = {};
            bool owns_scene_depth_view = false;
            if (scene_depth_flip && scene_depth != 0)
            {
                if (bind_flipped_depth(runtime, cmd_list, scene_depth, scene_desc.texture.width, scene_desc.texture.height))
                {
                    scene_depth_view = g_composition_depth_target.srv;
                    ++g_depth_flip_frames;
                }
                else
                {
                    ++g_depth_flip_failures;
                }
            }
            if (scene_depth_view == 0 && scene_depth != 0)
            {
                scene_depth_view = create_local_depth_view(runtime->get_device(), scene_depth);
                owns_scene_depth_view = scene_depth_view != 0;
            }

            g_composition_depth_override_view = scene_depth_view != 0 ? scene_depth_view.handle : 0;
            runtime->render_effects(cmd_list, effect_rtv, effect_rtv_srgb);
            g_composition_depth_override_view = 0;
            if (scene_depth_view != 0)
            {
                runtime->update_texture_bindings("DEPTH", {}, {});
                if (owns_scene_depth_view)
                    runtime->get_device()->destroy_resource_view(scene_depth_view);
                scene_depth_view = {};
                owns_scene_depth_view = false;
            }

            if (scaled_target)
            {
                auto *const native_context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
                if (!g_blitter.draw(native_context,
                    reinterpret_cast<ID3D11ShaderResourceView *>(g_effect_target.srv.handle),
                    reinterpret_cast<ID3D11RenderTargetView *>(scene_rtv_srgb.handle),
                    scene_desc.texture.width, scene_desc.texture.height))
                {
                    report_scene_failure(g_blit_failures, "unity_lens scaled result copy failed; native Present fallback");
                }
                else
                {
                    completed_scene_render = true;
                }
                ++g_scaled_effect_frames;
            }

            if (generic_depth != nullptr)
            {
                g_last_generic_depth_selected.store(generic_depth->selected_depth_stencil.handle, std::memory_order_relaxed);
                g_last_generic_depth_override.store(generic_depth->override_depth_stencil.handle, std::memory_order_relaxed);
                g_depth_override_matched.store(generic_depth->selected_depth_stencil == scene_depth ? 1 : 0, std::memory_order_relaxed);
                g_generic_depth_backup.store(generic_depth->using_backup_texture ? 1 : 0, std::memory_order_relaxed);
            }
            if (!scaled_target)
                completed_scene_render = true;
            g_rendering_scene = false;
            ++g_fallback_renders;
            if (completed_scene_render)
                EndfieldModule::ClearFallbackReason();
        }
    }
}
void EndfieldSceneStage::SetRuntime(reshade::api::effect_runtime *runtime)
{
    std::lock_guard<std::recursive_mutex> lifecycle_lock(g_runtime_lifecycle_mutex);
    g_ready.store(false, std::memory_order_release);
    g_generic_depth_view_handle.store(0, std::memory_order_release);
    g_generic_depth_view_valid.store(false, std::memory_order_release);
    g_composition_depth_override_view = 0;
    release_composition_depth_target();
    release_scaled_depth_target();
    release_endfield_early_depth_target();
    release_scene_target_views(g_runtime.load(std::memory_order_acquire));
    g_blitter.destroy();
    g_runtime.store(runtime, std::memory_order_release);
    const reshade::api::resource back_buffer = runtime != nullptr ? runtime->get_current_back_buffer() : reshade::api::resource {};
    g_back_buffer_handle.store(back_buffer.handle, std::memory_order_release);
    if (runtime != nullptr && runtime->get_device() != nullptr && back_buffer != 0)
    {
        const reshade::api::resource_desc desc = runtime->get_device()->get_resource_desc(back_buffer);
        g_back_buffer_width.store(desc.texture.width, std::memory_order_release);
        g_back_buffer_height.store(desc.texture.height, std::memory_order_release);
    }
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_current_rtv = {};
    g_current_rt = {};
    g_current_dsv = {};
    g_current_rt_count = 0;
    g_saw_depth_this_frame = false;
    g_fallback_rendered_this_frame = false;
    g_scene_attempted_this_frame = false;
    g_has_pending_scene_target = false;
    g_pending_scene_target = {};
    g_pending_scene_depth = {};
    g_pending_scene_effect_depth = {};
    g_pending_scene_depth_flip = false;
    g_endfield_handoff_seen_this_frame = false;
    g_endfield_second_handoff_seen_this_frame = false;
    g_endfield_two_stage_scene = false;
    g_endfield_first_handoff_target = {};
    g_endfield_first_handoff_depth = {};
    g_endfield_scene_copy_target = {};
    g_endfield_scene_copy_depth = 0;
    g_endfield_full_frame_bypass_armed.store(false, std::memory_order_release);
    g_endfield_full_frame_bypass_this_frame = false;
    g_endfield_full_frame_bypass_marker_seen = false;
    g_endfield_full_frame_bypass_release_frames = 0;
    g_trace_scene_copy_target.store(0, std::memory_order_release);
    g_trace_scene_copy_depth.store(0, std::memory_order_release);
    g_trace_scene_copy_pending.store(false, std::memory_order_release);
    g_trace_scene_copy_candidate_count.store(0, std::memory_order_release);
    g_trace_scene_copy_matched_mask.store(0, std::memory_order_release);
    for (uint32_t trace_index = 0; trace_index < TRACE_SCENE_COPY_SLOTS; ++trace_index)
    {
        g_trace_scene_copy_targets[trace_index].store(0, std::memory_order_release);
        g_trace_scene_copy_depths[trace_index].store(0, std::memory_order_release);
    }
    g_endfield_scene_pending = false;
    g_endfield_scene_processed = false;
    g_endfield_scene_target = {};
    g_endfield_scene_depth = {};
    g_endfield_early_scene_pending = false;
    g_endfield_early_scene_target = {};
    g_endfield_early_scene_draw_depth = {};
    g_endfield_early_scene_effect_depth = {};
    g_endfield_depth_clear_resource.store(0, std::memory_order_release);
    g_endfield_cached_target_resource.store(0, std::memory_order_release);
    g_endfield_cached_depth_resource.store(0, std::memory_order_release);
    g_endfield_view_cache_invalidated.store(false, std::memory_order_release);
    g_pending_scene_direct_target = false;
    g_direct_scene_composite_seen = false;
    g_endfield_handoff_target = {};
    g_pending_composed_scene_effect = false;
    g_pending_composed_scene_target = {};
    g_skip_current_draw = false;
    g_frame_depth_by_rt.clear();
    g_frame_depth_by_size.clear();
    g_frame_depth_srv_by_size.clear();
    g_frame_has_scene_geometry.store(false, std::memory_order_release);
    g_frame_has_offscreen_scene_target.store(false, std::memory_order_release);
    g_frame_has_non_handoff_scene_geometry.store(false, std::memory_order_release);
    g_skip_reshade_for_scene.store(false, std::memory_order_release);
    g_frame_depth_usage.clear();
    g_frame_processed_scene_sources.clear();
    g_frame_square_scene_sources.clear();
    g_frame_has_square_scene_source = false;
    g_square_scene_batch_active = false;
    g_square_scene_batch_finalized = false;
    g_square_scene_batch_expected = 0;
    g_square_scene_batch_processed = 0;
    g_pending_scene_depth_draws = 0;
    g_pending_scene_depth_indices = 0;
}

bool EndfieldSceneStage::ConsumeSkipDraw()
{
    const bool skip = g_skip_current_draw;
    g_skip_current_draw = false;
    return skip;
}
void EndfieldSceneStage::OnPresent()
{
    std::lock_guard<std::recursive_mutex> lifecycle_lock(g_runtime_lifecycle_mutex);
    {
        std::lock_guard<std::mutex> trace_lock(g_trace_mutex);
        g_trace_snapshot = g_frame_trace;
        g_frame_trace.clear();
        g_trace_snapshot_frame = g_trace_frame;
        ++g_trace_frame;
    }

    reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
    if (runtime != nullptr && g_composition_depth_override_view != 0)
    {
        GenericDepthData *const generic_depth = get_generic_depth_data(runtime);
        const reshade::api::resource_view restore_view = generic_depth != nullptr
            ? generic_depth->selected_shader_resource
            : reshade::api::resource_view {};
        runtime->update_texture_bindings("DEPTH", restore_view, restore_view);
        g_composition_depth_override_view = 0;
    }
    g_unity_mode.store(GetModuleHandleW(L"UnityPlayer.dll") != nullptr, std::memory_order_relaxed);
    if (runtime != nullptr)
    {
        const reshade::api::resource back_buffer = runtime->get_current_back_buffer();
        g_back_buffer_handle.store(back_buffer.handle, std::memory_order_release);
        if (runtime->get_device() != nullptr && back_buffer != 0)
        {
            const reshade::api::resource_desc desc = runtime->get_device()->get_resource_desc(back_buffer);
            g_back_buffer_width.store(desc.texture.width, std::memory_order_relaxed);
            g_back_buffer_height.store(desc.texture.height, std::memory_order_relaxed);
        }
        g_ready.store(true, std::memory_order_release);
    }

    bool attempted_scene_render = false;
    bool frame_has_scene_geometry = false;
    bool skip_reshade_for_scene = false;
    bool bypass_reshade_for_full_frame = false;

    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        attempted_scene_render = g_scene_attempted_this_frame;
        frame_has_scene_geometry = g_frame_has_scene_geometry.load(std::memory_order_acquire);
        g_frame_has_scene_geometry.store(false, std::memory_order_release);
        g_frame_has_offscreen_scene_target.store(false, std::memory_order_release);
        g_frame_has_non_handoff_scene_geometry.store(false, std::memory_order_release);
        skip_reshade_for_scene = g_skip_reshade_for_scene.exchange(false, std::memory_order_acq_rel);
        bypass_reshade_for_full_frame = g_endfield_full_frame_bypass_this_frame;
        const bool was_full_frame_bypass_armed =
            g_endfield_full_frame_bypass_armed.load(std::memory_order_acquire);
        if (g_endfield_full_frame_bypass_marker_seen)
        {
            g_endfield_full_frame_bypass_release_frames = 0;
        }
        else if (was_full_frame_bypass_armed &&
            g_endfield_full_frame_bypass_release_frames < ENDFIELD_FULL_FRAME_BYPASS_RELEASE_HOLD_FRAMES)
        {
            ++g_endfield_full_frame_bypass_release_frames;
        }
        const bool keep_full_frame_bypass_armed =
            g_endfield_full_frame_bypass_marker_seen ||
            (was_full_frame_bypass_armed &&
            g_endfield_full_frame_bypass_release_frames < ENDFIELD_FULL_FRAME_BYPASS_RELEASE_HOLD_FRAMES);
        g_endfield_full_frame_bypass_armed.store(keep_full_frame_bypass_armed, std::memory_order_release);
        if (!keep_full_frame_bypass_armed)
            g_endfield_full_frame_bypass_release_frames = 0;
        g_endfield_full_frame_bypass_this_frame = false;
        g_endfield_full_frame_bypass_marker_seen = false;
        g_endfield_two_stage_scene = g_endfield_second_handoff_seen_this_frame;
        g_endfield_handoff_seen_this_frame = false;
        g_endfield_second_handoff_seen_this_frame = false;
        g_endfield_first_handoff_target = {};
        g_endfield_first_handoff_depth = {};
        g_saw_depth_this_frame = false;
        g_fallback_rendered_this_frame = false;
        g_scene_attempted_this_frame = false;
        g_has_pending_scene_target = false;
        g_pending_scene_target = {};
        g_pending_scene_depth = {};
        g_pending_scene_effect_depth = {};
        g_pending_scene_depth_flip = false;
        g_pending_scene_direct_target = false;
        g_direct_scene_composite_seen = false;
        g_endfield_handoff_target = {};
        g_endfield_scene_copy_target = {};
        g_endfield_scene_copy_depth = 0;
        g_trace_scene_copy_target.store(0, std::memory_order_release);
        g_trace_scene_copy_depth.store(0, std::memory_order_release);
        g_trace_scene_copy_pending.store(false, std::memory_order_release);
        g_trace_scene_copy_candidate_count.store(0, std::memory_order_release);
        g_trace_scene_copy_matched_mask.store(0, std::memory_order_release);
        for (uint32_t trace_index = 0; trace_index < TRACE_SCENE_COPY_SLOTS; ++trace_index)
        {
            g_trace_scene_copy_targets[trace_index].store(0, std::memory_order_release);
            g_trace_scene_copy_depths[trace_index].store(0, std::memory_order_release);
        }
        g_endfield_scene_pending = false;
        g_endfield_scene_processed = false;
        g_endfield_scene_target = {};
        g_endfield_scene_depth = {};
        g_endfield_early_scene_pending = false;
        g_endfield_early_scene_target = {};
        g_endfield_early_scene_draw_depth = {};
        g_endfield_early_scene_effect_depth = {};
        g_endfield_depth_clear_resource.store(0, std::memory_order_release);
        g_endfield_cached_target_resource.store(0, std::memory_order_release);
        g_endfield_cached_depth_resource.store(0, std::memory_order_release);
        g_endfield_view_cache_invalidated.store(false, std::memory_order_release);
        g_pending_composed_scene_effect = false;
        g_pending_composed_scene_target = {};
        g_composition_depth_override_view = 0;
        g_skip_current_draw = false;
        g_frame_has_offscreen_scene_target.store(false, std::memory_order_release);
        g_frame_has_non_handoff_scene_geometry.store(false, std::memory_order_release);
        g_frame_depth_by_rt.clear();
        g_frame_depth_by_size.clear();
        g_frame_depth_srv_by_size.clear();
        g_frame_depth_usage.clear();
        g_frame_processed_scene_sources.clear();
        g_frame_square_scene_sources.clear();
        g_frame_has_square_scene_source = false;
        g_square_scene_batch_active = false;
        g_square_scene_batch_finalized = false;
        g_square_scene_batch_expected = 0;
        g_square_scene_batch_processed = 0;
        g_pending_scene_depth_draws = 0;
        g_pending_scene_depth_indices = 0;
    }

    if (!kEndfieldInjectionEnabled)
        return;

    if (!attempted_scene_render && bypass_reshade_for_full_frame)
    {
        if (runtime != nullptr && runtime->get_effects_state())
        {
            reshade::api::command_queue *const queue = runtime->get_command_queue();
            reshade::api::command_list *const command_list = queue != nullptr
                ? queue->get_immediate_command_list()
                : nullptr;
            if (command_list != nullptr)
            {
                // Consume this frame without binding a target so no ReShade pass
                // can write into the current UI screen.
                runtime->render_effects(command_list, {}, {});
                EndfieldModule::SetFallbackReason("endfield screen: ReShade skipped for full frame");
            }
            else
            {
                EndfieldModule::SetFallbackReason("endfield screen: ReShade bypass requested but no immediate command list");
            }
        }
        else
        {
            EndfieldModule::SetFallbackReason("endfield screen: ReShade skipped for full frame");
        }
    }
    else if (!attempted_scene_render && skip_reshade_for_scene)
    {
        if (runtime != nullptr && runtime->get_effects_state())
        {
            reshade::api::command_queue *const queue = runtime->get_command_queue();
            reshade::api::command_list *const command_list = queue != nullptr
                ? queue->get_immediate_command_list()
                : nullptr;
            if (command_list != nullptr)
            {
                // Consume ReShade's per-frame effects path without binding a
                // target. The game's four-source scene remains untouched.
                runtime->render_effects(command_list, {}, {});
                ++g_square_scene_skip_frames;
                EndfieldModule::ClearFallbackReason();
            }
            else
            {
                EndfieldModule::SetFallbackReason("square scene: ReShade skip requested but no immediate command list");
            }
        }
        else
        {
            EndfieldModule::SetFallbackReason("square scene: ReShade skipped");
        }
    }
    else if (!attempted_scene_render)
    {
        if (!frame_has_scene_geometry && runtime != nullptr && runtime->get_effects_state())
        {
            reshade::api::command_queue *const queue = runtime->get_command_queue();
            reshade::api::command_list *const command_list = queue != nullptr
                ? queue->get_immediate_command_list()
                : nullptr;
            if (command_list != nullptr)
            {
                // ReShade documents a zero target as rendering no pixels while
                // still consuming the effects path for this frame. Pure UI
                // frames use this to remain untouched.
                runtime->render_effects(command_list, {}, {});
                ++g_ui_only_guard_frames;
                EndfieldModule::ClearFallbackReason();
            }
            else
            {
                EndfieldModule::SetFallbackReason("unity_lens: UI-only frame but no immediate command list; native Present fallback");
            }
        }
        else if (frame_has_scene_geometry)
        {
            EndfieldModule::SetFallbackReason("unity_lens: scene geometry without a recognized boundary; native Present fallback");
        }
        else
        {
            EndfieldModule::SetFallbackReason("unity_lens: no scene boundary this frame; native Present fallback");
        }
    }
    const uint32_t early_failure_stage = g_endfield_early_failure_stage.load(std::memory_order_relaxed);
    if (bypass_reshade_for_full_frame)
        EndfieldModule::SetFallbackReason("endfield screen: ReShade skipped for full frame");
    else if (early_failure_stage != 0)
        EndfieldModule::SetFallbackReason(("endfield early stage " + std::to_string(early_failure_stage)).c_str());
}

void EndfieldSceneStage::OnClearDepthStencil(reshade::api::resource_view dsv)
{
    reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
    if (runtime == nullptr || runtime->get_device() == nullptr || dsv == 0)
        return;

    const reshade::api::resource resource = runtime->get_device()->get_resource_from_view(dsv);
    if (resource != 0)
        g_endfield_depth_clear_resource.store(resource.handle, std::memory_order_release);
}
void EndfieldSceneStage::OnDestroyResource(reshade::api::resource resource)
{
    g_endfield_destroy_events.fetch_add(1, std::memory_order_relaxed);
    const uint64_t handle = resource.handle;
    if (handle != 0 &&
        (handle == g_endfield_cached_target_resource.load(std::memory_order_acquire) ||
         handle == g_endfield_cached_depth_resource.load(std::memory_order_acquire)))
    {
        g_endfield_view_cache_invalidated.store(true, std::memory_order_release);
        g_endfield_cache_invalidations.fetch_add(1, std::memory_order_relaxed);
    }
}

void EndfieldSceneStage::OnDestroyResourceView(reshade::api::resource_view view)
{
    if (view == 0)
        return;
    g_endfield_destroy_events.fetch_add(1, std::memory_order_relaxed);
    if (view.handle == g_generic_depth_view_handle.load(std::memory_order_acquire))
        g_generic_depth_view_valid.store(false, std::memory_order_release);
    g_endfield_view_cache_invalidated.store(true, std::memory_order_release);
    g_endfield_cache_invalidations.fetch_add(1, std::memory_order_relaxed);
}
void EndfieldSceneStage::OnBindRenderTargets(reshade::api::command_list *cmd_list, uint32_t count, const reshade::api::resource_view *rtvs, reshade::api::resource_view dsv)
{
    ++g_bind_calls;
    if (!g_ready.load(std::memory_order_acquire))
        return;
    reshade::api::resource rt = (rtvs != nullptr && count != 0) ? reshade::api::resource { rtvs[0].handle } : reshade::api::resource {};
    reshade::api::resource dsv_resource = dsv != 0 ? reshade::api::resource { dsv.handle } : reshade::api::resource {};
    uint32_t dsv_width = 0;
    uint32_t dsv_height = 0;
    uint32_t dsv_format = 0;
    if (cmd_list != nullptr)
    {
        auto *context = reinterpret_cast<ID3D11DeviceContext *>(cmd_list->get_native());
        ID3D11RenderTargetView *native_rtv = nullptr;
        ID3D11DepthStencilView *native_dsv = nullptr;
        if (context != nullptr)
        {
            context->OMGetRenderTargets(1, &native_rtv, &native_dsv);
            if (native_rtv != nullptr)
            {
                ID3D11Resource *native_resource = nullptr;
                native_rtv->GetResource(&native_resource);
                if (native_resource != nullptr)
                {
                    rt = { reinterpret_cast<uint64_t>(native_resource) };
                    native_resource->Release();
                }
            }
            if (native_dsv != nullptr)
            {
                ID3D11Resource *native_resource = nullptr;
                native_dsv->GetResource(&native_resource);
                if (native_resource != nullptr)
                {
                    dsv_resource = { reinterpret_cast<uint64_t>(native_resource) };
                    get_texture_desc(native_resource, &dsv_width, &dsv_height, &dsv_format);
                    native_resource->Release();
                }
                native_dsv->Release();
            }
            if (native_rtv != nullptr)
                native_rtv->Release();
        }
    }

    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_current_rtv = (rtvs != nullptr && count != 0) ? rtvs[0] : reshade::api::resource_view {};
    g_current_rt = rt;
    g_current_dsv = dsv_resource;
    g_current_rt_count = count;
    if (dsv_resource != 0)
    {
        g_saw_depth_this_frame = true;
        ++g_depth_bind_calls;
        if (rt != 0)
            g_frame_depth_by_rt[rt.handle] = dsv_resource.handle;
        if (dsv_width != 0 && dsv_height != 0)
        {
            g_frame_depth_by_size[(static_cast<uint64_t>(dsv_width) << 32) | dsv_height] = dsv_resource.handle;
            DepthUsage &usage = g_frame_depth_usage[dsv_resource.handle];
            usage.width = dsv_width;
            usage.height = dsv_height;
        }
    }
    if (is_backbuffer(rt))
        ++g_backbuffer_bind_calls;
}

void EndfieldSceneStage::OnDraw(reshade::api::command_list *cmd_list, uint32_t vertex_count, uint32_t instance_count,
    uint32_t first_vertex, uint32_t instance_offset)
{
    if (instance_count != 1)
        return;
    evaluate_draw(cmd_list, vertex_count, 0, instance_count, first_vertex, 0, instance_offset);
}

void EndfieldSceneStage::OnDrawIndexed(reshade::api::command_list *cmd_list, uint32_t index_count, uint32_t instance_count,
    uint32_t first_index, int32_t vertex_offset, uint32_t instance_offset)
{
    if (instance_count != 1)
        return;
    evaluate_draw(cmd_list, 0, index_count, instance_count, first_index, vertex_offset, instance_offset);
}

void EndfieldSceneStage::OnEffectsReloaded(reshade::api::effect_runtime *runtime)
{
    uint32_t techniques = 0;
    uint32_t enabled = 0;
    if (runtime != nullptr)
    {
        runtime->enumerate_techniques(nullptr, [&](reshade::api::effect_runtime *effect_runtime, reshade::api::effect_technique technique) {
            ++techniques;
            if (effect_runtime->get_technique_state(technique))
                ++enabled;
        });
    }
    g_effect_techniques.store(techniques, std::memory_order_relaxed);
    g_enabled_techniques.store(enabled, std::memory_order_relaxed);
}

void EndfieldSceneStage::OnBeginEffects(reshade::api::effect_runtime *runtime)
{
    if (g_rendering_scene)
    {

        ++g_scene_effect_begin_calls;
        if (runtime != nullptr && g_composition_depth_override_view != 0)
        {
            ++g_composition_depth_effect_begins;
            const reshade::api::resource_view depth_view { g_composition_depth_override_view };
            runtime->update_texture_bindings("DEPTH", depth_view, depth_view);
        }
    }
    else
        ++g_present_effect_begin_calls;
}

EndfieldSceneStage::Stats EndfieldSceneStage::GetStats()
{
    std::lock_guard<std::mutex> lock(g_state_mutex);
    Stats stats {
        g_bind_calls.load(std::memory_order_relaxed),
        g_draw_calls.load(std::memory_order_relaxed),
        g_depth_bind_calls.load(std::memory_order_relaxed),
        g_backbuffer_bind_calls.load(std::memory_order_relaxed),
        g_candidate_draws.load(std::memory_order_relaxed),
        g_fallback_renders.load(std::memory_order_relaxed),
        g_fallback_view_failures.load(std::memory_order_relaxed),
        g_last_vertex_count,
        g_last_index_count,
        g_last_rt_count,
        g_last_rt,
        g_last_dsv,
        g_last_backbuffer,
        g_last_candidate,
        g_unity_mode.load(std::memory_order_relaxed),
        g_last_blend_enabled,
        g_last_srv,
        g_last_srv_width,
        g_last_srv_height,
        g_last_srv_format,
        g_last_rt_format,
        g_last_srv_count
    };
    for (uint32_t index = 0; index < MAX_SRVS; ++index)
        stats.last_srvs[index] = g_last_srvs[index];
    stats.effect_techniques = g_effect_techniques.load(std::memory_order_relaxed);
    stats.enabled_techniques = g_enabled_techniques.load(std::memory_order_relaxed);
    stats.last_scene_depth = g_last_scene_depth.load(std::memory_order_relaxed);
    stats.last_scene_depth_draws = g_last_scene_depth_draws.load(std::memory_order_relaxed);
    stats.last_scene_depth_indices = g_last_scene_depth_indices.load(std::memory_order_relaxed);
    stats.last_generic_depth_selected = g_last_generic_depth_selected.load(std::memory_order_relaxed);
    stats.last_generic_depth_override = g_last_generic_depth_override.load(std::memory_order_relaxed);
    stats.generic_depth_available = g_generic_depth_available.load(std::memory_order_relaxed);
    stats.depth_override_matched = g_depth_override_matched.load(std::memory_order_relaxed);
    stats.generic_depth_backup = g_generic_depth_backup.load(std::memory_order_relaxed);
    stats.scaled_effect_frames = g_scaled_effect_frames.load(std::memory_order_relaxed);
    stats.blit_failures = g_blit_failures.load(std::memory_order_relaxed);
    stats.source_view_failures = g_source_view_failures.load(std::memory_order_relaxed);
    stats.effect_target_failures = g_effect_target_failures.load(std::memory_order_relaxed);
    stats.blitter_init_failures = g_blitter_init_failures.load(std::memory_order_relaxed);
    stats.blit_draw_failures = g_blit_draw_failures.load(std::memory_order_relaxed);
    stats.depth_flip_frames = g_depth_flip_frames.load(std::memory_order_relaxed);
    stats.depth_flip_failures = g_depth_flip_failures.load(std::memory_order_relaxed);
    stats.scene_effect_begin_calls = g_scene_effect_begin_calls.load(std::memory_order_relaxed);
    stats.present_effect_begin_calls = g_present_effect_begin_calls.load(std::memory_order_relaxed);
    stats.ui_only_guard_frames = g_ui_only_guard_frames.load(std::memory_order_relaxed);
    stats.square_scene_skip_frames = g_square_scene_skip_frames.load(std::memory_order_relaxed);
    stats.composition_depth_captures = g_composition_depth_captures.load(std::memory_order_relaxed);
    stats.composition_depth_failures = g_composition_depth_failures.load(std::memory_order_relaxed);
    stats.composition_depth_effect_frames = g_composition_depth_effect_frames.load(std::memory_order_relaxed);
    stats.composition_depth_effect_begins = g_composition_depth_effect_begins.load(std::memory_order_relaxed);
    stats.composition_depth_source_resource = g_composition_depth_source_resource.load(std::memory_order_relaxed);
    stats.composition_depth_source_width = g_composition_depth_source_width.load(std::memory_order_relaxed);
    stats.composition_depth_source_height = g_composition_depth_source_height.load(std::memory_order_relaxed);
    stats.composition_depth_source_view_format = g_composition_depth_source_view_format.load(std::memory_order_relaxed);
    stats.composition_depth_target_width = g_composition_depth_target_width.load(std::memory_order_relaxed);
    stats.composition_depth_target_height = g_composition_depth_target_height.load(std::memory_order_relaxed);
    stats.depth_probe_identity_score = g_depth_probe_identity_score.load(std::memory_order_relaxed);
    stats.depth_probe_flip_score = g_depth_probe_flip_score.load(std::memory_order_relaxed);
    stats.depth_probe_status = g_depth_probe_status.load(std::memory_order_relaxed);
    stats.depth_probe_error = g_depth_probe_error.load(std::memory_order_relaxed);
    stats.selected_depth_format = g_selected_depth_format.load(std::memory_order_relaxed);
    stats.selected_depth_width = g_selected_depth_width.load(std::memory_order_relaxed);
    stats.selected_depth_height = g_selected_depth_height.load(std::memory_order_relaxed);
    stats.selected_depth_samples = g_selected_depth_samples.load(std::memory_order_relaxed);
    stats.target_depth_format = g_target_depth_format.load(std::memory_order_relaxed);
    stats.target_depth_width = g_target_depth_width.load(std::memory_order_relaxed);
    stats.target_depth_height = g_target_depth_height.load(std::memory_order_relaxed);
    stats.target_depth_samples = g_target_depth_samples.load(std::memory_order_relaxed);
    stats.selected_depth_nonclear = g_selected_depth_nonclear.load(std::memory_order_relaxed);
    stats.target_depth_nonclear = g_target_depth_nonclear.load(std::memory_order_relaxed);
    stats.probe_before_nonzero = g_probe_before_nonzero.load(std::memory_order_relaxed);
    stats.probe_before_checksum = g_probe_before_checksum.load(std::memory_order_relaxed);
    stats.probe_before_max = g_probe_before_max.load(std::memory_order_relaxed);
    stats.probe_after_nonzero = g_probe_after_nonzero.load(std::memory_order_relaxed);
    stats.probe_after_checksum = g_probe_after_checksum.load(std::memory_order_relaxed);
    stats.probe_after_max = g_probe_after_max.load(std::memory_order_relaxed);
    stats.endfield_candidate_frames = g_endfield_candidate_frames.load(std::memory_order_relaxed);
    stats.endfield_boundary_frames = g_endfield_boundary_frames.load(std::memory_order_relaxed);
    stats.endfield_scene_failures = g_endfield_scene_failures.load(std::memory_order_relaxed);
    stats.endfield_depth_clear_resource = g_endfield_depth_clear_resource.load(std::memory_order_relaxed);
    stats.endfield_scene_pending = g_endfield_scene_pending;
    stats.endfield_scene_processed = g_endfield_scene_processed;
    stats.endfield_view_resets = g_endfield_view_resets.load(std::memory_order_relaxed);
    stats.endfield_destroy_events = g_endfield_destroy_events.load(std::memory_order_relaxed);
    stats.endfield_cache_invalidations = g_endfield_cache_invalidations.load(std::memory_order_relaxed);
    stats.endfield_scene_color_copy_candidates = g_trace_scene_color_copy_candidates.load(std::memory_order_relaxed);
    stats.endfield_pre_ui_followup_hits = g_trace_pre_ui_followup_hits.load(std::memory_order_relaxed);
    return stats;
}

EndfieldSceneStage::TraceCapture EndfieldSceneStage::GetTrace()
{
    std::lock_guard<std::mutex> lock(g_trace_mutex);
    return { g_trace_snapshot_frame, g_trace_snapshot };
}
