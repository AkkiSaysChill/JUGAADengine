# Practical Usage Guides

All examples below use the current public APIs declared in `include/engine/`.

---

## 1. Creating and Registering a Scene

Subclass `Scene3D` (or `Scene` / `Scene2D`):

```cpp
// MyScene.h
#pragma once
#include "engine/Scene3D.h"

class MyScene : public Scene3D {
public:
  void Initialize(Engine *engine) override;
  void Update(float deltaTime) override;
  void DrawOpaque3D() override; // Optional manual shadow-casting 3D geometry
  void Draw3D() override;       // Optional transparent / extra 3D rendering
  void Draw() override;         // 2D HUD and UI overlays
  void Shutdown() override;
private:
  Engine *m_engine = nullptr;
};
```

Register scenes in your project entry file (`void RegisterGameScenes(Engine& engine)`):

```cpp
#include "engine/Engine.h"
#include "game/MyScene.h"

void RegisterGameScenes(Engine &engine) {
  auto &sm = engine.GetSceneManager();
  sm.AddScene<MyScene>("MyScene");
  sm.LoadScene("MyScene");
}
```

In `MyScene::Update(float deltaTime)`, explicitly update whichever systems your scene uses:

```cpp
void MyScene::Update(float deltaTime) {
  Camera &cam = m_engine->GetCamera();
  m_engine->GetWeatherSystem().Update(deltaTime, cam.position, Vector3Zero());
  m_engine->GetDayNightCycle().Update(deltaTime);
  m_engine->GetPhysicsSystem().Update(deltaTime);
  m_engine->GetGameObjectManager().Update(deltaTime);
}
```

---

## 2. Creating a GameObject and Attaching Components

```cpp
auto &gom = m_engine->GetGameObjectManager();
auto obj = std::make_shared<GameObject>();
obj->name = "Crate";
obj->position = {0.0f, 5.0f, 0.0f};
obj->scale = {1.0f, 1.0f, 1.0f};
gom.AddGameObject(obj);
```

To create and register in one step using a custom `GameObject` subclass:

```cpp
auto *crate = gom.CreateGameObject<GameObject>();
crate->name = "Crate";
```

---

## 3. Adding a DrawableComponent and Selecting a Shading Policy

Assign the engine's default world shader (`GetShadowShader()`) or keep a custom shader and choose a `ShadingPolicy`:

```cpp
#include "engine/DrawableComponent.h"

Model crateModel = LoadModelFromMesh(GenMeshCube(1.0f, 1.0f, 1.0f));
Shader worldShader = m_engine->GetRenderer().GetShadowShader();
for (int i = 0; i < crateModel.materialCount; ++i) {
  crateModel.materials[i].shader = worldShader;
}

// Second parameter `true` lets ~DrawableComponent() call UnloadModel() automatically
auto drawable = obj->AddComponent<DrawableComponent>(crateModel, true);
drawable->SetShadingPolicy(ShadingPolicy::DEFAULT_LIT); // Default
```

Available policies:
- `ShadingPolicy::DEFAULT_LIT`: Uses `m_defaultLitShader` with directional shadows, shared GI, and dynamic lights.
- `ShadingPolicy::UNLIT`: Uses `base.vs/fs` (`m_unlitShader`).
- `ShadingPolicy::SPECIALIZED`: Uses the material's own shader while still receiving shared `Renderer` uniforms (`ApplySharedLightingToShader`) once per frame if those uniform names are declared.

---

## 4. Adding Physics (`PhysicsComponent` & `PhysicsSystem`)

`PhysicsComponent` takes ownership of the `btCollisionShape*` passed to its constructor (`PhysicsShapeType`: `BOX`, `SPHERE`, `CAPSULE`, `HULL`, or `MESH`). Set `mass = 0.0f` for static colliders or `mass > 0.0f` for dynamic bodies:

```cpp
#include "engine/PhysicsComponent.h"

m_engine->GetPhysicsSystem().setG(25.0f);

// Dynamic box (half-extents in Bullet!)
btCollisionShape *boxShape = new btBoxShape(btVector3(0.5f, 0.5f, 0.5f));
obj->AddComponent<PhysicsComponent>(
    &m_engine->GetPhysicsSystem(),
    boxShape,
    PhysicsShapeType::BOX,
    5.0f, // Dynamic mass
    obj->position,
    obj->rotation);

// Static ground plane collider
btCollisionShape *groundShape = new btBoxShape(btVector3(50.0f, 1.0f, 50.0f));
ground->AddComponent<PhysicsComponent>(
    &m_engine->GetPhysicsSystem(),
    groundShape,
    PhysicsShapeType::BOX,
    0.0f, // Mass 0.0f = static
    ground->position,
    ground->rotation);
```

To react to collisions, subclass `PhysicsComponent` and override `OnCollision(PhysicsComponent* other)`.

---

## 5. Creating Dynamic Light Sources (`LightComponent`)

Dynamic lights attach to any `GameObject` via `LightComponent`. Up to 16 enabled lights are uploaded to shaders each frame (they do not cast shadows):

```cpp
#include "engine/LightComponent.h"

// Preset single light attached at localOffset
auto lampLights = lampObj->AddComponent<LightComponent>(
    LightPreset::LANTERN, Vector3{0.0f, 2.5f, 0.0f});

// Add additional lights or customize parameters
LightSource &spot = lampLights->AddLight(LightPreset::FLASHLIGHT);
spot.radius = 55.0f;
spot.intensity = 3.2f;
spot.localDirection = {0.0f, 0.0f, -1.0f};
spot.enabled = true;
```

Presets available: `LANTERN`, `FLASHLIGHT`, `STREET_LIGHT`, `LIGHT_BULB`, `CUSTOM`.

---

## 6. Configuring Environment Lighting, Day/Night, and Weather

`Engine::Run()` synchronizes `DayNightCycle` and `WeatherSystem` into `Renderer` automatically every frame (`SyncRendererEnvironment`). Configure time and weather in your scene:

```cpp
auto &dayNight = m_engine->GetDayNightCycle();
dayNight.SetTime(10.5f);      // 24-hour clock (10:30 AM)
dayNight.SetTimeScale(0.05f); // Simulation speed (0.0f to pause progression)

auto &weather = m_engine->GetWeatherSystem();
weather.SetWeather(WeatherPreset::PARTLY_CLOUDY, 2.0f); // Blend over 2s
weather.SetAutoWeatherEnabled(true);
```

To draw 3D rain particles (when weather `rainIntensity > 0`), call inside `Scene::Draw3D()`:

```cpp
rlDisableDepthMask();
m_engine->GetWeatherSystem().Draw3D(m_engine->GetCamera().position);
rlEnableDepthMask();
```

If driving environment colors manually outside `DayNightCycle`, call `renderer.SetEnvironmentLighting(...)` and `renderer.SetSkyFogDensity(...)` (note `Engine::Run()` calls `SyncRendererEnvironment()` right before `Render()`).

---

## 7. Configuring Volumetric Fog (`Renderer::Fog`)

`Renderer::Fog` controls Pass 5.5 (`volumetric_fog.fs`) and the perspective near/far clip planes across Passes 3, 4, 4.5, 5, and 5.5:

```cpp
const auto &weatherProf = m_engine->GetWeatherSystem().GetActiveProfile();
const auto &lighting = m_engine->GetDayNightCycle().GetCurrentLighting();

auto &fog = m_engine->GetRenderer().Fog;
fog.nearPlane = 0.5f;
fog.farPlane = 15000.0f;
fog.color = Vector3Multiply(lighting.equatorColor, weatherProf.horizonHazeTint);
fog.density = weatherProf.fogDensity; // Scene-specific multiplier (e.g. * 8.0f in EndlessOcean)
fog.baseHeight = -10.0f;
fog.maxHeight = 140.0f;
fog.startDist = 15.0f;
fog.endDist = 2000.0f;
fog.heightFalloff = 0.004f;
fog.sunScatter = 0.35f;
```

Disable Pass 5.5 volumetric fog completely by setting `fog.density = 0.0f;` (`<= 0.00001f`). Sky fog in `sky.fs` remains controlled independently by `WeatherSystem`'s unscaled `fogDensity`.

---

## 8. Enabling Volumetric Clouds & Planar Reflections

Toggle renderer feature flags in `Scene::Initialize()` (and reset in `Shutdown()` if switching to another scene):

```cpp
auto &renderer = m_engine->GetRenderer();
renderer.VolumetricCloudsActive = true; // Pass 4.5 3D clouds (disables 2D dome clouds in sky.fs)
renderer.PlanarReflectionActive = true; // Opt-in Pass 3 m_reflectionTarget rendering
```

Access reflection output texture when `PlanarReflectionActive = true`:

```cpp
Texture2D reflectionTex = m_engine->GetRenderer().GetReflectionTarget().texture;
```

---

## 9. Manual Shadow-Aware Geometry (`DrawOpaque3D`)

If a scene draws static or procedural meshes directly (`DrawModel`, `DrawModelEx`, `DrawMesh`) without wrapping each object in a `GameObject`, draw opaque shadow-casting meshes in `DrawOpaque3D()` with `renderer.GetShadowShader()`:

```cpp
void MyScene::DrawOpaque3D() {
  DrawModel(m_terrainModel, {0.0f, 0.0f, 0.0f}, 1.0f, WHITE);
}
```

`Renderer::Render()` invokes `DrawOpaque3D()` once inside Pass 1 (while `m_shadowMap` is bound) and once inside Pass 4 (while `m_target` and shared lighting are bound). Put transparent surfaces (such as ocean water) and particles in `Draw3D()` instead so they do not pollute opaque depth or shadow maps.

---

## 10. Using Specialized Shaders

For `GameObject`s with a custom shader:

```cpp
Shader customShader = /* loaded via LoadShaderFromMemory / AssetLoader */;
model.materials[0].shader = customShader;
auto drawable = waterObj->AddComponent<DrawableComponent>(model, true);
drawable->SetShadingPolicy(ShadingPolicy::SPECIALIZED);
```

Upload effect-specific uniforms inside your object/scene `Update()`. Shared uniforms present in your shader (such as `lightDir`, `viewPos`, `lightVP`, `shadowMap`) are automatically synced once per frame by `Renderer` during Pass 3/4.

---

## 11. Enabling a Post-Processing Effect

```cpp
#include "engine/PostProcessing.h"

m_engine->PostProcessingActive = true;
auto &postProc = m_engine->GetPostProcessing();
postProc.SetShader(FX_CEL_FXAA); // Or SetShader("CELL_FXAA"), FX_FXAA, FX_BLOOM, etc.

// Upload shader-specific uniforms if required by that fragment shader:
Shader active = postProc.GetCurrentShader();
Vector2 res = {(float)GetRenderWidth(), (float)GetRenderHeight()};
int resLoc = GetShaderLocation(active, "resolution");
if (resLoc != -1) {
  SetShaderValue(active, resLoc, &res, SHADER_UNIFORM_VEC2);
}
```

Pass 6 automatically supplies `"time"` and `"depthTexture"` (`m_target.depth`) using cached uniform locations whenever the active post-processing shader declares them.

---

## 12. Loading and Bundling Assets

In `projects/<MyGame>/CMakeLists.txt`:

```cmake
file(GLOB_RECURSE ENGINE_SHADERS CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/include/engine/shader/*"
)

add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
        ${CMAKE_CURRENT_BINARY_DIR}/world.bin
    COMMAND asset_bundler ${CMAKE_SOURCE_DIR}/include/engine/shader ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
    COMMAND asset_bundler ${CMAKE_CURRENT_SOURCE_DIR}/resources/world ${CMAKE_CURRENT_BINARY_DIR}/world.bin
    DEPENDS asset_bundler ${ENGINE_SHADERS}
    COMMENT "Packing MyGame assets"
)

add_custom_target(${PROJECT_NAME}_BundleAssets ALL DEPENDS
    ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
    ${CMAKE_CURRENT_BINARY_DIR}/world.bin
)
add_dependencies(MyGame_run ${PROJECT_NAME}_BundleAssets)

add_custom_command(TARGET MyGame_run POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
        $<TARGET_FILE_DIR:MyGame_run>/shaders.bin
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/world.bin
        $<TARGET_FILE_DIR:MyGame_run>/world.bin
)
```

In C++ (`shaders.bin` is already loaded by `Engine::Initialize()`):

```cpp
auto &assets = m_engine->GetAssetLoader();
assets.loadPackedFile("world.bin");

std::vector<char> modelBytes = assets.getAssetData("island.glb");
Model model = assets.LoadModelFromAssetData(modelBytes, ".glb");
```

---

## 13. Handling Resize Events

`Engine::Run()` automatically detects window resizes (`IsWindowResized()`) and fullscreen toggles (`KEY_F11`), calling `m_renderer->OnResize(width, height)` (which safely unloads and recreates `m_target`, `m_reflectionTarget`, quarter-res `m_cloudTarget`, and `m_fogTarget`) followed by `m_sceneManager.OnResize(width, height)`. If your scene caches `m_engine->GetRenderer().GetTarget().depth` or `GetReflectionTarget().texture` on a material (for example, `Water.cpp`), refresh those texture handles in `OnResize()` or `Update()` after resize.
