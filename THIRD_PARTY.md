# Third-party dependencies

This repository vendors the minimum third-party files needed to build the add-on without the original project's Git history or submodules.

- ReShade headers: `deps/reshade/include` (BSD-3-Clause, see `deps/reshade/LICENSE.md`).
- MinHook: `deps/minhook` and `deps/libMinHook` (BSD-2-Clause, see `deps/minhook/LICENSE.txt`).
- nlohmann/json: `deps/nlohmann_json/single_include` (MIT, see `deps/nlohmann_json/LICENSE.MIT`).

The original versions used by this build are:

- MinHook `v1.3.3-17-g4a45552`
- ReShade headers `v5.9.1`
- nlohmann/json `v3.11.2-1076-g322063822`
