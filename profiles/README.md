# 游戏渲染档案

每个游戏使用一个 JSON 档案。插件启动时读取当前游戏可执行文件名，并在以下目录查找档案：

`<ReShade Addons>\ShieldGameUI\profiles\*.json`

档案只在游戏启动时加载，修改后需要重启游戏。

## 格式

```json
{
  "schema_version": 1,
  "id": "unique_game_id",
  "display_name": "显示名称",
  "match": {
    "executables": ["Game.exe"]
  },
  "adapters": ["unity_lens_pre_ui"]
}
```

- `schema_version`：当前固定为 `1`。
- `id`：档案唯一标识，不同档案不能重复。
- `match.executables`：不区分大小写匹配当前进程的可执行文件名，不能包含目录。值为 `"*"` 时作为通用兜底档案，只在没有专用档案匹配当前进程时使用。
- `adapters`：该游戏启用的渲染适配器，至少一个。

## 设计原则

插件只寻找游戏完成 3D 场景、尚未合并 UI 的节点，并在该节点单独处理 3D 场景。不要用贴图格式、着色器参数或效果特例去修补渲染差异；先确认介入点和介入方式正确，再做效果验证。

“原样注入”不是把 ReShade 强制成最终 backbuffer 的格式：如果最终画面是格式 A、3D 合成前是格式 B，就直接使用 B 的真实 target/view/context，禁止把 A 强加给 B，禁止创建 typed/sRGB 视图、缩放目标、blit 或任何格式转换。


## 可用 Adapter

### `unity_lens_pre_ui`

- 适用于当前已适配的 Unity Lens 渲染路径。
- 在 3D 场景复制完成、第一笔 UI overlay 写入之前调用 ReShade `render_effects`。
- 当前蓝色星原档案使用此 adapter，同时覆盖游戏 DLSS 开启和关闭两种模式。



### `zzz_unity_pre_ui`

- 适用于绝区零 Unity 渲染路径。
- 识别 3D 场景复制到全尺寸 `R8G8B8A8_TYPELESS` UI 合成目标的 handoff draw。
- 在同目标、同深度的下一笔 blend UI draw 之前处理已经写入的 3D 场景。
- 当前用于绝区零测试服档案。

## 匹配规则

- 当前只覆盖 D3D11；D3D12、Vulkan 和 Streamline 接入不在通用档案的覆盖范围内。
- 同一可执行文件被多个专用档案匹配，或存在多个 `"*"` 通用档案时，插件保持停用并写入日志。
- JSON 无效、schema 版本不支持、adapter 未知或 profile id 重复时，插件保持停用并写入日志。
- 已匹配档案但当前帧没有场景边界或适配器执行失败时，该帧交给原生 Present；下一帧继续检测，命中后自动恢复。

## 新增游戏

1. 复制现有 JSON 并修改 `id`、`display_name` 和 `match.executables`。
2. 优先复用已有 adapter。
3. 只有现有 adapter 不适用于该游戏的渲染机制时，才新增 adapter 代码。
4. 将档案放入 `Addons\ShieldGameUI\profiles`，重启游戏并通过 `ui_scene_get_status` 检查 `profile` 字段。
