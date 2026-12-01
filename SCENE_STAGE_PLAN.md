# ReShade pre-UI scene stage profiles

## Goal

Apply ReShade effects to the 3D scene only, before the game composites its UI, without relying on shader hashes.

The primary problem is locating the game's 3D→UI separation point (or the last scene node before UI merging) and injecting ReShade there. Adapters are compiled detection rules for that node; they are not shader-parameter presets or texture-format workarounds. Once the node and injection method are correct, ReShade runs in its normal scene-rendering context and downstream UI is not processed. Scene evidence is a union of independent signals (depth-only geometry, depth-writing color passes, large non-blended offscreen geometry, or a recognized scene handoff). A frame is classified as UI-only only when every signal is absent; a backbuffer/offscreen handoff is accepted when any scene signal is present, so a UI-composed target is not mistaken for a scene. High-index blended UI draws are not scene evidence.

"Unchanged" does not mean forcing ReShade to the final backbuffer format. If the final frame is format A and the 3D target before UI composition is format B, ReShade must receive B's actual target/view/context. Do not force A onto B and do not create typed/sRGB views, scaled targets, blits, or any A↔B conversion.

## Hard constraints

- Never modify ReShade shaders, presets, uniforms, or effect parameters to compensate for a rendering result.
- Never treat an unverified intermediate offscreen target, target-copy chain, format relationship, blend state, or index-count pattern as a generic 3D→UI boundary.
- Inject only at a node proven by frame data to contain the completed 3D scene and no UI. If the node is not proven, preserve the previous behavior and gather more data instead of shipping a heuristic.
- If a change alters the ReShade effect result rather than only the UI processing scope, revert it immediately.


## Profile selection

- A profile is a versioned JSON file under `Addons\ShieldGameUI\profiles`.
- Profiles match the current process executable name case-insensitively.
- No match or invalid profile data leaves the add-on inactive, so ReShade uses its native Present path.
- Profiles select known adapter IDs; arbitrary render-rule DSLs are out of scope.

## Available adapters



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

- If the current frame has scene geometry but no recognized boundary, or a view/texture/blitter operation fails, the add-on leaves Present to its normal fallback.
- The frame uses native ReShade Present behavior and the adapter retries on the next frame.
- Failure logs are throttled; counters and the latest fallback reason remain available through the MCP status tool.
