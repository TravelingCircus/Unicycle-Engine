# Unicycle
<img width="2267" height="1216" alt="Screenshot_6" src="https://github.com/user-attachments/assets/c9222806-9266-4026-8885-275e4673e5a3" />
A custom C++17 3D game engine, level editor, and interactive sandbox built with **Vulkan 1.3** and **SDL3**, featuring autonomous AI agents powered by local LLMs via **llama.cpp**.
---

## Features


### Vulkan 1.3 Renderer
- **Indirect-draw pipeline** with 3 frames in flight and persistent GPU geometry/texture arenas.
- **Dynamic lighting & shadows**: Directional, point, and spot lights (up to 128 lights, 64 shadow casters) with a 4096×4096 shadow map atlas and configurable light layers.
- **Compute post-processing**: Multi-level pyramid bloom (`bloom_prefilter`, separable horizontal/vertical downscale & upscale blur), silhouette/outline merging (`outline_merge`), and ACES tonemapping (`uber_post`).
- **GPU ID-picking** for viewport entity and gizmo selection, plus immediate-mode debug drawing (lines, arrows, cubes, spheres, and meshes).

### Local LLM-Driven AI & Planning
- **Asynchronous local inference**: Runs `.gguf` models on a dedicated background thread via vendored `llama.cpp` (with `llguidance` grammar support).
- **Structured decision & planning pipelines**:
  - Multi-stage conversations supporting **Gemma 4** and **Qwen 3** prompt templates.
  - Single-token logit-scored decision engine (`DecisionModel`) for action selection (`Choice`) and binary goal assessment (`Noul`).
  - Grammar-constrained action plan generation.
- **Per-agent World Model**: Tracks visited rooms, observed entities, and state changes, serializing observations to JSON for the planner.
- **Agent actions**: Navigation/movement, picking up and dropping props, packing/unpacking cardboard boxes, locking/unlocking/opening/closing doors, toggling light switches, and idling.

### Built-in Editor
- **Docking Dear ImGui interface** with instant Edit/Play mode switching (`F5`).
- **Scene & asset tools**: Hierarchy, Inspector, Prefabs browser, Material Editor, Asset Viewer, Find & Replace (materials/prefabs), Navigation mesh baker, Performance Monitor, and Config editor.
- **3D manipulation**: Translation and rotation gizmos (local/world space, `Ctrl` snapping) plus an orthographic **Room Editor** mode.
- **AI tooling**:
  - **AI Debugger**: Inspect an agent's world model, rooms, live LLM conversations/stages, and export conversation logs to disk.
  - **Agent Interaction**: Assign custom goals and rules to agents during Play mode.

### Physics, Navigation & Core Architecture
- **Physics**: ReactPhysics3D with a fixed 60 Hz timestep, static/kinematic/dynamic rigidbodies, box & sphere colliders, and raycasting.
- **Navigation**: Recast & Detour NavMesh generation and pathfinding, including door off-mesh connections and NavMesh detail visualization.
- **Custom memory management**: Page, Arena (permanent, per-frame, serialization), Heap, and Pool allocators.
- **Versioned binary serialization**: Media Molecule (LBP)-style serializer for entities (`.ntt`), prefabs (`.pref`), and materials (`.mat`), accompanied by `Krisa.hexpat` for inspecting binary files in [ImHex](https://github.com/WerWolv/ImHex).
- **Asset pipeline**: glTF/GLB models (`cgltf`), textures (`stb_image`), and BC7 compression (`bc7enc`).
- **Hot-reloadable gameplay module**: `Game.dll` is built as a separate shared library and watched for live reloads by `PlatformLayer`.

---

## Project Structure

```text
Krisa/
├── Src/
│   ├── Common/           # Static library: core types, custom allocators, strings, paths, hash map, easings
│   ├── Game/             # Hot-reloadable gameplay DLL (Game.dll)
│   ├── PlatformLayer/    # Main executable: Vulkan renderer, SDL3/input, editor, physics, nav, AI/LLM, serialization
│   └── Vendored/         # Third-party dependencies (SDL3, ImGui, GLM, ReactPhysics3D, Recast/Detour, llama.cpp, etc.)
├── EngineAssets/         # Read-only engine shaders (.vert/.frag/.comp), editor icons, and gizmo meshes
├── Data/
│   ├── Assets/           # .glb models and .mat materials
│   ├── Models/           # Local .gguf LLM weights (not committed / loaded via config)
│   ├── Prefabs/          # Reusable .pref entity prefabs
│   ├── Worlds/           # Saved worlds (e.g. Boxes, Fruits, Presentation)
│   └── Conversations/    # Recorded/exported LLM conversations
├── Tools/
│   ├── premake5.exe      # Project generator
│   └── CookShaders.bat   # GLSL -> SPIR-V shader compiler (uses glslc)
├── premake5.lua          # Workspace build configuration
├── Krisa.sln             # Visual Studio 2022 solution
├── Krisa.hexpat          # ImHex pattern file for binary serialization formats
└── LICENSE.md            # License terms
```

---

## Building

> **Platform note:** Currently targets **Windows (x86_64)**. While `premake5.lua` includes partial Linux rules, `PlatformLayer` currently depends on Win32 APIs.

### Prerequisites
- **Windows 10/11 (x64)**
- **Visual Studio 2022** with the *Desktop development with C++* workload (C++17)
- **Vulkan SDK (1.3+)** with the `VULKAN_SDK` environment variable set (required for Vulkan headers/libs and `glslc.exe`)
- **CMake** (required on first setup to build vendored `llama.cpp`)
- **Git LFS** (for binary assets and libraries)

### Build Steps

1. **Clone the repository and pull LFS assets:**
   ```powershell
   git clone <repository-url>
   cd Krisa
   git lfs pull
   ```

2. **Generate Visual Studio project files (and build `llama.cpp`):**
   ```powershell
   .\Tools\premake5.exe vs2022
   ```
   On the first run, `Src/PlatformLayer/premake5.lua` automatically invokes CMake to configure and build `Src/Vendored/llama.cpp-*` in `Release` mode (with `LLAMA_LLGUIDANCE=ON`).
   - *Optional GPU offloading:* To enable the `ggml` Vulkan backend for LLM inference, uncomment `-DGGML_VULKAN=ON` and the `ggml-vulkan.dll` post-build copy in `Src/PlatformLayer/premake5.lua` before generating projects.

3. **Build in Visual Studio 2022:**
   - Open `Krisa.sln`.
   - Select `Debug` (enables Vulkan validation layers) or `Release` with platform `x64`.
   - Set **PlatformLayer** as the Startup Project and build the solution.
   - Post-build commands automatically copy `SDL3.dll`, the `llama.cpp`/`ggml` DLLs, and `EngineAssets/` into the output directory, and compile all GLSL shaders to SPIR-V using `Tools\CookShaders.bat`.

4. **Run:**
   - Launch from Visual Studio, or run the executable directly from:
     ```text
     Out\<Debug|Release>-windows-x86_64\bin\PlatformLayer.exe
     ```

---

## Configuration & Local LLM Setup

On first launch, Krisa creates a `Config.txt` file in the SDL user preferences directory:
- **Windows:** `%APPDATA%\Circus\Krisa\Config.txt`

You can edit settings directly inside the application via the **Config** editor window:
- **Window Size**: Initial viewport resolution (defaults to `1600×900`).
- **Data Path**: Directory containing `Assets/`, `Prefabs/`, `Worlds/`, and `Conversations/` (defaults to `Data`).
- **LLM Path**: Path to a local `.gguf` model file (for example, inside `Data/Models/`).
- **LLM Model Type**: Prompt format used for inference (`Gemma4`, `QWEN3`, or `None`).

---

## Controls

### Editor Mode
| Input | Action |
|---|---|
| `F1` | Toggle Editor UI visibility |
| `F5` | Switch between **Edit** and **Play** mode |
| `Hold RMB` + `WASD` / `Q` / `E` | Fly perspective camera (scroll wheel adjusts speed) |
| `Hold MMB` + Drag / Scroll | Pan & zoom orthographic camera (Room Editor mode) |
| `F` | Focus camera on the selected entity |
| `Q` / `W` / `E` | Gizmo mode: None / Translate / Rotate |
| `Hold Ctrl` (while rotating) | Snap rotation gizmo |
| `Ctrl + D` | Duplicate selected entity |
| `Delete` | Delete selected entity |

### Play Mode
| Input | Action |
|---|---|
| `WASD` | Move player |
| `Left Shift` | Sprint |
| `F` | Interact with nearest entity (talk/configure Agent, open/close/lock/unlock Door, toggle Light Switch, pick up Prop, or pack Prop into held Cardboard Box) |
| `E` | Use held prop (unpack held Cardboard Box) |
| `G` | Drop held prop |

---

## Third-Party Libraries

All third-party libraries live under `Src/Vendored/`:
- [SDL3](https://libsdl.org/) — Windowing, input, threading, and Vulkan surface integration
- [Dear ImGui](https://github.com/ocornut/imgui) — Editor UI (docking branch)
- [GLM](https://github.com/g-truc/glm) — Mathematics library
- [ReactPhysics3D](https://www.reactphysics3d.com/) — 3D rigidbody physics and collision detection
- [Recast & Detour](https://github.com/recastnavigation/recastnavigation) — Navigation mesh generation and pathfinding
- [llama.cpp](https://github.com/ggml-org/llama.cpp) — Local GGUF LLM inference (with `llguidance`)
- [bc7enc](https://github.com/richgel999/bc7enc) — BC7 texture compression
- [cgltf](https://github.com/jkuhlmann/cgltf), [stb_image & stb_sprintf](https://github.com/nothings/stb) — Single-header glTF, image, and formatting utilities

---

## License

Copyright © 2026 Traveling Circus. All rights reserved.

Viewing of this source code is permitted for educational or evaluation purposes only. Copying, modifying, distributing, or commercial/non-commercial use is prohibited. See [LICENSE.md](LICENSE.md) for full terms.
