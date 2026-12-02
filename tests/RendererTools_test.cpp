#include "engine/DrawableComponent.h"
#include "engine/PostProcessing.h"
#include "engine/Profiler.h"
#include "engine/Renderer.h"
#include "gtest/gtest.h"
#include "raymath.h"

TEST(RendererToolsTest, PostProcessingMetadataAndDefaultsAreConsistent) {
  EXPECT_EQ(PostProcessing::kShaderCount, 17);
  EXPECT_EQ(static_cast<int>(FX_CEL_FXAA) + 1, PostProcessing::kShaderCount);
  EXPECT_EQ(static_cast<int>(sizeof(postproShaderText) /
                             sizeof(postproShaderText[0])),
            PostProcessing::kShaderCount);

  for (int i = 0; i < PostProcessing::kShaderCount; ++i) {
    ASSERT_NE(postproShaderText[i], nullptr);
    EXPECT_NE(postproShaderText[i][0], '\0');
  }

  PostProcessShaderCaps defaultCaps;
  EXPECT_FALSE(defaultCaps.loaded);
  EXPECT_FALSE(defaultCaps.hasTime);
  EXPECT_FALSE(defaultCaps.hasDepthTexture);
  EXPECT_FALSE(defaultCaps.hasResolution);
  EXPECT_EQ(defaultCaps.pixelWidthLoc, -1);
  EXPECT_EQ(defaultCaps.pixelHeightLoc, -1);
  EXPECT_EQ(defaultCaps.invertLoc, -1);
  EXPECT_EQ(defaultCaps.nearPlaneLoc, -1);
  EXPECT_EQ(defaultCaps.farPlaneLoc, -1);
  EXPECT_EQ(defaultCaps.fogDensityLoc, -1);
  EXPECT_EQ(defaultCaps.fogColorLoc, -1);

  PostProcessParams params;
  EXPECT_GT(params.pixelWidth, 0.0f);
  EXPECT_GT(params.pixelHeight, 0.0f);
  EXPECT_EQ(params.invert, 0);
  EXPECT_LT(params.fogNearPlane, params.fogFarPlane);
}

TEST(RendererToolsTest, DebugViewAndRenderTargetEnumsMatchExpectedCounts) {
  EXPECT_EQ(static_cast<int>(DebugViewMode::None), 0);
  EXPECT_EQ(static_cast<int>(DebugViewMode::Count), 7);
  EXPECT_EQ(static_cast<int>(RenderTargetId::MainColor), 0);
  EXPECT_EQ(static_cast<int>(RenderTargetId::Count), 6);

  RenderTargetInspectionInfo info;
  EXPECT_FALSE(info.allocated);
  EXPECT_FALSE(info.renderedThisFrame);
  EXPECT_FALSE(info.isDepthOnly);
  EXPECT_EQ(info.width, 0);
  EXPECT_EQ(info.height, 0);
  EXPECT_EQ(info.textureId, 0u);
}

TEST(RendererToolsTest, DrawableComponentComputesAndCachesLocalBoundingBox) {
  float verts[6] = {-1.5f, 2.0f, -3.0f, 4.5f, 6.0f, 7.25f};
  Mesh mesh = {};
  mesh.vertexCount = 2;
  mesh.vertices = verts;

  Model model = {};
  model.transform = MatrixIdentity();
  model.meshCount = 1;
  model.meshes = &mesh;

  DrawableComponent comp(model, false);
  const BoundingBox box1 = comp.GetLocalBoundingBox();
  EXPECT_FLOAT_EQ(box1.min.x, -1.5f);
  EXPECT_FLOAT_EQ(box1.min.y, 2.0f);
  EXPECT_FLOAT_EQ(box1.min.z, -3.0f);
  EXPECT_FLOAT_EQ(box1.max.x, 4.5f);
  EXPECT_FLOAT_EQ(box1.max.y, 6.0f);
  EXPECT_FLOAT_EQ(box1.max.z, 7.25f);

  // Modify source vertices: cached result should remain unchanged.
  verts[0] = -99.0f;
  const BoundingBox box2 = comp.GetLocalBoundingBox();
  EXPECT_FLOAT_EQ(box2.min.x, -1.5f);

  Model emptyModel = {};
  DrawableComponent emptyComp(emptyModel, false);
  const BoundingBox emptyBox = emptyComp.GetLocalBoundingBox();
  EXPECT_FLOAT_EQ(emptyBox.min.x, -0.5f);
  EXPECT_FLOAT_EQ(emptyBox.max.x, 0.5f);
}

TEST(RendererToolsTest, ProfilerReportsInactiveRenderPassesAccurately) {
  Profiler &profiler = Profiler::Get();
  profiler.SetEnabled(true);
  profiler.ResetStats();

  profiler.BeginFrame();
  profiler.BeginRenderPass(RenderPassId::MainOpaqueWorld);
  profiler.EndRenderPass(RenderPassId::MainOpaqueWorld);
  profiler.BeginRenderPass(RenderPassId::FinalComposition);
  profiler.EndRenderPass(RenderPassId::FinalComposition);
  profiler.EndFrame();

  const ProfilerFrameData &frame = profiler.GetLastFrame();
  EXPECT_TRUE(
      frame.passes[static_cast<size_t>(RenderPassId::MainOpaqueWorld)].executed);
  EXPECT_TRUE(
      frame.passes[static_cast<size_t>(RenderPassId::FinalComposition)].executed);

  EXPECT_FALSE(
      frame.passes[static_cast<size_t>(RenderPassId::ShadowMap)].executed);
  EXPECT_FALSE(
      frame.passes[static_cast<size_t>(RenderPassId::PlanarReflection)]
          .executed);
  EXPECT_FALSE(
      frame.passes[static_cast<size_t>(RenderPassId::VolumetricClouds)]
          .executed);
  EXPECT_FALSE(
      frame.passes[static_cast<size_t>(RenderPassId::VolumetricFog)].executed);
  EXPECT_FALSE(
      frame.passes[static_cast<size_t>(RenderPassId::Debug3D)].executed);

  EXPECT_DOUBLE_EQ(
      frame.passes[static_cast<size_t>(RenderPassId::ShadowMap)].cpuMs, 0.0);
  EXPECT_EQ(
      frame.passes[static_cast<size_t>(RenderPassId::ShadowMap)].drawCalls, 0u);
  EXPECT_EQ(
      frame.passes[static_cast<size_t>(RenderPassId::ShadowMap)].triangles, 0u);

  profiler.SetEnabled(false);
  profiler.ResetStats();
}
