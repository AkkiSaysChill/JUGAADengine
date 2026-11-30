# Troubleshooting Guide

All diagnostics and solutions below correspond directly to actual checks and log messages in the codebase.

---

## 1. Missing Assets or Archives Failing to Open

**Symptoms**:
- Console prints `Error: Asset <name> not found in any loaded packed file.` (`AssetLoader::getAssetData()`).
- Models, textures, or shaders fail to load cleanly.

**Causes & Fixes**:
- **Forgot to call `loadPackedFile()`**: `Engine::Initialize()` loads `"shaders.bin"` and `"effects.dyum"` automatically. Game packs (`"boat.bin"`, `"items.bin"`, `"planes.woosh"`, `"map.pack"`, etc.) must be loaded explicitly via `assetLoader.loadPackedFile("<archive_name>")` with the exact archive filename copied next to the executable.
- **Archive not copied next to executable**: `Engine::Initialize()` calls `ChangeDirectory(GetApplicationDirectory())`, so asset paths resolve relative to the executable directory. Ensure your project's `CMakeLists.txt` includes a `POST_BUILD` `copy_if_different` step into `$<TARGET_FILE_DIR:<target>>/`.
- **Wrong relative asset key inside archive**: `asset_bundler` indexes files relative to the packed source directory using forward slashes (`/`). Check the exact path under `resources/...` or `include/engine/shader/`.

---

## 2. Shader Compilation Failures or Invalid Shader Handles

**Symptoms**:
- `TRACELOG` prints `RENDERER: Missing vertex/fragment shader '...'` or `RENDERER: Failed to load/compile ... shader`.
- Screen clears solid black with `RENDERER: Skipping 3D passes due to invalid core resource (m_shadowShader valid=0, ...)` (2D HUD may still render).
- Console prints `SCAM ALERT: Missing shader -> ...` or `SCAM ALERT: Failed to compile shader -> ...` from `PostProcessing`.

**Causes & Fixes**:
- **`shaders.bin` missing beside executable**: Make sure `<Project>_BundleAssets` runs and copies `shaders.bin` into `$<TARGET_FILE_DIR:<target>>/`.
- **GLSL 330 syntax error**: Check Raylib's shader compilation output on stderr/stdout. Engine targets desktop OpenGL 3.3 Core (`GRAPHICS=GRAPHICS_API_OPENGL_33`); legacy `glsl100`/`glsl120` syntax or ES qualifiers will fail on strict drivers.
- **Custom shader falling back cleanly**: In `PostProcessing`, missing/failed effects log `SCAM ALERT` and render as pass-through using Raylib's default shader instead of crashing. Verify `"glsl330/<name>.fs"` exists inside `shaders.bin`.

---

## 3. Stale Shader Bundles After Editing `.vs`/`.fs` Files

**Symptoms**:
- Edits to `include/engine/shader/...` do not appear at runtime after incremental `cmake --build out`.

**Causes & Fixes**:
- `EndlessOcean`, `BudgetFlightSimulator`, and `VolumetricClouds` track `${ENGINE_SHADERS}` via `file(GLOB_RECURSE ENGINE_SHADERS CONFIGURE_DEPENDS ...)`. If you run a project that does not track `${ENGINE_SHADERS}` (e.g. `TheFresnelEffect`, `WuShangClan`, `SheepRace`), delete its `shaders.bin` in `out/` and rebuild.
- Always run the executable after rebuilding the target so the `POST_BUILD` copy step refreshes `shaders.bin` in `$<TARGET_FILE_DIR:...>`.

---

## 4. Framebuffer Creation / Resize Failures

**Symptoms**:
- `TRACELOG` prints `FBO: Main Target ... failed completeness check`, `FBO: Shadowmap ... failed completeness check`, `FBO: Volumetric Cloud Target ... failed allocation or completeness check`, or `RENDERER: Skipping 3D passes due to invalid core resource (..., m_target valid=0)`.

**Causes & Fixes**:
- **Zero/negative dimensions**: Window minimized to `0x0` can trigger resize events. `Renderer::OnResize()` clamps dimensions via `std::max(1, width/height)` (`safeW/4`, `safeH/4` >= 1), and `LoadDepthRenderTexture` / `LoadShadowmapRenderTexture` / `LoadValidatedColorRenderTexture` reject `<= 0` dimensions explicitly.
- **Unsupported GPU / context limits**: `m_shadowMap` uses `4096x4096` `DEPTH_COMPONENT_24`. Verify the active OpenGL 3.3 context supports `4096x4096` depth textures.
- **Safe degradation behavior**:
  - If required `m_target` is invalid, `Renderer::Render()` safely clears black (`BeginDrawing(); ClearBackground(BLACK); return;`) so 2D UI does not crash.
  - If optional targets (`m_shadowMap`, `m_reflectionTarget`, `m_cloudTarget`, `m_fogTarget`) fail allocation, their pass is skipped safely.

---

## 5. Missing Lighting or Black Models

**Checklist**:
1. Assign `model.materials[i].shader = m_engine->GetRenderer().GetShadowShader();` on lit models, or keep `ShadingPolicy::DEFAULT_LIT` (the default on `DrawableComponent`) so `Renderer` applies `m_defaultLitShader` in Pass 4.
2. Check whether `DayNightCycle::GetTime()` is at night (`~20.5` -> low moon intensity) or `WeatherSystem` is `STORMY_RAIN` (`sunDimFactor = 0.22`).
3. Verify your mesh has valid vertex normals (`mesh.normals != nullptr`); `shadowmap.fs` computes `normalize(fragNormal)` for Lambertian diffuse and tri-color GI.
4. For custom `SPECIALIZED` shaders, verify uniform names match `CacheLightingLocations()` in `Renderer.cpp` (`lightDir`, `lightColor`, `u_skyColor`, `u_equatorColor`, `u_groundColor`, `u_lightCount`, `u_lights[i].*`).
5. Dynamic lights (`LightComponent`): ensure `light.enabled == true`, `light.radius` reaches nearby geometry, and total enabled lights in the scene do not exceed `16`.

---

## 6. Missing or Pixelated Shadows

**Checklist**:
1. **Manual geometry not casting/receiving shadows**: Move opaque manual `DrawModel`/`DrawMesh` calls into `Scene::DrawOpaque3D()` (not `Draw3D()`), and ensure receiving materials use `renderer.GetShadowShader()`.
2. **Objects outside shadow frustum**: `Engine::Run()` passes `lightOrthoSize = 650.0f` centered around `camera.target` with 2000-unit light depth (`near = 1`, `far = 2001`). Objects beyond ~325 units horizontally from `camera.target` lie outside `m_shadowMap`.
3. **Unlit / wrong shading policy**: `ShadingPolicy::UNLIT` intentionally disables shadows and lighting (`base.vs/fs`).
4. **Expecting point/spot light shadows**: `LightComponent` dynamic point and spot lights never cast shadows; only the single directional key light renders into `m_shadowMap`.
5. **Backface-only/thin meshes**: `m_shadowDepthShader` transforms vertices by `mvp`; ensure winding order and scale transforms are non-degenerate.

---

## 7. Fog, Sky, and Volumetric Cloud Issues

- **Volumetric clouds not appearing**: Set `renderer.VolumetricCloudsActive = true;` in `Scene::Initialize()` (defaults to `false`). Clouds march between `Y = 250.0` and `Y = 650.0`; ensure `Fog.farPlane` covers cloud distances (`> 2000`).
- **2D sky clouds disappeared**: Setting `VolumetricCloudsActive = true` sets `u_render2DClouds = 0` on `sky.fs`. Disable `VolumetricCloudsActive` (`false`) to restore 2D dome clouds.
- **No volumetric fog visible**: Check `renderer.Fog.density > 0.00001f`, ensure opaque geometry renders in Pass 4 (`DrawableComponent` or `DrawOpaque3D()`) with depth writes enabled so `m_target.depth` contains geometry depth, and check `Fog.startDist`, `Fog.endDist`, `Fog.baseHeight`, `Fog.maxHeight`, and `Fog.heightFalloff`.
- **Fog bleeds across scene transitions**: `Renderer::Fog`, `VolumetricCloudsActive`, `PlanarReflectionActive`, and `engine.PostProcessingActive` persist across `SceneManager::LoadScene()`. Reset them explicitly in each scene's `Initialize()` or `Shutdown()`.
- **Sky over-fogged when tuning ground fog**: Never pass scaled `Fog.density` into `SetSkyFogDensity()`; `Engine` automatically feeds unscaled `weather.fogDensity` into `sky.fs`.

---

## 8. Physics Initialization and Sync Issues

- **GameObject does not move visually even though Bullet body falls**: Ensure `m_engine->GetPhysicsSystem().Update(deltaTime);` is called inside your scene's `Update(deltaTime)` (`Engine::Run()` does not step physics automatically).
- **Dynamic object falls forever without colliding with terrain**: Check ground collider mass is `0.0f` (static), check `btBvhTriangleMeshShape` / `btBoxShape` half-extents (Bullet uses *half*-extents, e.g., `scale * 0.5f`), and call `PhysicsComponent::DrawDebug()` during development to verify wireframes align with visual models.
- **Double-free crash on `btCollisionShape*`**: Do not `delete` a `btCollisionShape*` you passed into `PhysicsComponent`; `~PhysicsComponent()` owns and deletes `m_shape`, `m_motionState`, and `m_rigidBody`.

---

## 9. CMake Configure and Build Issues

- **First CMake configure fails fetching GoogleTest**: Clean configure requires network access (or a pre-populated `FetchContent` source directory) for `googletest` v1.14.0 (`CMakeLists.txt`). Reconfiguring an already-populated `out/` directory (`cmake -S . -B out`) works offline cleanly.
- **Building from a project subdirectory (`projects/<Game>`) fails**: Always configure and build from the repository root (`cmake -S . -B out && cmake --build out --target <Target>`) so `engine`, `asset_bundler`, `raylib`, and `bullet3` targets exist.
- **`./build.sh` mentioned in older notes**: Removed/not present at repo root; use CMake commands (`cmake -S . -B out && cmake --build out -j4`).
