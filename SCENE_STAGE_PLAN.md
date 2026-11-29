# ReShade pre-UI scene stage options

## Goal

Apply ReShade effects to the 3D scene only, before the game composites its UI, without relying on shader hashes or UI draw heuristics.

## Options

### 1. DLSS / NGX hook (primary)

- Hook `_nvngx.dll` (or `nvngx.dll`) `NVSDK_NGX_D3D11_EvaluateFeature` and `NVSDK_NGX_D3D11_EvaluateFeature_C`; `nvngx_dlssnr.dll` is the feature runtime, not the core.
- Treat NGX success as `0x1` (or any result whose upper failure bits are clear), not as zero.
- Adopt the D3D11 DLSS-SR key shape `Color + Output + MotionVectors/Depth` so unrelated NGX evaluates are ignored.
- Read the `Output` resource from `NVSDK_NGX_Parameter` after the original EvaluateFeature returns.
- Create a ReShade render-target view for the scene color and call `effect_runtime::render_effects` there.
- UI is drawn by the game after DLSS, so it is outside the effect input/output.
- Works only when the game actually evaluates DLSS/NGX.

### 2. Renderer-specific pre-UI hook

- Find the engine's scene-color render target and UI composition command.
- Apply effects before the UI composition command.
- Strongly reliable per game, but needs a profile or engine adapter.
- Suitable for Unity, Unreal, or custom-engine profiles.

### 3. FSR / XeSS / custom upscaler stage

- Use the same scene-stage contract as the DLSS adapter.
- Capture the upscaler input/output resources and apply effects at that boundary.
- Needs a separate adapter for each upscaler API.

### 4. ReShade draw-state heuristic (fallback only)

- Use target format, depth binding, resolution, format, cull state, and draw order.
- Useful as a diagnostic fallback.
- Not reliable enough to be the default: 3D post-process passes can look identical to UI draws.
- Directly skipping draws is unsafe and can cause a black screen.

### 5. Final backbuffer post-process (generic ReShade behavior)

- Maximum game compatibility.
- Occurs after UI and 3D are mixed.
- Cannot isolate UI or 3D without a mask.

## Selected first implementation

Implement option 1 for the current D3D11 game through `DlssStage.cpp`. ReShade renders once at the DLSS scene output, then ReShade's normal Present-stage effect rendering is skipped via its per-frame `render_effects` guard.
