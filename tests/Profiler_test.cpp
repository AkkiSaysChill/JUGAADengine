#include "engine/Profiler.h"
#include "gtest/gtest.h"

TEST(ProfilerHistoryTest, PushOrderWrapAroundAndStats) {
  RollingHistoryBuffer<4> buf;
  EXPECT_EQ(buf.Size(), 0u);

  buf.Push(10.0f);
  buf.Push(20.0f);
  buf.Push(12.0f);
  buf.Push(14.0f);
  buf.Push(50.0f); // Overwrites oldest (10.0f)

  EXPECT_EQ(buf.Size(), 4u);

  float ordered[4] = {};
  const size_t copied = buf.CopyWindowOrdered(ordered, 4);
  EXPECT_EQ(copied, 4u);
  EXPECT_FLOAT_EQ(ordered[0], 20.0f);
  EXPECT_FLOAT_EQ(ordered[1], 12.0f);
  EXPECT_FLOAT_EQ(ordered[2], 14.0f);
  EXPECT_FLOAT_EQ(ordered[3], 50.0f);

  const HistorySummary s = buf.ComputeSummary(4, 33.33f);
  EXPECT_EQ(s.count, 4u);
  EXPECT_FLOAT_EQ(s.minVal, 12.0f);
  EXPECT_FLOAT_EQ(s.maxVal, 50.0f);
  EXPECT_FLOAT_EQ(s.latest, 50.0f);
  EXPECT_NEAR(s.avg, 24.0f, 0.001f);
  EXPECT_EQ(s.spikeCount, 1u); // 50.0f > max(48.0f, 33.33f)

  // Window smaller than buffer size returns newest subset
  float sub[2] = {};
  EXPECT_EQ(buf.CopyWindowOrdered(sub, 2), 2u);
  EXPECT_FLOAT_EQ(sub[0], 14.0f);
  EXPECT_FLOAT_EQ(sub[1], 50.0f);

  buf.Clear();
  EXPECT_EQ(buf.Size(), 0u);
  const HistorySummary cleared = buf.ComputeSummary(4);
  EXPECT_EQ(cleared.count, 0u);
  EXPECT_FLOAT_EQ(cleared.avg, 0.0f);
}

TEST(ProfilerGpuRingTest, RingBufferTracksInFlightAndFrameDelay) {
  GpuQueryRingState ring;
  EXPECT_FALSE(ring.hasValidResult);

  // Fill all 4 slots
  for (uint64_t f = 1; f <= 4; ++f) {
    const int slot = ring.TryAcquireSlot(f);
    ASSERT_GE(slot, 0);
    ring.MarkSubmitted(slot, f);
  }

  // Frame 5 maps to slot 1 (5 % 4 = 1), which is still inFlight -> returns -1
  EXPECT_EQ(ring.TryAcquireSlot(5), -1);

  // Complete slot 1 (submitted on frame 1) at frame 5 -> delay = 4
  ring.MarkCompleted(1, 2.75, 5);
  EXPECT_TRUE(ring.hasValidResult);
  EXPECT_DOUBLE_EQ(ring.lastGpuMs, 2.75);
  EXPECT_EQ(ring.resultFrameDelay, 4u);

  // Now slot 1 is free again
  EXPECT_EQ(ring.TryAcquireSlot(5), 1);

  ring.ResetResults();
  EXPECT_FALSE(ring.hasValidResult);
  EXPECT_DOUBLE_EQ(ring.lastGpuMs, 0.0);
}

TEST(ProfilerBehaviorTest, DisabledProfilerDoesNotRecordOrPushHistory) {
  Profiler &p = Profiler::Get();
  p.SetEnabled(false);
  p.ResetStats();

  p.BeginFrame();
  p.BeginRenderPass(RenderPassId::MainOpaqueWorld);
  p.EndRenderPass(RenderPassId::MainOpaqueWorld);
  p.EndFrame();

  EXPECT_EQ(p.GetFrameTimeHistory().Size(), 0u);
  EXPECT_EQ(p.GetLastFrame().frameIndex, 0u);
}

TEST(ProfilerBehaviorTest, InactivePassesRemainSkippedAndResetWorks) {
  Profiler &p = Profiler::Get();
  p.SetEnabled(true);
  p.ResetStats();

  p.BeginFrame();
  // Only run MainOpaqueWorld; leave ShadowMap, VolumetricClouds, VolumetricFog skipped
  p.BeginRenderPass(RenderPassId::MainOpaqueWorld);
  p.EndRenderPass(RenderPassId::MainOpaqueWorld);
  p.RecordCpuWorkMs(1.25);
  p.EndFrame();

  const ProfilerFrameData &f = p.GetLastFrame();
  EXPECT_EQ(f.frameIndex, 1u);
  EXPECT_TRUE(
      f.passes[static_cast<size_t>(RenderPassId::MainOpaqueWorld)].executed);
  EXPECT_FALSE(
      f.passes[static_cast<size_t>(RenderPassId::ShadowMap)].executed);
  EXPECT_FALSE(
      f.passes[static_cast<size_t>(RenderPassId::VolumetricClouds)].executed);
  EXPECT_FALSE(
      f.passes[static_cast<size_t>(RenderPassId::VolumetricFog)].executed);
  EXPECT_DOUBLE_EQ(
      f.passes[static_cast<size_t>(RenderPassId::VolumetricClouds)].cpuMs, 0.0);
  EXPECT_EQ(p.GetFrameTimeHistory().Size(), 1u);

  p.ResetStats();
  EXPECT_EQ(p.GetFrameTimeHistory().Size(), 0u);
  EXPECT_EQ(p.GetLastFrame().frameIndex, 0u);
  p.SetEnabled(false);
}
