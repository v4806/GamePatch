# ReShade pre-UI scene stage profiles

## Goal

Apply ReShade effects to the 3D scene only, before the game composites its UI, without relying on shader hashes. Different games select different compiled adapters through external profiles.

## Profile selection

- A profile is a versioned JSON file under `Addons\ShieldGameUI-DLSS\profiles`.
- Profiles match the current process executable name case-insensitively.
- No match or invalid profile data leaves the add-on inactive, so ReShade uses its native Present path.
- Profiles select known adapter IDs; arbitrary render-rule DSLs are out of scope.

## Available adapters

### `dlss_ngx_pre_ui`

- Hook D3D11 `NVSDK_NGX_D3D11_EvaluateFeature`.
- Match Color + Output with motion vectors or depth.
- Render ReShade effects on the DLSS scene output before UI composition.
- Intended for non-Unity games that actually evaluate NGX DLSS.

### `unity_lens_pre_ui`

- Detect the Unity Lens scene handoff into its RGBA16 composite target.
- Keep that target pending across interleaved helper passes.
- Render immediately before the first UI overlay draw onto the same target.
- Supports the same-size path and the intermediate-size to backbuffer scaling path.
- Current blue archive profile uses this adapter for both DLSS-enabled and DLSS-disabled game modes.

### `zzz_unity_pre_ui`

- Detect Zenless Zone Zero's full-size R8G8B8A8 typeless composite target handoff.
- Track the handoff target and depth resource.
- Render immediately before the first blended UI draw using the same target and depth.
- Current Zenless Zone Zero beta profile uses this adapter.

## Frame fallback

- ReShade effects consume the runtime's per-frame guard only after a pre-UI scene render actually starts.
- If the current frame has no scene boundary, or a view/texture/blitter operation fails, the add-on does not suppress Present.
- The frame uses native ReShade Present behavior and the adapter retries on the next frame.
- Failure logs are throttled; counters and the latest fallback reason remain available through the MCP status tool.