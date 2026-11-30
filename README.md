# JUGAAD Engine (`Just Utilizing Garbage And Absolutely Duck-Tape Engine`)

SheepRace Engine (`GameEngine` in CMake) is a modular C++17 3D game engine built on Raylib (OpenGL 3.3), Bullet Physics (`bullet3`), Dear ImGui (`rlImGui`), ImGuizmo, `nlohmann::json`, and a binary asset bundler. Core engine systems live in a standalone static library (`engine`) consumed by multiple independent game projects under `projects/`.

---

## Core Capabilities

- **Component-Based Architecture**: `GameObject`, `Component`, `GameObjectManager`, `DrawableComponent`, `PhysicsComponent`, `LightComponent`, and `AnimatorComponent`.
- **Orchestrated Multi-Pass Renderer**: Central `Renderer` managing depth-only directional shadow mapping, procedural sky/atmosphere rendering, opt-in planar reflections, shared world lighting, volumetric clouds, volumetric fog, and screen-space post-processing.
- **Shared World Lighting & Shadows**:
  - `ShadingPolicy::DEFAULT_LIT`, `ShadingPolicy::UNLIT`, and `ShadingPolicy::SPECIALIZED`.
  - 4096x4096 orthographic directional shadow map with texel snapping and weighted 5x5 PCF filtering.
  - Up to 16 active dynamic `POINT` and `SPOT` lights per frame (from `LightComponent`). Directional key lights cast shadows; dynamic point and spot lights do not cast shadows.
- **Environment & Atmosphere**: `DayNightCycle`, `WeatherSystem` (weather presets and 3D rain particles), optional quarter-resolution raymarched volumetric clouds, and distance/height-based volumetric fog.
- **Physics**: `PhysicsSystem` wrapping `btDiscreteDynamicsWorld` (box, sphere, capsule, convex hull, and triangle-mesh colliders) with debug wire rendering.
- **Asset Packing**: Offline `asset_bundler` CLI packs directories into binary `.bin` / `.pack` archives loaded on demand by `AssetPacking::AssetLoader`.
- **Post-Processing**: `PostProcessing` loads 17 GLSL fragment effects (`FX_GRAYSCALE` through `FX_CEL_FXAA`) with safe fallback to Raylib's default pass-through shader when an asset is missing.
- **UI & Utilities**: `rlImGui` integration, `LevelEditor`, `VisualLogicEditor` (node graph), `CutsceneController`, `PlayerProgress`, and `TextManager`.

---

## Architecture Overview

`src/main.cpp` provides the shared entry point. Each executable implements `void RegisterGameScenes(Engine& engine)` to register `Scene` subclasses with `SceneManager` and load the initial scene. `Engine` owns the core subsystems and drives the frame loop.

```mermaid
flowchart TD
    Main["src/main.cpp -> RegisterGameScenes(engine)"] --> Engine["Engine"]
    Engine --> SM["SceneManager -> Active Scene"]
    Engine --> GOM["GameObjectManager"]
    Engine --> PS["PhysicsSystem (Bullet3)"]
    Engine --> AL["AssetLoader (.bin / .pack)"]
    Engine --> DN["DayNightCycle & WeatherSystem"]
    Engine --> R["Renderer"]
    Engine --> PP["PostProcessing (17 Shaders)"]

    SM -->|Update| PS
    SM -->|DrawOpaque3D / Draw3D / Draw| R
    DN -->|SyncRendererEnvironment| R
    GOM -->|DrawableComponent & LightComponent| R
    PP -->|Pass 6 Screen Shader| R
```

---

## Repository Directory Structure

```text
.
|-- CMakeLists.txt              # Root build: GoogleTest, raylib, bullet3, engine, asset_bundler, projects
|-- README.md
|-- REFACTORING_LOG.md          # Historical record of the SheepRace -> engine extraction
|-- docs/                       # Current engine, rendering, shader, and project documentation
|-- include/engine/             # Public engine headers
|   |-- json/                   # nlohmann::json headers
|   `-- shader/                 # Engine GLSL shaders (glsl330/, sky/, legacy glsl100/glsl120/)
|-- src/
|   |-- main.cpp                # Shared executable entry point calling RegisterGameScenes(Engine&)
|   `-- engine/                 # Engine implementation sources
|-- libs/                       # Vendored third-party libraries (raylib, bullet3, imgui, rlimgui, imguizmo)
|-- projects/                   # Game and sandbox projects linking against `engine`
|   |-- BudgetFlightSimulator/
|   |-- EndlessOcean/
|   |-- SheepRace/              # Original game project (currently commented out in root CMakeLists.txt)
|   |-- TheFresnelEffect/
|   |-- VolumetricClouds/
|   `-- WuShangClan/
|-- tests/                      # GoogleTest unit test suite (`engine_tests`)
`-- tools/asset_bundler/        # CLI tool (`asset_bundler`) creating binary asset archives
```

---

## Prerequisites

- **CMake**: 3.12 or newer (3.20+ recommended).
- **C++17 Compiler**: GCC/Clang (Linux/macOS) or MSVC (Windows).
- **Graphics & Platform Libraries**:
  - OpenGL 3.3+ runtime and development headers (`libGL`, `libGLU`, X11 dev packages on Linux for GLFW/Raylib).
- **Network / Cache for GoogleTest**: Root `CMakeLists.txt` configures GoogleTest v1.14.0 via `FetchContent` (`URL` download) on a clean configure. Once populated in the build directory (e.g., `out/_deps/`), incremental reconfigures and builds work offline.

---

## Configuring, Building, and Testing

### Configure and Build All Active Targets

```bash
cmake -S . -B out
cmake --build out -j4
```

Output binaries and packed asset archives are placed in their target directories under `out/projects/<ProjectName>/` (and `out/tests/` for `engine_tests`).

### Build a Single Project Target

```bash
cmake --build out --target EndlessOcean_run -j4
cmake --build out --target BudgetFlightSimulator_run -j4
cmake --build out --target VolumetricClouds_run -j4
cmake --build out --target TheFresnelEffect_run -j4
cmake --build out --target WuShangClan_run -j4
```

Running a project executable directly from its output directory works cleanly because `Engine::Initialize()` calls `ChangeDirectory(GetApplicationDirectory())` before loading `shaders.bin` and other archives:

```bash
./out/projects/EndlessOcean/EndlessOcean_run
./out/projects/BudgetFlightSimulator/BudgetFlightSimulator_run
./out/projects/VolumetricClouds/VolumetricClouds_run
```

### Run Unit Tests

```bash
ctest --test-dir out --output-on-failure
```

Currently `tests/PlayerProgress_test.cpp` registers 3 unit tests under `engine_tests` (`PlayerProgressTest.InitialState`, `AddCurrency`, `CompleteLevel`).

---

## Adding a New Project

1. Create `projects/<MyGame>/CMakeLists.txt`, `projects/<MyGame>/src/game/`, `projects/<MyGame>/include/game/`, and `projects/<MyGame>/resources/`.
2. Implement `void RegisterGameScenes(Engine& engine)` in `projects/<MyGame>/src/game/main.cpp` (registering one or more `Scene` subclasses with `engine.GetSceneManager()`).
3. Include `../../src/main.cpp`, link `PRIVATE engine`, add `"include"` and `"../../include"` to `target_include_directories`, and configure `asset_bundler` for `shaders.bin` (with `file(GLOB_RECURSE ENGINE_SHADERS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/include/engine/shader/*")` in `DEPENDS`) plus any game resource packs and `POST_BUILD` `copy_if_different` commands.
4. Register `add_subdirectory(projects/<MyGame>)` in root [CMakeLists.txt](CMakeLists.txt).

See [docs/guides.md](docs/guides.md) and [docs/projects.md](docs/projects.md) for full `CMakeLists.txt` templates and examples.

---

## Detailed Documentation

- [Engine Architecture](docs/architecture.md) -- Initialization, frame lifecycle, ECS/Scene model, physics, asset loading, and utility systems.
- [Rendering System](docs/rendering.md) -- Multi-pass `Renderer` pipeline, shared lighting, shadows, environment sync, volumetric clouds/fog, planar reflections, FBO safety, and post-processing.
- [Practical Usage Guides](docs/guides.md) -- Copy-ready C++ and CMake examples using current engine APIs.
- [Shader Development](docs/shaders.md) -- Shader folders, uniform contracts, specialized shaders, bundle packing, and debugging.
- [Project Catalog](docs/projects.md) -- Purpose, entry points, scene structure, and special systems for every project in `projects/`.
- [Troubleshooting](docs/troubleshooting.md) -- Diagnosing asset, shader, bundle, FBO, lighting, shadow, fog, physics, and build errors.
- [Refactoring Changelog](docs/CHANGELOG.md) -- Historical note on decoupling `SheepRace` from core engine code.
