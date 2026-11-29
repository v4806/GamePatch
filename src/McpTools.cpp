#include "McpTools.h"

#include "DlssStage.h"
#include "McpApi.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <string>

using json = nlohmann::ordered_json;

namespace
{
    constexpr const char *TOOL_NAME = "ui_dlss_get_status";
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
        return json {
            { "plugin", "屏蔽游戏UI渲染-DLSS" },
            { "stage", "DLSS_PRE_UI" },
            { "hooked", DlssStage::IsHooked() },
            { "render_count", stats.render_calls },
            { "evaluate_calls", stats.evaluate_calls },
            { "output_present", stats.output_present },
            { "key_shape_matches", stats.key_shape_matches },
            { "size_matches", stats.size_matches },
            { "dimension_mismatches", stats.dimension_mismatches },
            { "view_failures", stats.view_failures },
            { "output_width", stats.output_width },
            { "output_height", stats.output_height },
            { "back_buffer_width", stats.back_buffer_width },
            { "back_buffer_height", stats.back_buffer_height }
        };
    }

    bool tool_callback(const char *, void *, char *result_json, size_t *result_size)
    {
        return write_result(status(), result_json, result_size);
    }
}

bool McpTools::Register(HMODULE module)
{
    const McpToolDesc tool {
        TOOL_NAME,
        "Read DLSS scene-stage status and counters for the pre-UI rendering path.",
        STATUS_SCHEMA,
        nullptr
    };
    return McpApi::register_tool(module, tool, tool_callback);
}

void McpTools::Unregister(HMODULE module)
{
    McpApi::unregister_tools(module);
}
