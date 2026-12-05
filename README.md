# 屏蔽UI污染

这是一个按游戏档案自动切换的 D3D11 ReShade 插件。它只在当前进程命中受支持的游戏档案时启用，并在 UI 合成前把 ReShade 效果应用到 3D 场景。

当前支持游戏：绝区零、蓝色星原

## 核心思路

这个插件的核心不是适配 ReShade 着色器，也不是围绕贴图格式或效果参数做特例。核心是找到每个游戏完成 3D 场景、但还没有合并 UI 的节点，在这个节点单独对 3D 场景执行 ReShade。

只要 3D→UI 分离点和介入方式正确，ReShade 就会在正常的场景渲染上下文中工作，不需要通过改着色器、改效果参数或针对某种贴图格式修补画面差异。

这里的“原样”不是强制使用最终 backbuffer 的格式。如果最终画面是格式 A、3D 合成前是格式 B，就必须直接使用 B 的真实 target/view/context；禁止把 A 强加给 B，也禁止创建 A↔B 的 typed/sRGB 视图、缩放目标、blit 或任何格式转换。



## 工作方式

- 启动时读取当前可执行文件名，并直接匹配编译进插件的内置游戏档案。
- 先定位游戏的 3D→UI 分离点（或 UI 合并前的最后场景节点），再在该节点把 ReShade 应用到 3D 场景。
- `unity_lens_pre_ui`：在 Unity Lens 的 3D 场景 handoff 完成、第一笔 UI overlay 写入之前执行效果。 / `zzz_unity_pre_ui`：识别绝区零的 3D 到 UI 合成目标 handoff，在第一笔 blend UI 前处理 3D 场景。
- pre-UI 场景实际渲染成功后，ReShade 的每帧保护会阻止 Present 阶段再次处理已经合成 UI 的画面。
- 当前帧没有场景边界或 adapter 执行失败时，不主动屏蔽 Present；该帧交给原生 ReShade 处理，后续命中后自动恢复 3D 独立效果。


## 内置游戏档案

当前档案直接编译在 `src/GameProfile.cpp` 中：

- `AzurPromilia.exe` → `azur_promilia` / `unity_lens_pre_ui`
- `ZenlessZoneZeroBeta.exe`、`ZenlessZoneZero.exe` → `zenless_zone_zero_beta` / `zzz_unity_pre_ui`

新增游戏或可执行文件名时需要修改该文件并重新编译。插件运行时不再读取外部 JSON 档案。

## 安装

将 Release 构建生成的 `屏蔽UI污染.addon64` 放入 ReShade 的 `Addons` 目录即可，不需要安装 `profiles` 目录或其他插件配置文件。

## 构建

使用 Visual Studio 打开 `src/UiDlss.sln`，选择 `Release | x64` 构建。仓库内已携带构建所需的 ReShade 头文件、MinHook 和 nlohmann/json。

## MCP 调试

MCP 只提供只读状态和最近一帧追踪工具。ReShade 没有开启 MCP 时不会启动监听服务，插件主功能也不依赖 MCP。详见 [MCP.md](MCP.md)。
