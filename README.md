# Dusklight mods

Native mods by Sirrus233 for [Dusklight 2.0.3](https://github.com/TwilitRealm/dusklight/releases/tag/v2.0.3) on Windows x64.

| Download | Description |
| --- | --- |
| [Hide Center Interaction Prompts](dist/hide_center_prompts.dusk?raw=1) | Hides the intrusive bottom-center A prompt for standard actions. |
| [Water Refraction Bleed Fix](dist/water_refraction_bleed_fix.dusk?raw=1) | Experimental water refraction correction. Fixes blurred edges when Link, NPCs, or objects are positioned in front of a body of water. |

Copy the downloaded `.dusk` file to your Dusklight mods folder. When upgrading from Water Edges, replace the old `water_edges.dusk` file. With TPDE+, move `5 - Water Displacement` outside the texture replacement folder and leave water refraction enabled.

## Build

From an x64 Visual Studio developer prompt with CMake and Ninja, use a Dusklight v2.0.3 source checkout with its submodules and the SDK import library from the game installation.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT= -DDUSK_DIR="C:/path/to/dusklight-source" -DDUSK_GAME_EXE="C:/path/to/game/sdk/windows-amd64.lib"
cmake --build build
```

The packages are written to `build/mods/`. This project uses the [MIT License](LICENSE).
