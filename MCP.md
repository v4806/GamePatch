# MCP 调试接口

插件的 MCP 支持是可选的，只用于调试 DLSS 场景阶段。

ReShade 未开启 MCP 时，插件只是登记一个工具定义，不会启动 HTTP 监听器，也不会影响 ReShade 效果渲染。开启 ReShade 的 MCP 后，端点仍为：

`http://127.0.0.1:19881/mcp`

插件只提供一个工具：

## `ui_dlss_get_status`

读取当前 DLSS 场景阶段状态：

- `hooked`：是否已 hook NGX evaluate
- `render_count`：成功执行场景阶段 ReShade 渲染的次数
- `evaluate_calls`：观察到的 NGX evaluate 次数
- `output_present`：读取到 `Output` 的次数
- `key_shape_matches`：匹配 DLSS-SR 参数组合的次数
- `size_matches`：输出尺寸与 backbuffer 一致的次数
- `dimension_mismatches`：尺寸不匹配次数
- `view_failures`：创建 ReShade RTV 失败次数
- `output_width` / `output_height`：最近一次 DLSS 输出尺寸
- `back_buffer_width` / `back_buffer_height`：最近一次 ReShade backbuffer 尺寸

ReShade 自带的 `reshade_*` 核心工具仍由 ReShade 本身提供，不属于本插件。
