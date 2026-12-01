# 屏蔽UI污染

这是一个按游戏档案自动切换的 D3D11 ReShade 插件。它只在当前进程命中受支持的游戏档案时启用，并在 UI 合成前把 ReShade 效果应用到 3D 场景。
当前支持游戏：绝区零、蓝色星原

## 核心思路

这个插件的核心不是适配 ReShade 着色器，也不是围绕贴图格式或效果参数做特例。核心是找到每个游戏完成 3D 场景、但还没有合并 UI 的节点，在这个节点单独对 3D 场景执行 ReShade。

只要 3D→UI 分离点和介入方式正确，ReShade 就会在正常的场景渲染上下文中工作，不需要通过改着色器、改效果参数或针对某种贴图格式修补画面差异。

这里的“原样”不是强制使用最终 backbuffer 的格式。如果最终画面是格式 A、3D 合成前是格式 B，就必须直接使用 B 的真实 target/view/context；禁止把 A 强加给 B，也禁止创建 A↔B 的 typed/sRGB 视图、缩放目标、blit 或任何格式转换。

## 禁止事项（硬性）

- 禁止修改或替换 ReShade shader、preset、uniform、效果参数来修补画面。
- 禁止把未验证的中间离屏目标、目标复制链、格式相同/不同、blend 状态或索引量等单帧启发式，直接当成通用 3D→UI 边界并部署。
- 只允许在帧数据明确证明“3D 场景已完成、UI 尚未写入”的节点执行效果；无法证明时先保持原行为并继续取证，不能试错式发布。
- 一旦改动改变了 ReShade 的渲染效果，而不是只改善 UI 处理范围，立即回退。

## 工作方式

- 启动时读取当前可执行文件名，并从 `Addons\ShieldGameUI\profiles` 加载游戏档案。
- 先定位游戏的 3D→UI 分离点（或 UI 合并前的最后场景节点），再在该节点把 ReShade 应用到 3D 场景。
- `unity_lens_pre_ui`：在 Unity Lens 的 3D 场景 handoff 完成、第一笔 UI overlay 写入之前执行效果。 / `zzz_unity_pre_ui`：识别绝区零的 3D 到 UI 合成目标 handoff，在第一笔 blend UI 前处理 3D 场景。
- pre-UI 场景实际渲染成功后，ReShade 的每帧保护会阻止 Present 阶段再次处理已经合成 UI 的画面。
- 当前帧没有场景边界或 adapter 执行失败时，不主动屏蔽 Present；该帧交给原生 ReShade 处理，后续命中后自动恢复 3D 独立效果。


## 游戏档案

当前提供蓝色星原、绝区零档案：

`profiles/azur_promilia.json`、`profiles/zenless_zone_zero_beta.json`

档案格式、可用 adapter 和新增游戏步骤见 [profiles/README.md](profiles/README.md)。

## 安装

将 Release 构建生成的 `屏蔽UI污染.addon64` 放入 ReShade 的 `Addons` 目录，并将 `profiles` 目录复制为：

```text
D:\ReShade Launcher\ReShade\Addons\ShieldGameUI\profiles
```

当前测试路径：

```text
D:\ReShade Launcher\ReShade\Addons\屏蔽UI污染.addon64
D:\ReShade Launcher\ReShade\Addons\ShieldGameUI\profiles\azur_promilia.json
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
