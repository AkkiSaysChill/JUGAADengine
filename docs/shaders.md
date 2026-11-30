# Shader Development Guide

This guide covers engine shader layout, bundle naming conventions, shared uniform contracts, specialized shaders, post-processing integration, and bundle rebuild workflows.

---

## Directory Organization and Asset Naming

All engine shaders live under `include/engine/shader/` (`173` files packed into `shaders.bin` with paths relative to `include/engine/shader/` using forward slashes):

| Directory | Contents & Purpose |
| :--- | :--- |
| `include/engine/shader/glsl330/` | Active OpenGL 3.3 Core shaders (`shadowmap.vs/fs`, `shadow_depth.vs/fs`, `base.vs/fs`, `volumetric_clouds.fs`, `volumetric_fog.fs`, `toon_ocean.vs/fs`, `ocean.vs/fs`, `fresnel.vs/fs`, and 17 post-processing `.fs` shaders) |
| `include/engine/shader/sky/` | `sky.fs` procedural sky dome, infinite-ocean backdrop, sun/moon/stars, and 2D FBM clouds |
| `include/engine/shader/glsl100/` | Legacy OpenGL ES 2.0 / WebGL Raylib shader collection (not used by active desktop GL 3.3 `Renderer`) |
| `include/engine/shader/glsl120/` | Legacy OpenGL 2.1 shader collection (not used by active desktop GL 3.3 `Renderer`) |

`asset_bundler` strips the `include/engine/shader/` prefix, so `AssetLoader::getAssetData(...)` keys look like:
- `"glsl330/shadowmap.vs"` / `"glsl330/shadowmap.fs"`
- `"glsl330/shadow_depth.vs"` / `"glsl330/shadow_depth.fs"`
- `"glsl330/volumetric_fog.fs"` / `"glsl330/volumetric_clouds.fs"`
- `"glsl330/cel_fxaa.fs"`
- `"sky/sky.fs"`

---

## Core Engine Shader Responsibilities

| Shader Pair | Owner | Loaded Method | Role |
| :--- | :--- | :--- | :--- |
| `glsl330/shadowmap.vs/fs` | `Renderer` (`m_shadowShader`, aliased by `m_defaultLitShader`) | `LoadShaderFromAssets` | Main PBR-lite / Blinn-Phong + tri-color GI + 5x5 weighted PCF shadow + dynamic point/spot lights |
| `glsl330/shadow_depth.vs/fs` | `Renderer` (`m_shadowDepthShader`) | `LoadShaderFromAssets` | Depth-only shadow pass transform (`gl_Position = mvp * vec4(vertexPosition, 1.0);`) |
| `glsl330/base.vs/fs` | `Renderer` (`m_unlitShader`) | `LoadShaderFromAssets` | `ShadingPolicy::UNLIT` albedo/tint draw (`texelColor * colDiffuse * fragColor`) |
| `sky/sky.fs` | `Renderer` (`m_skyShader`) | `LoadShaderFromAssets` | Full-screen ray-reconstructed sky dome, stars, moon/sun, 2D clouds, and sky horizon fog |
| `glsl330/volumetric_clouds.fs` | `Renderer` (`m_cloudShader`) | `LoadShaderFromAssets` | Quarter-resolution raymarched volumetric cloud slab composited before Pass 5 |
| `glsl330/volumetric_fog.fs` | `Renderer` (`m_fogShader`) | `LoadShaderFromAssets` | Full-resolution depth-reconstructed volumetric mist + distant atmospheric haze |

---

## Raylib Vertex Shader Conventions

Raylib binds standard vertex attributes and matrix uniforms automatically when drawing meshes/models:

```glsl
#version 330

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;

uniform mat4 mvp;       // Combined model-view-projection set per DrawMesh
uniform mat4 matModel;  // World transform matrix (for world fragPosition)
uniform mat4 matNormal; // Normal matrix (for world fragNormal)
```

For minimal depth-only geometry (see `glsl330/shadow_depth.vs`), only `vertexPosition` and `mvp` are needed.

---

## Shared Lighting Uniforms Contract

For `m_defaultLitShader` (`shadowmap.fs`) and any `GameObject` using `ShadingPolicy::SPECIALIZED`, `Renderer::ApplySharedLightingToShader()` queries and caches the following uniform names per shader program ID:

| Uniform Name | GLSL Type | Uploaded Value |
| :--- | :--- | :--- |
| `lightDir` | `vec3` | Normalized directional key light direction (towards surface) |
| `lightColor` | `vec4` | Weather-dimmed directional sun/moon RGB + `1.0` alpha |
| `u_skyColor` | `vec3` | Upper hemisphere ambient color (`DayNightCycle`) |
| `u_equatorColor` | `vec3` | Horizon hemisphere ambient color (`DayNightCycle`) |
| `u_groundColor` | `vec3` | Lower hemisphere ambient color (`DayNightCycle`) |
| `lightVP` | `mat4` | Directional orthographic light view-projection matrix |
| `shadowMap` | `sampler2D` | Bound on texture slot `10` (`SHADOWMAP_RESOLUTION = 4096`) |
| `shadowMapResolution` | `int` | Shadow map resolution (`4096`) |
| `viewPos` | `vec3` | World-space active camera position |
| `u_shininess` | `float` | Specular exponent (`16.0f` from `Engine::Run`) |
| `u_specularStrength` | `float` | Weather-dimmed specular scale (`0.15f * weather.sunDimFactor`) |
| `u_fogDensity` | `float` | `0.0f` for `m_defaultLitShader` (Pass 5.5 handles fog); `Fog.density` for `SPECIALIZED` |
| `u_fogColor` | `vec3` | `Fog.color` |
| `u_skipDistantFog` | `int` | `1` when Pass 5.5 volumetric fog is active on `m_defaultLitShader`, else `0` |
| `u_lightCount` | `int` | Number of active enabled dynamic lights (`0..16`) |
| `u_lights[i]` (`0..15`) | struct (`type`, `position`, `direction`, `color`, `intensity`, `radius`, `innerCutoff`, `outerCutoff`) | Dynamic point (`0`) and spot (`1`) lights from `LightComponent` |

---

## Specialized Shaders vs. Manual Custom Shaders

1. **`ShadingPolicy::SPECIALIZED` (`GameObject` path)**:
   - Assign your custom `Shader` to `model.materials[i].shader` and call `drawable->SetShadingPolicy(ShadingPolicy::SPECIALIZED)`.
   - `Renderer` draws it during Pass 4 (and Pass 3 if planar reflection is enabled), uploads only the shared uniforms your shader actually declares (`loc != -1`) once per frame per shader ID, and binds `shadowMap` on texture unit `10`.
   - Example: `Water.cpp` (`glsl330/fresnel.vs` and `fresnel.fs`) opts into `SPECIALIZED` and uploads `cameraPos`, `scroll`, `r0`, `cameraNear`, `cameraFar`, `depthMap`, and `reflectionMap`.

2. **Manual Draw Call Path (`Scene::Draw3D()` / `Scene::DrawOpaque3D()`)**:
   - Models rendered outside `GameObjectManager` (such as `ToonOcean` and `BudgetFlightSimulator` `Ocean`) own their own `Shader` and upload all uniforms directly in `Update()`.
   - If manual opaque geometry in `DrawOpaque3D()` should receive shared lighting and directional shadows cleanly, assign `renderer.GetShadowShader()` to its materials.

---

## Shader Loading and Lifetime Rules

- **`AssetLoader::getAssetData()`**: Always appends a trailing `'\0'` byte (`data[info.size] = '\0'`), making buffers ready for `LoadShaderFromMemory`. Always check `!vec.empty()` before calling Raylib shader APIs.
- **Alternative file-backed Raylib load**: `Ocean.cpp` and `Water.cpp` write temporary files (`temp_*.vs`/`.fs`) and call `LoadShader` + `remove(...)` instead of `LoadShaderFromMemory`. Prefer `LoadShaderFromMemory(vs.data(), fs.data())` when buffers are already null-terminated in memory.
- **Renderer / PostProcessing ownership**: `Renderer` and `PostProcessing` both check `id > 0 && id != rlGetShaderIdDefault()` before tracking a shader as owned, and deduplicate shader IDs on destruction so neither `{0}`, Raylib's built-in default shader, nor aliased IDs are ever double-unloaded.

---

## How to Add a New Post-Processing Shader

1. Place your GLSL 330 fragment shader at `include/engine/shader/glsl330/<my_effect>.fs`.
   - Raylib supplies `fragTexCoord`, `texture0` (rendered `m_target.texture`), and `colDiffuse`.
   - `Renderer` Pass 6 automatically caches and uploads `time` (`float`) and `depthTexture` (`sampler2D` bound to `m_target.depth`) if declared.
2. Add the enum constant to `PostproShader` and matching label string to `postproShaderText[]` in `include/engine/PostProcessing.h`.
3. Increment `kShaderCount` and add `"glsl330/<my_effect>.fs"` at the corresponding index in `kShaderNames[]` in `src/engine/PostProcessing.cpp` (`static_assert` verifies all arrays match `kShaderCount`).
4. Rebuild (`cmake --build out -j4`) so `ENGINE_SHADERS` triggers `asset_bundler` automatically.

---

## Rebuilding Shader Bundles

`projects/EndlessOcean/CMakeLists.txt`, `projects/BudgetFlightSimulator/CMakeLists.txt`, and `projects/VolumetricClouds/CMakeLists.txt` use:

```cmake
file(GLOB_RECURSE ENGINE_SHADERS CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/include/engine/shader/*"
)
```

- Editing an existing `.vs`/`.fs` file automatically triggers `asset_bundler` and copies the updated `shaders.bin` next to those executables on the next `cmake --build out`.
- Adding or deleting shader files is detected via `CONFIGURE_DEPENDS` during CMake build.
- Note: Legacy `projects/SheepRace/CMakeLists.txt`, `projects/WuShangClan/CMakeLists.txt`, and `projects/TheFresnelEffect/CMakeLists.txt` do not yet list `${ENGINE_SHADERS}` in `DEPENDS`; force a repack for those legacy targets by deleting their `shaders.bin` or rebuilding `asset_bundler`.

---

## Common Mistakes and Debugging Tips

- **Passing empty vector to `LoadShaderFromMemory`**: If an archive wasn't loaded (`loadPackedFile`) or the shader path doesn't match the relative path inside `include/engine/shader/`, `getAssetData()` returns `{}`. Calling `.data()` or `LoadShaderFromMemory` without `!empty()` produces empty/invalid shaders.
- **Duplicate fog in custom lit shaders**: `shadowmap.fs` suppresses its distance fog (`u_fogDensity = 0.0`, `u_skipDistantFog = 1`) when Pass 5.5 is active. If a `SPECIALIZED` shader reads shared `u_fogDensity` while `Fog.density > 0`, both the shader and Pass 5.5 will apply fog.
- **Missing `.locs` bindings**: Verify custom vertex/fragment uniform names match Raylib defaults (`mvp`, `matModel`, `matNormal`, `colDiffuse`, `texture0`, `viewPos`) or assign `shader.locs[...]` explicitly after loading.
- **Y-flip when sampling render targets**: Raylib render-target textures are upside-down relative to screen quads (`height` negated in `DrawTextureRec`/`DrawTexturePro` when blitting). `volumetric_fog.fs` and `volumetric_clouds.fs` sample `gl_FragCoord.xy / iResolution.xy` to match OpenGL depth FBO coordinates directly.
