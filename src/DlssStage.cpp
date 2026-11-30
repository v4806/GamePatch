#include "DlssStage.h"

#include "GameProfile.h"

#include <Windows.h>
#include <d3d11.h>
#include <MinHook.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

struct ID3D12Resource;

namespace
{
    using NgxResult = int;
    using NgxHandle = void;
    using NgxProgressCallback = void *;

    bool ngx_succeeded(NgxResult result)
    {
        return (static_cast<unsigned int>(result) & 0xFFF00000u) == 0u;
    }

    // ABI-compatible subset of NVSDK_NGX_Parameter. The D3D11 overloads are
    // intentionally kept in the same order as the NVIDIA NGX header.
    struct NgxParameter
    {
        virtual void Set(const char *, unsigned long long) = 0;
        virtual void Set(const char *, float) = 0;
        virtual void Set(const char *, double) = 0;
        virtual void Set(const char *, unsigned int) = 0;
        virtual void Set(const char *, int) = 0;
        virtual void Set(const char *, ID3D11Resource *) = 0;
        virtual void Set(const char *, ID3D12Resource *) = 0;
        virtual void Set(const char *, void *) = 0;

        virtual NgxResult Get(const char *, unsigned long long *) const = 0;
        virtual NgxResult Get(const char *, float *) const = 0;
        virtual NgxResult Get(const char *, double *) const = 0;
        virtual NgxResult Get(const char *, unsigned int *) const = 0;
        virtual NgxResult Get(const char *, int *) const = 0;
        virtual NgxResult Get(const char *, ID3D11Resource **) const = 0;
        virtual NgxResult Get(const char *, ID3D12Resource **) const = 0;
        virtual NgxResult Get(const char *, void **) const = 0;
        virtual void Reset() = 0;
    };

    using EvaluateFeature = NgxResult(__stdcall *)(ID3D11DeviceContext *, const NgxHandle *, const NgxParameter *, NgxProgressCallback);

    std::mutex g_mutex;
    std::atomic<reshade::api::effect_runtime *> g_runtime { nullptr };
    EvaluateFeature g_original = nullptr;
    EvaluateFeature g_original_c = nullptr;
    HMODULE g_hooked_module = nullptr;
    void *g_hooked_target = nullptr;
    void *g_hooked_target_c = nullptr;
    bool g_hooks_ready = false;
    thread_local bool g_in_evaluate = false;
    std::atomic<uint64_t> g_evaluate_calls { 0 };
    std::atomic<uint64_t> g_output_present { 0 };
    std::atomic<uint64_t> g_key_shape_matches { 0 };
    std::atomic<uint64_t> g_size_matches { 0 };
    std::atomic<uint64_t> g_dimension_mismatches { 0 };
    std::atomic<uint64_t> g_view_failures { 0 };
    std::atomic<uint64_t> g_render_count { 0 };
    std::atomic<uint64_t> g_last_output_resource { 0 };
    std::atomic<uint32_t> g_last_output_width { 0 };
    std::atomic<uint32_t> g_last_output_height { 0 };
    std::atomic<uint32_t> g_last_back_buffer_width { 0 };
    std::atomic<uint32_t> g_last_back_buffer_height { 0 };

    std::mutex g_view_mutex;
    std::unordered_map<uint64_t, reshade::api::resource_view> g_rtvs;

    reshade::api::resource_view get_rtv(reshade::api::resource resource)
    {
        reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
        if (resource == 0 || runtime == nullptr)
            return {};

        reshade::api::device *device = runtime->get_device();
        if (device == nullptr || device->get_api() != reshade::api::device_api::d3d11)
            return {};

        std::lock_guard<std::mutex> lock(g_view_mutex);
        const auto existing = g_rtvs.find(resource.handle);
        if (existing != g_rtvs.end())
            return existing->second;

        const reshade::api::resource_desc desc = device->get_resource_desc(resource);
        const reshade::api::format format = reshade::api::format_to_default_typed(desc.texture.format);
        reshade::api::resource_view view = {};
        if (!device->create_resource_view(resource, reshade::api::resource_usage::render_target, reshade::api::resource_view_desc(format), &view))
            return {};

        g_rtvs.emplace(resource.handle, view);
        return view;
    }

    bool render_scene_output(ID3D11Resource *output)
    {
        reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
        if (output == nullptr || runtime == nullptr)
            return false;

        const reshade::api::resource resource = { reinterpret_cast<uint64_t>(output) };
        const reshade::api::resource_view rtv = get_rtv(resource);
        if (rtv == 0)
            return false;

        reshade::api::command_queue *command_queue = runtime->get_command_queue();
        if (command_queue == nullptr)
            return false;
        reshade::api::command_list *command_list = command_queue->get_immediate_command_list();
        if (command_list == nullptr)
            return false;

        // render_effects has a per-frame guard. This call makes the later
        // Present pass a no-op, so UI added after DLSS never gets the effect.
        runtime->render_effects(command_list, rtv, rtv);
        ++g_render_count;
        return true;
    }

    ID3D11Resource *read_resource(const NgxParameter *parameters, const char *name)
    {
        if (parameters == nullptr)
            return nullptr;

        ID3D11Resource *resource = nullptr;
        if (ngx_succeeded(parameters->Get(name, &resource)) && resource != nullptr)
            return resource;

        void *pointer = nullptr;
        if (ngx_succeeded(parameters->Get(name, &pointer)))
            return static_cast<ID3D11Resource *>(pointer);

        return nullptr;
    }

    void process_evaluate(const NgxParameter *parameters)
    {
        if (parameters == nullptr)
            return;

        // Uplift adopts a D3D11 DLSS-SR feature not seen at create time by
        // this key shape: Color + Output plus motion vectors or depth.
        // Frame generation and unrelated NGX evaluates do not match it.
        ID3D11Resource *color = read_resource(parameters, "Color");
        ID3D11Resource *output = read_resource(parameters, "Output");
        ID3D11Resource *motion_vectors = read_resource(parameters, "MotionVectors");
        ID3D11Resource *depth = read_resource(parameters, "Depth");
        if (output != nullptr)
            ++g_output_present;
        g_last_output_resource.store(reinterpret_cast<uint64_t>(output), std::memory_order_relaxed);
        if (color == nullptr || output == nullptr || (motion_vectors == nullptr && depth == nullptr))
            return;
        ++g_key_shape_matches;

        reshade::api::effect_runtime *runtime = g_runtime.load(std::memory_order_acquire);
        if (runtime == nullptr || runtime->get_device() == nullptr)
            return;

        const reshade::api::device *device = runtime->get_device();
        const reshade::api::resource back_buffer = runtime->get_current_back_buffer();
        if (back_buffer == 0)
            return;
        const auto output_desc = device->get_resource_desc({ reinterpret_cast<uint64_t>(output) });
        const auto back_buffer_desc = device->get_resource_desc(back_buffer);
        g_last_output_width.store(output_desc.texture.width, std::memory_order_relaxed);
        g_last_output_height.store(output_desc.texture.height, std::memory_order_relaxed);
        g_last_back_buffer_width.store(back_buffer_desc.texture.width, std::memory_order_relaxed);
        g_last_back_buffer_height.store(back_buffer_desc.texture.height, std::memory_order_relaxed);
        if (output_desc.texture.width != back_buffer_desc.texture.width ||
            output_desc.texture.height != back_buffer_desc.texture.height)
        {
            ++g_dimension_mismatches;
            return;
        }
        ++g_size_matches;

        // Unity Lens exposes a later, verifiable pre-UI composite. Defer the
        // effect there instead of consuming ReShade's frame guard on an NGX
        // output that may still be overwritten by later scene passes.
        if (GetModuleHandleW(L"UnityPlayer.dll") != nullptr)
            return;

        if (!render_scene_output(output))
        {
            const uint64_t count = g_view_failures.fetch_add(1, std::memory_order_relaxed) + 1;
            GameProfile::SetFallbackReason("dlss_ngx scene output view/render failed; native Present fallback");
            if (count == 1 || count % 300 == 0)
            {
                const std::string message = "[DLSS Stage] scene output view/render failed; native Present fallback (count=" + std::to_string(count) + ")";
                reshade::log_message(reshade::log_level::warning, message.c_str());
            }
        }
        else
        {
            GameProfile::ClearFallbackReason();
        }
    }

    NgxResult __stdcall evaluate_detour(ID3D11DeviceContext *context, const NgxHandle *handle, const NgxParameter *parameters, NgxProgressCallback callback)
    {
        if (g_original == nullptr)
            return -1;

        if (g_in_evaluate)
            return g_original(context, handle, parameters, callback);

        ++g_evaluate_calls;
        g_in_evaluate = true;
        const NgxResult result = g_original(context, handle, parameters, callback);
        g_in_evaluate = false;

        if (ngx_succeeded(result))
            process_evaluate(parameters);

        return result;
    }

    NgxResult __stdcall evaluate_c_detour(ID3D11DeviceContext *context, const NgxHandle *handle, const NgxParameter *parameters, NgxProgressCallback callback)
    {
        if (g_original_c == nullptr)
            return -1;

        if (g_in_evaluate)
            return g_original_c(context, handle, parameters, callback);

        ++g_evaluate_calls;
        g_in_evaluate = true;
        const NgxResult result = g_original_c(context, handle, parameters, callback);
        g_in_evaluate = false;

        if (ngx_succeeded(result))
            process_evaluate(parameters);

        return result;
    }

    bool hook_evaluate(HMODULE module, const char *module_name)
    {
        void *target = reinterpret_cast<void *>(GetProcAddress(module, "NVSDK_NGX_D3D11_EvaluateFeature"));
        void *target_c = reinterpret_cast<void *>(GetProcAddress(module, "NVSDK_NGX_D3D11_EvaluateFeature_C"));
        if (target == nullptr && target_c == nullptr)
            return false;

        const MH_STATUS init_status = MH_Initialize();
        if (init_status != MH_OK && init_status != MH_ERROR_ALREADY_INITIALIZED)
        {
            reshade::log_message(reshade::log_level::error, "[DLSS Stage] MinHook initialization failed.");
            return false;
        }

        void *targets[2] = { target, target_c };
        void *detours[2] = { reinterpret_cast<void *>(&evaluate_detour), reinterpret_cast<void *>(&evaluate_c_detour) };
        void **originals[2] = { reinterpret_cast<void **>(&g_original), reinterpret_cast<void **>(&g_original_c) };
        void *created[2] = { nullptr, nullptr };

        for (size_t index = 0; index < 2; ++index)
        {
            if (targets[index] == nullptr)
                continue;
            if (MH_CreateHook(targets[index], detours[index], originals[index]) != MH_OK)
            {
                for (void *hooked : created)
                {
                    if (hooked != nullptr)
                    {
                        MH_DisableHook(hooked);
                        MH_RemoveHook(hooked);
                    }
                }
                g_original = nullptr;
                g_original_c = nullptr;
                return false;
            }
            created[index] = targets[index];
            if (MH_EnableHook(targets[index]) != MH_OK)
            {
                for (void *hooked : created)
                {
                    if (hooked != nullptr)
                    {
                        MH_DisableHook(hooked);
                        MH_RemoveHook(hooked);
                    }
                }
                g_original = nullptr;
                g_original_c = nullptr;
                return false;
            }
        }

        g_hooked_module = module;
        g_hooked_target = created[0];
        g_hooked_target_c = created[1];
        reshade::log_message(reshade::log_level::info,
            (std::string("[DLSS Stage] Hooked ") + module_name +
                " NVSDK_NGX_D3D11_EvaluateFeature; ReShade effects run on the DLSS scene output before UI.").c_str());
        return true;
    }
}

void DlssStage::SetRuntime(reshade::api::effect_runtime *runtime)
{
    g_runtime.store(runtime, std::memory_order_release);
}

void DlssStage::BeginFrame()
{
    g_last_output_resource.store(0, std::memory_order_relaxed);
}

void DlssStage::TryInstall()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_hooks_ready)
        return;

    // Uplift hooks the NGX core under these names. nvngx_dlssnr.dll is the
    // feature runtime, not the module that owns the D3D11 NGX entry points.
    const char *module_names[] = { "_nvngx.dll", "nvngx.dll" };
    for (const char *module_name : module_names)
    {
        const HMODULE module = GetModuleHandleA(module_name);
        if (module == nullptr)
            continue;
        if (hook_evaluate(module, module_name))
        {
            g_hooks_ready = true;
            return;
        }
    }
}

void DlssStage::Shutdown()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_hooked_target != nullptr)
        MH_DisableHook(g_hooked_target);
    if (g_hooked_target_c != nullptr)
        MH_DisableHook(g_hooked_target_c);
    if (g_hooked_target != nullptr)
        MH_RemoveHook(g_hooked_target);
    if (g_hooked_target_c != nullptr)
        MH_RemoveHook(g_hooked_target_c);
    g_hooks_ready = false;
    g_original = nullptr;
    g_original_c = nullptr;
    g_hooked_module = nullptr;
    g_hooked_target = nullptr;
    g_hooked_target_c = nullptr;
    g_runtime.store(nullptr, std::memory_order_release);
}

bool DlssStage::IsHooked()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_hooks_ready;
}

uint64_t DlssStage::RenderCount()
{
    return g_render_count.load(std::memory_order_acquire);
}

DlssStage::Stats DlssStage::GetStats()
{
    return {
        g_evaluate_calls.load(std::memory_order_relaxed),
        g_output_present.load(std::memory_order_relaxed),
        g_key_shape_matches.load(std::memory_order_relaxed),
        g_size_matches.load(std::memory_order_relaxed),
        g_dimension_mismatches.load(std::memory_order_relaxed),
        g_view_failures.load(std::memory_order_relaxed),
        g_render_count.load(std::memory_order_relaxed),
        g_last_output_resource.load(std::memory_order_relaxed),
        g_last_output_width.load(std::memory_order_relaxed),
        g_last_output_height.load(std::memory_order_relaxed),
        g_last_back_buffer_width.load(std::memory_order_relaxed),
        g_last_back_buffer_height.load(std::memory_order_relaxed),
    };
}
