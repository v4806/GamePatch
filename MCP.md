# MCP 调试接口

插件的 MCP 支持是可选的，只用于读取游戏档案和渲染阶段状态。ReShade 未开启 MCP 时，插件不会启动 HTTP 监听器，也不会影响主渲染功能。

端点仍为：

`http://127.0.0.1:19881/mcp`

## `ui_scene_get_status`

读取当前进程匹配的档案、adapter 和渲染计数。

关键字段：

- `profile.initialized`：档案系统是否完成初始化。
- `profile.active`：当前进程是否命中有效档案。
- `profile.executable`：当前游戏可执行文件名。
- `profile.id` / `display_name` / `path`：命中的档案信息。
- `profile.adapters`：启用的 adapter。
- `profile.selection_error`：无匹配、JSON 错误、重复档案或未知 adapter 等停用原因。
- `profile.last_fallback_reason`：最近一次没有走 pre-UI 场景阶段、交给原生 Present 的原因。
- `render_count`：DLSS adapter 成功执行场景渲染的次数。
- `evaluate_calls` / `output_present` / `key_shape_matches`：NGX 观测数据。
- `scene_effect_begin_calls`：Unity Lens adapter 在 pre-UI 阶段实际开始渲染效果的次数。
- `present_effect_begin_calls`：效果在原生 Present 阶段开始渲染的次数。
- `scaled_effect_frames`：经过尺寸缩放路径并执行效果渲染的次数。
- `blit_failures` / `source_view_failures` / `effect_target_failures` 等：缩放路径故障计数。

## `ui_scene_get_trace`

返回最近一帧完整的 draw 顺序、渲染目标、深度、SRV、尺寸、格式和 blend/depth 状态，用于给新游戏建立专用 adapter。