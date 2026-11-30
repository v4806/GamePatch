#pragma once

#include <reshade.hpp>
#include <cstdint>

namespace DlssStage
{
    struct Stats
    {
        uint64_t evaluate_calls = 0;
        uint64_t output_present = 0;
        uint64_t key_shape_matches = 0;
        uint64_t size_matches = 0;
        uint64_t dimension_mismatches = 0;
        uint64_t view_failures = 0;
        uint64_t render_calls = 0;
        uint64_t last_output_resource = 0;
        uint32_t output_width = 0;
        uint32_t output_height = 0;
        uint32_t back_buffer_width = 0;
        uint32_t back_buffer_height = 0;
    };

    void SetRuntime(reshade::api::effect_runtime *runtime);
    void BeginFrame();
    void TryInstall();
    void Shutdown();
    bool IsHooked();
    uint64_t RenderCount();
    Stats GetStats();
}
