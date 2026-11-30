# Engine Architecture

This document describes the runtime architecture, object model, subsystem responsibilities, and per-frame execution order of the SheepRace engine (`include/engine/` and `src/engine/`).

---

## High-Level Subsystem Ownership

`Engine` (`include/engine/Engine.h`, `src/engine/Engine.cpp`) owns all core runtime managers and exposes references to scenes:

| Member / Accessor | Class | Responsibility |
| :--- | :--- | :--- |
| `GetSceneManager()` | `SceneManager` | Registers, initializes, updates, draws, resizes, and shuts down `Scene` instances |
| `GetAssetLoader()` | `AssetPacking::AssetLoader` | Opens binary asset packs and reads bundled data into memory |
| `GetGameObjectManager()` | `GameObjectManager` | Owns `std::shared_ptr<GameObject>` world entities |
| `GetPhysicsSystem()` | `PhysicsSystem` | Wraps Bullet3 `btDiscreteDynamicsWorld`, rigid bodies, and collision callbacks |
| `GetRenderer()` | `Renderer` | Orchestrates all 3D, shadow, sky, cloud, fog, reflection, and composition passes |
| `GetPostProcessing()` | `PostProcessing` | Loads and selects the 17 built-in GLSL post-processing fragment shaders |
| `GetDayNightCycle()` | `DayNightCycle` | Computes sun/moon direction, tri-color ambient GI palette, and night state by time of day |
| `GetWeatherSystem()` | `WeatherSystem` | Blends weather presets (`CLEAR` through `STORMY_RAIN`) and draws 3D rain streaks |
| `GetTextManager()` | `TextManager` | Loads optional local font (`assets/fonts/NotoEmoji-Regular.ttf`) for text drawing |
| `GetCamera()` | `Camera` (`Camera3D`) | Shared primary Raylib camera passed to `Renderer::Render()` |

---

## Initialization and Shutdown

`src/main.cpp` creates an `Engine` instance and drives top-level lifetime:

```cpp
int main() {
  Engine engine;
  InitAudioDevice();
  engine.Initialize();
  RegisterGameScenes(engine);
  engine.Run();
  CloseAudioDevice();
  engine.Shutdown();
  return 0;
}
```

`Engine::Initialize()` performs setup in a strict order:

1. Enables `FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT` and calls `InitWindow(1280, 720, "Sheep Race")` with target 60 FPS and `SetExitKey(KEY_NULL)`.
2. Calls `ChangeDirectory(GetApplicationDirectory())` so relative pack paths resolve next to the running executable.
3. Initializes `rlImGuiSetup(true)`.
4. Loads `"shaders.bin"` and (optionally, if present) `"effects.dyum"` into `m_assetLoader`.
5. Initializes `m_textManager`, constructs `Renderer(1280, 720, m_assetLoader)` and `PostProcessing(m_assetLoader)`.
6. Initializes `m_sceneManager`, initializes `m_weatherSystem` (1400 rain particles), and calls `SyncRendererEnvironment()` so renderer sky/light state is populated before scene initialization.
7. Configures default camera fields (`up = {0,1,0}`, `CAMERA_PERSPECTIVE`, `fovy = 45`, `position = {0,5,-10}`, `target = {0,0,0}`).

`Engine::Shutdown()` shuts down the active scene (`m_sceneManager.Shutdown()`), deletes `m_renderer` and `m_postProcessing` while the OpenGL context is still alive, shuts down `m_textManager` and `rlImGui`, and closes the Raylib window.

---

## Frame Execution Lifecycle

`Engine::Run()` executes the following sequence each iteration of `while (!WindowShouldClose())`:

1. **Window Resize Handling**: If `IsWindowResized()`, `Engine::resize()` updates `m_screenWidth`/`m_screenHeight`, resets `rlViewport`, recreates framebuffer targets via `m_renderer->OnResize()`, and notifies `m_sceneManager.OnResize()`.
2. **Scene Update (`m_sceneManager.Update(dt)`)**:
   - Calls `activeScene->Update(deltaTime)`.
   - Important: `Engine::Run()` does **not** automatically call `PhysicsSystem::Update()`, `GameObjectManager::Update()`, `DayNightCycle::Update()`, or `WeatherSystem::Update()`. Scenes explicitly invoke the updates they need inside `Scene::Update()`.
3. **Early Quit Check**: If `ShouldQuit()` (`m_shouldQuit || WindowShouldClose()`) became true during `Update()`, the loop breaks before rendering.
4. **Environment Synchronization**: `SyncRendererEnvironment()` forwards the current `DayNightCycle` colors, `WeatherSystem` `sunDimFactor` / `horizonHazeTint`, and unscaled `weather.fogDensity` to `Renderer`.
5. **Multi-Pass Frame Rendering (`m_renderer->Render(...)`)**:
   - `Engine::Run()` supplies `m_gameObjectManager`, `m_camera`, `*m_postProcessing`, `dayNightLighting.lightDir`, `PostProcessingActive`, `m_camera.fovy`, `shininess = 16.0f`, `specStrength = 0.15f * weather.sunDimFactor`, clamped `cloudCover` (`0.05f..0.98f`), `weather.cloudFalloff`, `lightOrthoSize = 650.0f`, `[&]() { activeScene->Draw3D(); }`, and `[&]() { activeScene->DrawOpaque3D(); }`.
   - `Renderer::Render()` runs Passes 1 through 6 and leaves Raylib inside `BeginDrawing()`. (See [Rendering System](rendering.md).)
6. **2D / ImGui Overlay Pass**: `Engine::Run()` calls `activeScene->Draw()`, which draws HUD/UI while in `BeginDrawing()`, then calls `EndDrawing()`.
7. **Fullscreen Toggle**: If `KEY_F11` was pressed, toggles fullscreen and calls `Engine::resize()`.

```mermaid
sequenceDiagram
    participant Loop as Engine::Run
    participant Scene as Active Scene
    participant Sync as SyncRendererEnvironment
    participant Ren as Renderer::Render
    participant Win as Raylib Window

    Loop->>Scene: Update(dt) (input, physics, weather, day/night, Fog)
    Loop->>Sync: SetEnvironmentLighting + SetSkyFogDensity
    Loop->>Ren: Render(scene, camera, postProc, Draw3D, DrawOpaque3D)
    Ren->>Scene: DrawOpaque3D() in Shadow Pass & Main Opaque Pass
    Ren->>Scene: Draw3D() in Reflection (if enabled) & Extra 3D Pass
    Ren->>Win: BeginDrawing() + blit m_target (with optional PostProcessing)
    Loop->>Scene: Draw() (2D HUD / rlImGui)
    Loop->>Win: EndDrawing()
```

---

## Scene Lifecycle and SceneManager

`Scene` (`include/engine/Scene.h`) defines five virtual hooks (`Scene2D` and `Scene3D` in `Scene2D.h`/`Scene3D.h` are minimal subclasses that configure camera projection in `Initialize()` and provide empty defaults for `Update`, `Draw`, `Shutdown`):

- `Initialize(Engine* engine)`: Called when `SceneManager::LoadScene(name)` activates the scene.
- `Update(float deltaTime)`: Per-frame gameplay logic, input, camera, `PhysicsSystem`, `DayNightCycle`, `WeatherSystem`, and `Renderer::Fog` updates.
- `DrawOpaque3D()`: Optional hook called in Pass 1 (shadow depth pass) and Pass 4 (main opaque 3D pass) for manual `DrawModel`/`DrawMesh` geometry without wrapping every mesh in a `GameObject`.
- `Draw3D()`: Optional hook called in Pass 3 (if `PlanarReflectionActive`) and Pass 5 (transparent / custom 3D overlays such as water or rain).
- `Draw()`: Called after `Renderer::Render()` composites to screen, during `BeginDrawing()`, for 2D HUD and ImGui.
- `Shutdown()`: Called by `SceneManager::LoadScene()` before switching scenes and during `Engine::Shutdown()`.
- `OnResize(int width, int height)`: Optional notification when the window resizes.

`SceneManager` (`SceneManager.h`, `SceneManager.cpp`) owns a map of `std::unique_ptr<Scene>` instances created via `AddScene<T>(name)` at registration time (`RegisterGameScenes`). Note that because `SceneManager` holds `unique_ptr<Scene>` entries created once, switching away from a scene calls `Shutdown()`, and switching back calls `Initialize(m_engine)` again on the same object -- scenes should reset any state cleanly in `Initialize()` and release resources idempotently in `Shutdown()`.

---

## GameObject and Component Model

`GameObject` (`include/engine/GameObject.h`):
- Stores transform (`position`, `rotation` quaternion, `scale`), `name`, `typeID`, optional gameplay fields (`isDestructible`, `health`, `timeToLive`, `debugPhysics`), and `std::vector<std::shared_ptr<Component>>`.
- `AddComponent<T>(args...)` allocates a `std::shared_ptr<T>`, sets `m_owner = this`, appends it, and returns the `shared_ptr<T>`.
- `GetComponent<T>()` finds the first component dynamically castable to `T`.

`Component` (`include/engine/Component.h`):
- Base class providing `Update(float deltaTime)` and `SetOwner`/`GetOwner`.

Built-in component subclasses:

| Component | Header | Role |
| :--- | :--- | :--- |
| `DrawableComponent` | `include/engine/DrawableComponent.h` | Wraps a Raylib `Model`, `ShadingPolicy` (`DEFAULT_LIT`, `UNLIT`, `SPECIALIZED`), and optional `m_shouldUnload` cleanup |
| `PhysicsComponent` | `include/engine/PhysicsComponent.h` | Creates and registers a `btRigidBody` (`BOX`, `SPHERE`, `CAPSULE`, `HULL`, `MESH`); syncs transform back to `m_owner` during `PhysicsSystem::Update()`; virtual `OnCollision(PhysicsComponent*)`; `DrawDebug()` |
| `LightComponent` | `include/engine/LightComponent.h` | Holds a `std::vector<LightSource>` (`POINT` or `SPOT`) with presets (`LANTERN`, `FLASHLIGHT`, `STREET_LIGHT`, `LIGHT_BULB`, `CUSTOM`) gathered each frame by `Renderer` |
| `AnimatorComponent` | `include/engine/AnimationComponent.h` | Drives `UpdateModelAnimation` on a `Model*` using `ModelAnimation*` arrays; Note: relies on `GameObject::Update(dt)` being invoked (or direct calls to `Update(dt)`) |

`GameObjectManager` (`include/engine/GameObjectManager.h`, `src/engine/GameObjectManager.cpp`):
- Holds `std::vector<std::shared_ptr<GameObject>>`.
- `Renderer::Render()` iterates `scene.GetGameObjects()` directly for `DrawableComponent`s (Passes 1, 3, 4) and `LightComponent`s (Passes 2, 5).
- `GameObjectManager::Update(dt)` updates all `GameObject`s and their components if called by the scene. Note: `GameObjectManager::Draw()` only draws `DrawableComponent`s directly without policy handling and is only used as a shadow-pass fallback if `m_shadowDepthShader` failed to load.

---

## Physics Integration (`PhysicsSystem` & `PhysicsComponent`)

- `PhysicsSystem` (`include/engine/PhysicsSystem.h`, `src/engine/PhysicsSystem.cpp`) owns `btDefaultCollisionConfiguration`, `btCollisionDispatcher`, `btDbvtBroadphase`, `btSequentialImpulseConstraintSolver`, and `btDiscreteDynamicsWorld` with default gravity `(0, -10, 0)` (overridable via `setG(float)`).
- Constructing a `PhysicsComponent` allocates `btDefaultMotionState` and `btRigidBody` (calculating local inertia when `mass != 0.0f`), sets `userPointer = this`, and calls `physicsSystem->AddPhysicsComponent(this)`. `PhysicsComponent::~PhysicsComponent()` removes the body and deletes the body, motion state, `btCollisionShape*`, and optional debug hull -- meaning `PhysicsComponent` **takes ownership of the passed `btCollisionShape*`**.
- `PhysicsSystem::Update(deltaTime)` steps Bullet (`stepSimulation(deltaTime, 10)`), iterates dispatcher contact manifolds to call `OnCollision` on colliding `PhysicsComponent` pairs, and calls `component->Update(deltaTime)` to write Bullet transforms back into `GameObject::position` and `GameObject::rotation`.

---

## Asset Bundling and `AssetLoader`

`tools/asset_bundler/main.cpp` recursively packs all readable files in a source directory into a binary archive with normalized forward-slash relative paths:
- Header: `[uint64_t fileCount]`, followed for each file by `[uint64_t nameLen][char name[nameLen]][uint64_t size][uint64_t offset]`, followed by raw concatenated file bytes.

`AssetPacking::AssetLoader` (`include/engine/asset_loader.hpp`, `src/engine/asset_loader.cpp`):
- `loadPackedFile(path)`: Opens and keeps a persistent `std::ifstream` handle keyed by path string (no-op returning `true` if that path key is already loaded) and parses the table of contents.
- `getAssetData(name)`: Searches loaded archives for `name`, reads `size` bytes into a `std::vector<char>` of size `size + 1` with a trailing `'\0'` byte (safe for null-terminated shader strings), or returns `{}` if missing.
- `LoadModelFromAssetData` / `LoadAnimationsFromAssetData`: Temporarily writes buffer bytes to a local `temp_load_*` file so Raylib's `LoadModel` / `LoadModelAnimations` can parse `.glb`/textures, then deletes the temporary file immediately. `LoadTextureFromAssetData` decodes directly via `LoadImageFromMemory`.

---

## Additional Engine Utilities and Modules

Inspecting the repository headers shows several auxiliary modules with varying levels of completion:

- **`PostProcessing`** (`include/engine/PostProcessing.h`, `src/engine/PostProcessing.cpp`): Implemented. Loads 17 fragment shaders (`kShaderCount = 17`) from `"glsl330/*.fs"` in `shaders.bin`, tracks unique owned GL shader handles safely, and resolves missing/failed slots to Raylib's pass-through default shader so `Renderer` Pass 6 never crashes.
- **`PlayerProgress`** (`include/engine/PlayerProgress.h`, `src/engine/PlayerProgress.cpp`): Implemented and unit-tested (`tests/PlayerProgress_test.cpp`). JSON save/load for currency, XP, and level stats.
- **`CutsceneController`** (`include/engine/CutsceneController.h`): Implemented header-only singleton interpolating `Camera3D` position/target keyframes (`PlayCutscene`, `Update`). Used by `BudgetFlightSimulatorScene`.
- **`LevelEditor` & `EditorUI`** (`LevelEditor.h`, `editorUi.h`): Present in `engine` static library for ImGui/ray-pick transform gizmos and JSON level serialization; primarily built for `SheepRace`.
- **`VisualLogicEditor`** (`VisualLogicEditor.h`, `VisualLogicEditor.cpp`): Present in `engine`; ImGuizmo `GraphEditor` node UI (`SaveBlueprint`/`LoadBlueprint` JSON).
- **`ParticleSystem`** (`particleSystem.h`, `particleSystem.cpp`) & **`Skybox`** (`skybox.h`, `skybox.cpp`): Legacy helpers still compiled into `engine`; `WeatherSystem` provides active 3D rain streaks, and `Renderer` renders procedural sky (`sky/sky.fs`) rather than `skybox.cpp`.
- **`CollisionManager`** (`CollisionManager.h`, `CollisionManager.cpp`): Commented out / disabled stub. Bullet collision callbacks are handled through `PhysicsSystem` and `PhysicsComponent::OnCollision`.
- **`TextManager`** (`TextManager.h`, `TextManager.cpp`): Expects `"assets/fonts/NotoEmoji-Regular.ttf"` relative to the working directory; falls back to Raylib default font if not present.
