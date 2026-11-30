# Rendering System

`Renderer` (`include/engine/Renderer.h`, `src/engine/Renderer.cpp`) is the single central rendering orchestrator of the engine. Scenes do not own separate renderers or manually execute render passes; instead, `Engine::Run()` synchronizes atmosphere/lighting data and calls `Renderer::Render()`.

---

## Frame Render Pipeline and Pass Ordering

Each call to `Renderer::Render()` executes these passes in fixed order:

```mermaid
flowchart TD
    Entry["Renderer::Render()"] --> Check{"m_shadowShader & m_target valid?"}
    Check -- No --> SafeFail["Log ERROR -> BeginDrawing() + ClearBackground(BLACK) -> Return"]
    Check -- Yes --> P1["Pass 1: Shadow Map Pass -> m_shadowMap (4096x4096 Depth FBO)"]
    P1 --> P2["Pass 2: Sky Uniforms + GatherLightingData + ApplySharedLightingToShader"]
    P2 --> P3{"Pass 3: PlanarReflectionActive && extraDraw3D && m_reflectionTarget valid?"}
    P3 -- Yes --> RefDraw["Render flipped sky + DrawableComponents -> m_reflectionTarget"]
    P3 -- No --> P4
    RefDraw --> P4["Pass 4: Main Opaque World -> m_target (Sky quad + DrawableComponents + DrawOpaque3D)"]
    P4 --> P45{"Pass 4.5: VolumetricCloudsActive && m_cloudShader && m_cloudTarget valid?"}
    P45 -- Yes --> Clouds["Quarter-res raymarch -> m_cloudTarget -> composite onto m_target"]
    P45 -- No --> P5
    Clouds --> P5{"Pass 5: extraDraw3D present?"}
    P5 -- Yes --> Extra["Draw3D() + LightComponent emissive bulbs -> m_target"]
    P5 -- No --> P55
    Extra --> P55{"Pass 5.5: Fog.density > 0.00001 && m_fogShader && m_fogTarget valid?"}
    P55 -- Yes --> Fog["Render fog -> m_fogTarget -> composite onto m_target"]
    P55 -- No --> P6
    Fog --> P6["Pass 6: BeginDrawing() + Blit m_target to screen (optional PostProcessing shader)"]
```

### Detailed Pass Breakdown

1. **Precondition Guard**: Updates `camera.fovy = fov` and normalizes `lightDir`. If required core resources (`m_shadowShader` or `m_target`) are invalid, logs `LOG_ERROR` once, executes `BeginDrawing(); ClearBackground(BLACK);`, and returns safely so `Engine::Run()` can still run `activeScene->Draw()` and `EndDrawing()`.
2. **Pass 1 -- Shadow Map Pass (`m_shadowMap`)**:
   - Skipped safely if `!IsValidDepthRenderTarget(m_shadowMap)` (`lightViewProj` stays identity).
   - Builds an orthographic light camera centered on `camera.target` snapped to world texel increments (`lightCamOrthoSize / 4096`), pulled back `1001.0f` units along `-lightDir` with ortho range `near = 1.0f`, `far = 2001.0f`.
   - Binds `m_shadowMap` with color writes masked (`rlColorMask(false, false, false, false)`).
   - Renders `GameObject` `DrawableComponent`s using `m_shadowDepthShader` (`glsl330/shadow_depth.vs` & `.fs`), falling back to `scene.Draw()` only if `m_shadowDepthShader` is invalid.
   - Invokes `extraOpaqueDraw3D()` (`Scene::DrawOpaque3D()`) while `m_inShadowPass` is `true` so manual scene geometry casts shadows.
   - Restores color mask and records `lightViewProj = MatrixMultiply(lightView, lightProj)`.
3. **Pass 2 -- Sky & Shared Lighting Updates**:
   - Uploads sky uniforms (`u_lightDir`, `iTime`, `iResolution`, `iChannel0`, `u_cloudCover`, `u_cloudFalloff`, camera basis/FOV, `u_skyColor`, `u_horizonColor`, `u_isNight`, `u_render2DClouds`, and unscaled `u_fogDensity`) to `m_skyShader` if valid.
   - `GatherLightingData()` collects directional key light, environment tri-ambient colors, `lightVP`, `viewPos`, specular parameters, `Fog.density`/`Fog.color`, and up to `16` enabled `LightComponent` lights.
   - Uploads shared lighting once onto `m_defaultLitShader` with a zeroed `fogDensity = 0.0f` copy (avoiding double-fog alongside Pass 5.5) and sets `u_skipDistantFog = 1` when Pass 5.5 volumetric fog (`m_fogShader` + `m_fogTarget`) is active.
4. **Pass 3 -- Opt-In Planar Reflection Pass (`m_reflectionTarget`)**:
   - Executes **only** when `PlanarReflectionActive && extraDraw3D && IsValidColorRenderTarget(m_reflectionTarget)`. (`PlanarReflectionActive` defaults to `false`.)
   - Renders skybox + `DrawableComponent`s into `m_reflectionTarget` with vertically mirrored `reflectionCam`, skipping legacy `"STATIC_TREE_"` / submerged `"underwater_"` object names.
5. **Pass 4 -- Main Opaque World Pass (`m_target`)**:
   - Binds `m_target` (which has both `texture` color and readable `depth` texture).
   - Clears background (`RAYWHITE`), disables depth writes (`rlDisableDepthMask()`), draws full-screen `m_skyShader` quad so sky pixels remain at depth `1.0`.
   - Enables depth test, depth write, and backface culling, binds `m_shadowMap.depth.id` on texture unit `10` (immediately restoring `rlActiveTextureSlot(0)`), renders all `DrawableComponent`s via `DrawDrawableWithPolicy()`, invokes `extraOpaqueDraw3D()` (`Scene::DrawOpaque3D()`), and flushes `rlDrawRenderBatchActive()`.
6. **Pass 4.5 -- Quarter-Resolution Volumetric Clouds (`m_cloudTarget`)**:
   - Executes only when `VolumetricCloudsActive && IsValidOwnedShader(m_cloudShader) && IsValidColorRenderTarget(m_cloudTarget)`.
   - Samples `m_target.depth` at `1/4` resolution with `RL_ONE, RL_ZERO` blend factors and composites premultiplied clouds back onto `m_target` with bilinear upscaling (`RL_ONE, RL_ONE_MINUS_SRC_ALPHA`).
7. **Pass 5 -- Transparent / Extra 3D Pass (`extraDraw3D`)**:
   - Executes inside `m_target` when `extraDraw3D` is provided, with depth writes initially disabled (`rlDisableDepthMask()`) and alpha blending enabled (`BLEND_CUSTOM_SEPARATE`).
   - Calls `extraDraw3D()` (`Scene::Draw3D()`), then renders glowing debug/emissive spheres for any enabled `LightSource` with `drawBulb == true`.
8. **Pass 5.5 -- Volumetric Fog Pass (`m_fogTarget`)**:
   - Executes when `Fog.density > 0.00001f && IsValidOwnedShader(m_fogShader) && IsValidColorRenderTarget(m_fogTarget)`.
   - Renders `volumetric_fog.fs` into `m_fogTarget` sampling `m_target.depth` (no read-write FBO feedback loop), then alpha-composites `m_fogTarget` onto `m_target` while preserving destination alpha.
9. **Pass 6 -- Final Screen Composition (`BeginDrawing()`)**:
   - Blits `m_target.texture` (Y-flipped) to the backbuffer. When `postProcessingActive` is true, queries/caches `"time"` and `"depthTexture"` per shader ID in `m_postProLocsCache`, uploads them if present, and wraps `DrawTextureRec` in `BeginShaderMode(activeShader)`.

---

## Shared Lighting & Shading Policies

`DrawableComponent::SetShadingPolicy(ShadingPolicy)` controls how `Renderer::DrawDrawableWithPolicy()` assigns shaders in Passes 3 and 4:

| Policy | Shader Used | Shared Lighting Applied? | Typical Use |
| :--- | :--- | :--- | :--- |
| `ShadingPolicy::DEFAULT_LIT` (default) | `m_defaultLitShader` (`shadowmap.vs/fs`) | Yes (once per frame on `m_defaultLitShader`) | Terrain, props, characters, ships, aircraft |
| `ShadingPolicy::UNLIT` | `m_unlitShader` (`base.vs/fs`) | No | UI props, unlit meshes, flat billboards |
| `ShadingPolicy::SPECIALIZED` | Material's custom shader | Opt-in (once per unique shader ID per frame via `ApplySharedLightingToShader`) | Custom water/effect shaders (`fresnel.fs`, etc.) |

In `SPECIALIZED` mode, `Renderer` caches uniform locations in `s_specializedLocsCache` keyed by `shader.id` and tracks uploaded IDs per frame in `m_appliedSpecializedShaders` (reused across frames). Uniforms not declared by a specialized shader (`loc == -1`) are skipped safely.

---

## Directional Light, Shadows, and Manual Geometry

- **Implementing files**: `Renderer.cpp`, `include/engine/shader/glsl330/shadowmap.vs`, `shadowmap.fs`, `shadow_depth.vs`, `shadow_depth.fs`.
- **Directional Light**: Supplied by `DayNightCycle::GetCurrentLighting().lightDir` (vector *towards* surface, i.e., light travel direction). `shadowmap.fs` computes Lambertian diffuse, Blinn-Phong specular (`u_shininess`, `u_specularStrength`), tri-color gradient ambient GI (`u_skyColor`, `u_equatorColor`, `u_groundColor`), grazing Fresnel rim (`Fresnel * (1.0 - shadow)`), and gamma correction (`pow(..., 1/2.2)`).
- **Shadow Mapping**:
  - `SHADOWMAP_RESOLUTION` is `4096`.
  - Pass 1 renders `GameObject`s with minimal `shadow_depth.vs`/`shadow_depth.fs` (`gl_Position = mvp * vec4(vertexPosition, 1.0);`, empty fragment shader).
  - `shadowmap.fs` applies slope-scaled bias (`max(0.00065 * (1.0 - NdotL), 0.00012)`) and sub-texel weighted 5x5 PCF (`R = 2.5` texels) using `shadowMap` bound to texture slot `10`.
- **Manual Geometry (`Scene::DrawOpaque3D()`)**:
  - Geometry drawn via manual Raylib calls (`DrawModel`, `DrawModelEx`, `DrawMesh`) without `GameObject`s participates in **both** Pass 1 (shadow casting) and Pass 4 (main opaque rendering + shadow receiving) by implementing `Scene::DrawOpaque3D()`.
  - To receive shadows and shared lighting, manual model materials must use `renderer.GetShadowShader()`.
  - Note: During Pass 1, manual `DrawOpaque3D()` calls render with their assigned material shader while color writes are disabled (`rlColorMask(false...)`).
- **Caveats**:
  - Orthographic shadow frustum covers `lightCamOrthoSize` (`650.0f` world units from `Engine::Run()`) around `camera.target` with 2000-unit depth (`near = 1`, `far = 2001`). Objects outside that 650x650 box around `camera.target` do not cast/receive shadows.
  - No cascaded shadow maps exist.

---

## Dynamic Point Lights and Spotlights (`LightComponent`)

- **Implementing files**: `include/engine/LightComponent.h`, `Renderer::GatherLightingData()` (`Renderer.cpp`), `shadowmap.fs` (`MAX_LIGHTS = 16`).
- **Presets (`LightPreset`)**:
  - `LANTERN` (warm orange point light, animated flicker, `drawBulb = true`)
  - `FLASHLIGHT` (cool white spotlight along `-Z`, `drawBulb = false`)
  - `STREET_LIGHT` (warm downward `-Y` spotlight, strong flicker, `drawBulb = true`)
  - `LIGHT_BULB` (warm interior point light, `drawBulb = true`)
  - `CUSTOM` (default point light fields customized directly on `LightSource`)
- **Behavior**: Transforms `localOffset` and `localDirection` by `owner->rotation` + `owner->position`, evaluates procedural flicker over `(float)GetTime()`, renders `drawBulb` halos in Pass 5, and evaluates quadratic distance attenuation + smooth spotlight cone falloff in `shadowmap.fs`.
- **Important Limitation**:
  - **Dynamic point lights and spotlights do NOT cast shadows.** Only the single directional key light renders a shadow map (`m_shadowMap`).
  - Up to **16 enabled lights** (`count < 16`) are gathered in scene iteration order per frame; additional enabled lights beyond 16 are ignored without distance sorting.

---

## Environment, Day/Night Cycle, Fog, and Volumetric Clouds

### Day/Night and Weather Synchronization
- `DayNightCycle` (`DayNightCycle.h`, `DayNightCycle.cpp`) computes key light direction (sun during day, moon when `sunElev < 0`), `lightColor`, and tri-color ambient GI (`skyColor`, `equatorColor`, `groundColor`) across noon, sunset, twilight, and night transitions.
- `WeatherSystem` (`WeatherSystem.h`, `WeatherSystem.cpp`) interpolates between `CLEAR`, `PARTLY_CLOUDY`, `OVERCAST`, `DENSE_FOG`, and `STORMY_RAIN` profiles (`cloudCover`, `cloudFalloff`, `sunDimFactor`, `fogDensity`, `horizonHazeTint`, `windVector`, `turbulence`, `rainIntensity`) and draws camera-centered rain streaks in `WeatherSystem::Draw3D()`.
- `SyncRendererEnvironment()` in `src/engine/Engine.cpp` runs every frame before `Renderer::Render()`, calling:
  - `renderer->SetEnvironmentLighting(dimmedSunColor, lighting.skyColor, lighting.equatorColor, lighting.groundColor, horizonColor, lighting.isNight)`
  - `renderer->SetSkyFogDensity(weather.fogDensity)` (raw, unscaled weather density)

### Sky vs. Volumetric Fog Density (Critical Separation)
The engine keeps two separate fog density values:
1. **Sky Fog Density (`m_envSkyFogDensity`, `sky.fs` `u_fogDensity`)**: Synchronized automatically by `Engine` from unscaled `weather.fogDensity` (`0.00008` to `0.00095`). Drives sky horizon band height, sun/moon visibility dimming, star hiding, and ocean-horizon fog in `sky.fs`.
2. **Volumetric Fog Density (`Renderer::Fog.density`, `volumetric_fog.fs` `u_fogDensity`)**: Configured per scene via `renderer.Fog` (`FogSettings`). For example, `EndlessOceanScene` scales `Fog.density = weatherProf.fogDensity * 8.0f` for heavy maritime mist. **Never assign `Fog.density` to `m_envSkyFogDensity`.**

### Volumetric Clouds vs. 2D Sky Clouds
- Controlled by `renderer.VolumetricCloudsActive` (defaults to `false`).
- When `true`, Pass 2 sets `u_render2DClouds = 0` on `sky.fs` (suppressing flat 2D clouds) and Pass 4.5 renders 3D raymarched clouds (`glsl330/volumetric_clouds.fs`, `CLOUD_MIN_Y = 250.0` to `CLOUD_MAX_Y = 650.0`, 28 steps + 4 sun shadow steps + interleaved gradient noise jitter + aerial distance fade) into quarter-res `m_cloudTarget`.
- When `false` (e.g., `BudgetFlightSimulator`), Pass 4.5 is skipped and `sky.fs` renders fast 2D dome FBM clouds (`u_render2DClouds = 1`).

---

## Planar Reflections

- Disabled by default (`bool PlanarReflectionActive = false;` in `Renderer.h`).
- Projects like `TheFresnelEffect` opt in via `renderer.PlanarReflectionActive = true;` and sample `renderer.GetReflectionTarget().texture`.
- Caveat: In Pass 3 (`Renderer.cpp`), the skybox quad uses Pass 2's main-camera orientation (`camForward`/`camUp`/`camRight`) rather than `reflectionCam`, and objects matching `"STATIC_TREE_"` or submerged `"underwater_"` (`y < -0.1f`) are skipped. Active games (`EndlessOcean`, `BudgetFlightSimulator`, `VolumetricClouds`) keep `PlanarReflectionActive = false` to avoid an extra full-scene pass.

---

## Shaders, Framebuffers, Resource Safety, and Post-Processing

- **Core Shader Loading & Ownership**:
  - `Renderer` owns `m_shadowShader`, `m_unlitShader`, `m_shadowDepthShader`, `m_fogShader`, `m_cloudShader`, and `m_skyShader`.
  - `m_defaultLitShader` is a **non-owning alias** to `m_shadowShader` (cleared to `{0}` in `~Renderer()`, never double-unloaded).
  - `LoadShaderFromAssets()` verifies non-empty shader data before appending `'\0'`, compiles via `LoadShaderFromMemory`, rejects Raylib default-shader fallbacks, emits `TRACELOG`, and zeroes invalid handles.
  - `Renderer::~Renderer()` deduplicates shader IDs before calling `UnloadShader` and clears all cached uniform locations (`s_*Locs`, `s_specializedLocsCache`, `m_postProLocsCache`, `m_appliedSpecializedShaders`).
- **Framebuffers**:
  - `m_target`: Custom `LoadDepthRenderTexture` (`RGBA8` color + readable `DEPTH_COMPONENT_24` texture). Required target.
  - `m_shadowMap`: Custom `LoadShadowmapRenderTexture` (`4096x4096` depth-only FBO with `DEPTH_COMPONENT_24` texture). Optional pass skipped cleanly if allocation fails.
  - `m_reflectionTarget`, `m_cloudTarget` (`1/4` res, `TEXTURE_FILTER_BILINEAR`), `m_fogTarget`: Validated `LoadRenderTexture` wrappers checking `IsTextureValid`, `depth.id > 0`, and `rlFramebufferComplete`.
  - Failed FBOs log `LOG_ERROR`, release partial GL objects once via `UnloadRenderTargetSafe()`, zero handles, and skip optional passes safely.
  - `Renderer::OnResize(width, height)` safely unloads and recreates `m_target`, `m_reflectionTarget`, `m_cloudTarget`, and `m_fogTarget` (clamped `>= 1x1`).
- **Post-Processing**:
  - `engine.PostProcessingActive = true;` enables Pass 6 fragment shaders (`PostProcessing::SetShader(PostproShader)`).
  - Available enum values (`FX_GRAYSCALE` .. `FX_CEL_FXAA`, 17 shaders total; note `postproShaderText[16]` string name is `"CELL_FXAA"` for `FX_CEL_FXAA`).
  - Missing or failed post-processing shaders store `{0}` internally, never alias `shader[0]`, and resolve through getters to Raylib's built-in pass-through shader so `BeginShaderMode` stays crash-safe.
