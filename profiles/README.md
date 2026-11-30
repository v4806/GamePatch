# 游戏渲染档案

每个游戏使用一个 JSON 档案。插件启动时读取当前游戏可执行文件名，并在以下目录查找档案：

`<ReShade Addons>\ShieldGameUI-DLSS\profiles\*.json`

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
- `match.executables`：不区分大小写匹配当前进程的可执行文件名，不能包含目录。
- `adapters`：该游戏启用的渲染适配器，至少一个。

## 可用 Adapter

### `unity_lens_pre_ui`

- 适用于当前已适配的 Unity Lens 渲染路径。
- 在 3D 场景复制完成、第一笔 UI overlay 写入之前调用 ReShade `render_effects`。
- 当前蓝色星原档案使用此 adapter，同时覆盖游戏 DLSS 开启和关闭两种模式。

### `dlss_ngx_pre_ui`

- 在非 Unity 游戏的 D3D11 NGX `EvaluateFeature` 成功返回后处理 DLSS 输出。
- 需要游戏实际调用 `NVSDK_NGX_D3D11_EvaluateFeature`。

### `zzz_unity_pre_ui`

- 适用于绝区零 Unity 渲染路径。
- 识别 3D 场景复制到全尺寸 `R8G8B8A8_TYPELESS` UI 合成目标的 handoff draw。
- 在同目标、同深度的下一笔 blend UI draw 之前处理已经写入的 3D 场景。
- 当前用于绝区零测试服档案。

## 匹配规则

- 没有匹配档案时，插件不注册任何渲染拦截，ReShade 按原生 Present 路径工作。
- 同一可执行文件被多个档案匹配时，插件保持停用并写入日志。
- JSON 无效、schema 版本不支持、adapter 未知或 profile id 重复时，插件保持停用并写入日志。
- 已匹配档案但当前帧没有场景边界或适配器执行失败时，该帧交给原生 Present；下一帧继续检测，命中后自动恢复。

## 新增游戏

1. 复制现有 JSON 并修改 `id`、`display_name` 和 `match.executables`。
2. 优先复用已有 adapter。
3. 只有现有 adapter 不适用于该游戏的渲染机制时，才新增 adapter 代码。
4. 将档案放入 `Addons\ShieldGameUI-DLSS\profiles`，重启游戏并通过 `ui_scene_get_status` 检查 `profile` 字段。