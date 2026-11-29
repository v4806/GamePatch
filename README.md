# 屏蔽游戏UI渲染-DLSS

这是一个 D3D11 ReShade 插件。它在游戏的 DLSS/NGX `EvaluateFeature` 返回后，将 ReShade 效果直接应用到 DLSS 的 3D 场景输出上，因此游戏随后合成的 UI 不会被 ReShade 效果处理。

## 工作方式

- Hook `_nvngx.dll` 或 `nvngx.dll` 中的 `NVSDK_NGX_D3D11_EvaluateFeature`。
- 只处理具有 `Color + Output + MotionVectors/Depth` 参数组合的 DLSS-SR 场景输出。
- 在 DLSS 输出资源上调用 ReShade `render_effects`。
- ReShade 的 per-frame guard 会阻止后续 Present 阶段再次处理已经合成 UI 的整帧画面。

不包含 Shader Hash、Shader Hunt、Toggle Group、REST 资源绑定或其他渲染拦截功能。

## 安装

将 Release 构建生成的 `屏蔽游戏UI渲染-DLSS.addon64` 放入 ReShade 的 `Addons` 目录。当前测试路径为：

`D:\ReShade Launcher\ReShade\Addons`

插件需要游戏开启 DLSS，并由 `_nvngx.dll` 执行 D3D11 DLSS-SR 评估。没有 DLSS 评估时，插件不会自行创建场景阶段。

## 构建

使用 Visual Studio 打开 `src/UiDlss.sln`，选择 `Release | x64` 构建。仓库内已携带构建所需的 ReShade 头文件、MinHook 和 nlohmann/json。

## MCP 调试

MCP 只保留一个只读状态工具 `ui_dlss_get_status`。ReShade 没有开启 MCP 时不会启动监听服务；插件主功能也不依赖 MCP。详见 [MCP.md](MCP.md)。
