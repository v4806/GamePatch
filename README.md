# 屏蔽UI污染

这是一个按游戏档案自动切换的 D3D11 ReShade 插件。它只在当前进程命中受支持的游戏档案时启用，并在 UI 合成前把 ReShade 效果应用到 3D 场景。

## 工作方式

- 启动时读取当前可执行文件名，并从 `Addons\ShieldGameUI-DLSS\profiles` 加载游戏档案。
- 档案只负责进程匹配和选择 adapter；真正的介入时机由 adapter 实现。
- `unity_lens_pre_ui`：在 Unity Lens 的 3D 场景 handoff 完成、第一笔 UI overlay 写入之前执行效果。 / `zzz_unity_pre_ui`：识别绝区零的 3D 到 UI 合成目标 handoff，在第一笔 blend UI 前处理 3D 场景。
- `dlss_ngx_pre_ui`：在非 Unity 游戏的 D3D11 NGX `EvaluateFeature` 成功返回后处理 DLSS 输出。
- pre-UI 场景实际渲染成功后，ReShade 的每帧保护会阻止 Present 阶段再次处理已经合成 UI 的画面。
- 当前帧没有场景边界或 adapter 执行失败时，不主动屏蔽 Present；该帧交给原生 ReShade 处理，后续命中后自动恢复 3D 独立效果。

未匹配档案的游戏保持原生 ReShade 行为，不会安装 NGX Hook，也不会拦截 bind/draw。

## 游戏档案

当前提供蓝色星原和绝区零测试服档案：

`profiles/azur_promilia.json`、`profiles/zenless_zone_zero_beta.json`

档案格式、可用 adapter 和新增游戏步骤见 [profiles/README.md](profiles/README.md)。

## 安装

将 Release 构建生成的 `屏蔽UI污染.addon64` 放入 ReShade 的 `Addons` 目录，并将 `profiles` 目录复制为：

```text
D:\ReShade Launcher\ReShade\Addons\ShieldGameUI-DLSS\profiles
```

当前测试路径：

```text
D:\ReShade Launcher\ReShade\Addons\屏蔽UI污染.addon64
D:\ReShade Launcher\ReShade\Addons\ShieldGameUI-DLSS\profiles\azur_promilia.json
```

修改档案后需要重启游戏。缺少档案或档案无效时，插件会保持停用并写入 ReShade 日志。

蓝色星原当前需要以下深度方向设置：

```ini
PreprocessorDefinitions=RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN=0
```

## 构建

使用 Visual Studio 打开 `src/UiDlss.sln`，选择 `Release | x64` 构建。仓库内已携带构建所需的 ReShade 头文件、MinHook 和 nlohmann/json。

## MCP 调试

MCP 只提供只读状态和最近一帧追踪工具。ReShade 没有开启 MCP 时不会启动监听服务，插件主功能也不依赖 MCP。详见 [MCP.md](MCP.md)。