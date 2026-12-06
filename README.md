# 屏蔽UI污染

这是一个 ReShade add-on，用于在游戏完成 3D 场景、尚未合成 UI 的节点单独处理 3D 场景，避免 ReShade 后处理污染 UI。

## 核心思路

插件不修改 ReShade 的 shader、效果参数或输出机制。它只负责找到游戏的 3D→UI 分离点，并在该节点把 ReShade 原样作用到真实的 3D 场景上下文上。

本插件的设计不变量是：只改变 ReShade 的执行时机和范围，不应也不会改变 3D 渲染的亮度、颜色、方向、深度、阴影或其他输出效果。任何 shader、preset 及其参数都与本插件无关，也不是本插件的依赖或修复对象。开发中发现的变暗、偏色、翻转、闪烁、黑屏等渲染异常，必须按插件自身的 target/view/depth/state/lifetime/color semantics 排查，禁止归因于 shader/preset，也禁止通过修改 shader/preset 参数规避。

当每款游戏拥有自己的独立适配模块时，不同游戏的渲染差异不会混入同一种共享兼容路径。宿主只根据当前 exe 选择一个模块，未选中的模块不注册事件、不处理帧。

## 工作方式

- 启动时读取当前游戏 exe，按模块配置选择唯一的游戏模块。
- 模块先根据自身游戏的 draw/resource 数据定位场景边界。
- 在 3D 场景完成、UI 首次写入之前，对真实的 3D target/context 调用 ReShade。
- UI 已经写入的目标不会被当作 3D 场景处理。
- 没有可靠边界或当前帧不适合处理时，跳过本次场景处理，不使用猜测路径。

## 支持的游戏

当前包含两个独立模块：

- `AzurPromilia.exe`：蓝色星原模块。
- `ZenlessZoneZero.exe`、`ZenlessZoneZeroBeta.exe`：绝区零模块。

模块的选择规则和适配逻辑都位于各自模块内部。新增游戏时，优先新增独立模块和描述项，不要修改已有游戏的行为代码。

## 项目结构

```text
src/
  host/                          ReShade 宿主、模块选择和生命周期
  games/zenless_zone_zero/       绝区零独立模块
  games/azur_promilia/           蓝色星原独立模块
```

`profiles` 外部配置文件不是运行时依赖，项目不再使用外部 profile 文件。

## 安装与构建

构建 `src/UiDlss.sln` 的 `Release | x64` 配置，将生成的：

`src/x64/Release/屏蔽UI污染.addon64`

放入 ReShade 的 `Addons` 目录即可，不需要额外的 profile 或插件配置文件。

## MCP 调试

MCP 工具是可选的，只用于读取当前激活模块的状态和最近一帧的渲染数据。ReShade 没有开启 MCP 时不会启动监听，也不影响插件主功能。

端点：

`http://127.0.0.1:19881/mcp`

- `ui_scene_get_status`：读取当前模块的档案、模式、回退原因和渲染计数。
- `ui_scene_get_trace`：读取当前模块最近一帧的 draw 顺序、target、depth、SRV 和渲染状态。

MCP、日志和帧数据用于验证 3D→UI 边界；截图只用于辅助观察，不作为技术结论的唯一依据。

## 第三方依赖

本项目只携带构建所需的最小第三方文件：

- ReShade headers：`deps/reshade/include`，BSD-3-Clause，见 `deps/reshade/LICENSE.md`。
- MinHook：`deps/minhook` 和 `deps/libMinHook`，BSD-2-Clause，见 `deps/minhook/LICENSE.txt`。
- nlohmann/json：`deps/nlohmann_json/single_include`，MIT，见 `deps/nlohmann_json/LICENSE.MIT`。

构建使用的版本：

- MinHook `v1.3.3-17-g4a45552`
- ReShade headers `v5.9.1`
- nlohmann/json `v3.11.2-1076-g322063822`