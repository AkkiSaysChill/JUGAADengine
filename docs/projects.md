# Project Catalog

All projects live under `projects/`, link against the `engine` static library, and use the shared entry point in `src/main.cpp` via `RegisterGameScenes(Engine&)`.

---

## Summary Table

| Project | Target Name | CMake Status | Bundles | Key Rendering & Engine Features |
| :--- | :--- | :--- | :--- | :--- |
| `EndlessOcean` | `EndlessOcean_run` | Active | `shaders.bin`, `boat.bin`, `items.bin`, `env.bin` | `VolumetricCloudsActive = true`, `DrawOpaque3D()`, scaled maritime volumetric fog (`* 8.0`), `ToonOcean`, `LightComponent` lanterns + player flashlight, `ProceduralIsland`, `PhysicsComponent` |
| `BudgetFlightSimulator` | `BudgetFlightSimulator_run` | Active | `shaders.bin`, `planes.woosh`, `city.bin`, `houses.bin`, `trees.bin`, `missions.bin`, `sfx.bin`, `comic.bin`, `voiceovers.bin` | Multi-scene campaign (`6` scenes), `FX_CEL_FXAA` + explosion post-FX, 2D dome sky clouds (`VolumetricCloudsActive = false`), Gerstner `Ocean`, `TerrainMap`, `CutsceneController` |
| `VolumetricClouds` | `VolumetricClouds_run` | Active | `shaders.bin` | Interactive sandbox for `VolumetricCloudsActive`, `DayNightCycle`, `WeatherSystem`, `DrawableComponent`, `PhysicsComponent` |
| `TheFresnelEffect` | `TheFresnelEffect_run` | Active | `shaders.bin`, `map.pack` | `ShadingPolicy::SPECIALIZED` Fresnel/SSR `Water` sampling depth & `GetReflectionTarget()` (`PlanarReflectionActive` must be set to `true` to enable Pass 3) |
| `WuShangClan` | `WuShangClan_run` | Active | `shaders.bin`, `hud.pack`, `levelDAT`, `level001`, `level002` | Arena combat sandbox with `FX_BRAINROT` post-FX, `ChatSystem`, `Weapon`, `Enemy`, Bullet physics |
| `SheepRace` | `sheep_race` | Disabled (`#` in root `CMakeLists.txt`) | `shaders.bin`, `cars.pack`, `skybox.pack`, `levels.map`, `effects.dyum` | Original sheep racing game project (`LevelEditor`, `PlayerProgress`, `SheepPhysicsComponent`) |

---

## EndlessOcean

- **Purpose**: First-person ocean survival and procedural island exploration game with sailing, island foraging/chopping, crafting, inventory, weather cycles, and night exploration.
- **Entry Point**: `projects/EndlessOcean/src/game/main.cpp` (`RegisterGameScenes` registers `EndlessOceanScene` as `"DefaultScene"`).
- **Key Classes**: `EndlessOceanScene`, `ProceduralIsland`, `Player`, `ToonOcean`, `InventorySystem`, `ItemDatabase`, `IslandLayoutConfig`, `IslandLootTables`.
- **Special Systems**:
  - Enables `renderer.VolumetricCloudsActive = true;` and leaves `PlanarReflectionActive = false`.
  - Uses `EndlessOceanScene::DrawOpaque3D()` -> `m_island.Draw()` so manually positioned procedural terrain, trees, rocks, shrines, and structures cast and receive directional shadows in Passes 1 and 4 without allocating `GameObject`s per tree.
  - Calibrates dense ocean fog in `Update()`: `Fog.density = weatherProf.fogDensity * 8.0f`, `Fog.startDist = 15.0f`, `Fog.endDist = Lerp(2200.0f, 750.0f, weatherT)` (`sky.fs` still receives unscaled `weatherProf.fogDensity` from `Engine`).
  - Attaches two `LightPreset::LANTERN` lights to the player ship and a toggleable `[F]` `LightPreset::FLASHLIGHT` to `Player`.
  - Uses custom `ToonOcean` shader (`glsl330/toon_ocean.vs/fs`) in `Draw3D()` with wave height matched between C++ and GLSL for ship/player bobbing.
- **Build & Run**:
  ```bash
  cmake --build out --target EndlessOcean_run -j4
  ./out/projects/EndlessOcean/EndlessOcean_run
  ```

---

## BudgetFlightSimulator

- **Purpose**: Arcade combat flight simulator featuring hangar selection, XML-driven campaign missions, comic intro sequences, terrain flying, air/sea targets, and weather turbulence.
- **Entry Point**: `projects/BudgetFlightSimulator/src/game/main.cpp` registers 6 scenes (`MainMenuScene`, `HangarScene`, `FlightScene`, `MissionSelectScene`, `LoadingScene`, `ComicScene`).
- **Key Classes**: `BudgetFlightSimulatorScene`, `Aircraft`, `FlightCamera`, `TerrainMap`, `Ocean`, `MissionDatabase`, `MissionManager`, `MainMenuScene`, `HangarSelectScene`, `MissionSelectScene`, `LoadingScene`, `ComicScene`.
- **Special Systems**:
  - Keeps `VolumetricCloudsActive = false`, using fast 2D dome FBM clouds rendered in `sky/sky.fs`.
  - Enables `engine->PostProcessingActive = true` with `FX_CEL_FXAA` (`glsl330/cel_fxaa.fs`) in flight and pushes `resolution` and `u_explosionFactor` per frame.
  - Uses unscaled `Fog.density = weatherProf.fogDensity` with altitude/weather distance cutoffs in `BudgetFlightSimulatorScene::Update()`.
  - Uses custom Gerstner ocean shader (`Ocean.cpp`, `glsl330/ocean.vs/fs`) across `MainMenuScene`, `MissionSelectScene`, and `BudgetFlightSimulatorScene`.
  - Uses `CutsceneController` for scripted camera sweeps during missions.
- **Build & Run**:
  ```bash
  cmake --build out --target BudgetFlightSimulator_run -j4
  ./out/projects/BudgetFlightSimulator/BudgetFlightSimulator_run
  ```

---

## VolumetricClouds

- **Purpose**: Focused sandbox for inspecting 3D raymarched volumetric clouds, `DayNightCycle` progression (`[O]` / `[P]`), and `WeatherSystem` transitions (`[K]` / `[L]`).
- **Entry Point**: `projects/VolumetricClouds/src/game/main.cpp` registers `VolumetricCloudsScene`.
- **Key Classes**: `VolumetricCloudsScene`.
- **Special Systems**:
  - Enables `renderer.VolumetricCloudsActive = true`.
  - Spawns a sample lit physics cube (`DEFAULT_LIT` + `PhysicsShapeType::BOX`) and free-fly camera (`WASD`, `Space`/`E`, `Q`/`Ctrl`, cursor lock).
  - Bundles `shaders.bin` via `VolumetricClouds_BundleAssets` with automatic rebuilds on engine shader changes.
- **Build & Run**:
  ```bash
  cmake --build out --target VolumetricClouds_run -j4
  ./out/projects/VolumetricClouds/VolumetricClouds_run
  ```

---

## TheFresnelEffect

- **Purpose**: Rendering prototype demonstrating Fresnel water reflection and depth-based refraction/shoreline effects over a terrain lake map.
- **Entry Point**: `projects/TheFresnelEffect/src/game/main.cpp` registers `TheFresnelEffectScene`.
- **Key Classes**: `TheFresnelEffectScene`, `Water`.
- **Special Systems & Configuration Note**:
  - `Water` (`projects/TheFresnelEffect/src/game/Water.cpp`) loads `glsl330/fresnel.vs/fs`, sets `ShadingPolicy::SPECIALIZED`, and binds `renderer.GetTarget().depth` + `renderer.GetReflectionTarget().texture`.
  - `PlanarReflectionActive` now defaults to `false` in `Renderer`; add `m_engine->GetRenderer().PlanarReflectionActive = true;` in `TheFresnelEffectScene::Initialize()` if Pass 3 reflection texture updates are needed.
  - Note: In `projects/TheFresnelEffect/CMakeLists.txt`, the `POST_BUILD` copy command for `shaders.bin` currently targets `$<TARGET_FILE_DIR:WuShangClan_run>/shaders.bin` rather than `$<TARGET_FILE_DIR:TheFresnelEffect_run>/shaders.bin`, and `add_custom_command` uses `${CMAKE_BINARY_DIR}` without `${ENGINE_SHADERS}` in `DEPENDS`.
- **Build & Run**:
  ```bash
  cmake --build out --target TheFresnelEffect_run -j4
  ./out/projects/TheFresnelEffect/TheFresnelEffect_run
  ```

---

## WuShangClan

- **Purpose**: 3D third-person / first-person arena combat prototype with weapons, enemies, physics props, chat overlay, and psychedelic post-processing.
- **Entry Point**: `projects/WuShangClan/src/game/main.cpp` registers `WuShangClanScene`.
- **Key Classes**: `WuShangClanScene`, `Enemy`, `Weapon`, `ChatSystem`.
- **Special Systems**:
  - Activates `FX_BRAINROT` (`PostProcessing::SetShader(FX_BRAINROT)`) and uses `timeLoc`.
  - Uses Bullet physics for player capsule, arena mesh collider, crates, and enemies.
  - Note: Still uses legacy `shaders.bin` bundling without `${ENGINE_SHADERS}` dependency tracking, and contains legacy per-frame `shadowShader` uniform calls (`ambient`, `lightPos`).
- **Build & Run**:
  ```bash
  cmake --build out --target WuShangClan_run -j4
  ./out/projects/WuShangClan/WuShangClan_run
  ```

---

## SheepRace

- **Purpose**: Original racing/arcade prototype from which the shared `engine` library was extracted.
- **Entry Point**: `projects/SheepRace/src/game/game.cpp` (`RegisterGameScenes` registers `MainMenuScene` and `GameScene`).
- **Key Classes**: `MainMenuScene`, `GameScene`, `PlayerSheep`, `SheepPhysicsComponent`.
- **CMake Status**: Currently commented out (`# add_subdirectory(projects/SheepRace)`) in root `CMakeLists.txt`. Its `projects/SheepRace/CMakeLists.txt` still uses `${CMAKE_BINARY_DIR}` and target name `sheep_race`, and should be updated to match `EndlessOcean` / `BudgetFlightSimulator` bundling conventions before re-enabling.
