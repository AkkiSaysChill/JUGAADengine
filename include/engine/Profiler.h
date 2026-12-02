#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

enum class RenderPassId : int {
  ShadowMap = 0,
  SkyAndLightingPrep,
  PlanarReflection,
  MainOpaqueWorld,
  VolumetricClouds,
  TransparentExtra3D,
  Debug3D,
  VolumetricFog,
  FinalComposition,
  Count
};

struct HistorySummary {
  size_t count = 0;
  float avg = 0.0f;
  float minVal = 0.0f;
  float maxVal = 0.0f;
  float latest = 0.0f;
  size_t spikeCount = 0;
};

template <size_t Capacity = 300> class RollingHistoryBuffer {
public:
  static constexpr size_t kCapacity = Capacity;

  void Push(float value) {
    m_samples[m_head] = value;
    m_head = (m_head + 1) % Capacity;
    if (m_count < Capacity) {
      m_count++;
    }
    if (m_allTimeCount == 0) {
      m_allTimeMin = value;
      m_allTimeMax = value;
    } else {
      if (value < m_allTimeMin)
        m_allTimeMin = value;
      if (value > m_allTimeMax)
        m_allTimeMax = value;
    }
    m_allTimeSum += static_cast<double>(value);
    m_allTimeCount++;
  }

  void Clear() {
    m_samples.fill(0.0f);
    m_head = 0;
    m_count = 0;
    m_allTimeMin = 0.0f;
    m_allTimeMax = 0.0f;
    m_allTimeSum = 0.0;
    m_allTimeCount = 0;
  }

  size_t Size() const { return m_count; }

  size_t CopyWindowOrdered(float *outBuf, size_t maxWindow) const {
    if (!outBuf || m_count == 0 || maxWindow == 0)
      return 0;
    const size_t n = (m_count < maxWindow) ? m_count : maxWindow;
    const size_t oldest =
        (m_head + Capacity - n) % Capacity;
    for (size_t i = 0; i < n; ++i) {
      outBuf[i] = m_samples[(oldest + i) % Capacity];
    }
    return n;
  }

  HistorySummary ComputeSummary(size_t windowSize,
                                float spikeFloorVal = 33.33f) const {
    HistorySummary summary{};
    if (m_count == 0 || windowSize == 0)
      return summary;

    const size_t n = (m_count < windowSize) ? m_count : windowSize;
    const size_t oldest = (m_head + Capacity - n) % Capacity;

    double sum = 0.0;
    float minV = m_samples[oldest];
    float maxV = m_samples[oldest];
    float latestV = m_samples[(m_head + Capacity - 1) % Capacity];

    for (size_t i = 0; i < n; ++i) {
      const float v = m_samples[(oldest + i) % Capacity];
      sum += static_cast<double>(v);
      if (v < minV)
        minV = v;
      if (v > maxV)
        maxV = v;
    }

    const float avgV = static_cast<float>(sum / static_cast<double>(n));
    const float spikeCutoff =
        (avgV * 2.0f > spikeFloorVal) ? (avgV * 2.0f) : spikeFloorVal;

    size_t spikes = 0;
    for (size_t i = 0; i < n; ++i) {
      const float v = m_samples[(oldest + i) % Capacity];
      if (v > spikeCutoff) {
        spikes++;
      }
    }

    summary.count = n;
    summary.avg = avgV;
    summary.minVal = minV;
    summary.maxVal = maxV;
    summary.latest = latestV;
    summary.spikeCount = spikes;
    return summary;
  }

  float GetAllTimeMin() const { return m_allTimeMin; }
  float GetAllTimeMax() const { return m_allTimeMax; }
  float GetAllTimeAvg() const {
    return (m_allTimeCount > 0)
               ? static_cast<float>(m_allTimeSum /
                                    static_cast<double>(m_allTimeCount))
               : 0.0f;
  }

private:
  std::array<float, Capacity> m_samples{};
  size_t m_head = 0;
  size_t m_count = 0;
  float m_allTimeMin = 0.0f;
  float m_allTimeMax = 0.0f;
  double m_allTimeSum = 0.0;
  uint64_t m_allTimeCount = 0;
};

struct GpuQueryRingState {
  static constexpr size_t kSlots = 4;

  struct Slot {
    unsigned int queryId = 0;
    bool inFlight = false;
    uint64_t frameIndex = 0;
  };

  std::array<Slot, kSlots> slots{};
  bool hasValidResult = false;
  double lastGpuMs = 0.0;
  uint64_t resultFrameDelay = 0;
  uint64_t lastSubmittedFrame = 0;

  // Returns slot index in [0, kSlots) or -1 if all slots / target slot busy.
  int TryAcquireSlot(uint64_t frameIdx) {
    const size_t idx = static_cast<size_t>(frameIdx % kSlots);
    if (slots[idx].inFlight) {
      return -1;
    }
    return static_cast<int>(idx);
  }

  void MarkSubmitted(int slotIdx, uint64_t frameIdx) {
    if (slotIdx < 0 || static_cast<size_t>(slotIdx) >= kSlots)
      return;
    slots[slotIdx].inFlight = true;
    slots[slotIdx].frameIndex = frameIdx;
    lastSubmittedFrame = frameIdx;
  }

  void MarkCompleted(int slotIdx, double gpuMs, uint64_t currentFrame) {
    if (slotIdx < 0 || static_cast<size_t>(slotIdx) >= kSlots)
      return;
    slots[slotIdx].inFlight = false;
    lastGpuMs = gpuMs;
    hasValidResult = true;
    resultFrameDelay = (currentFrame >= slots[slotIdx].frameIndex)
                           ? (currentFrame - slots[slotIdx].frameIndex)
                           : 0;
  }

  void ResetResults() {
    hasValidResult = false;
    lastGpuMs = 0.0;
    resultFrameDelay = 0;
  }
};

struct RenderPassStats {
  const char *name = "";
  bool supportsGpuTiming = true;
  bool executed = false;
  double cpuMs = 0.0;
  bool gpuValid = false;
  double gpuMs = 0.0;
  uint64_t gpuFrameDelay = 0;
  uint64_t drawCalls = 0;
  uint64_t triangles = 0;
};

struct ProfilerMemoryInfo {
  bool processMemoryAvailable = false;
  uint64_t processRssBytes = 0;
  uint64_t processPeakRssBytes = 0;
  bool systemMemoryAvailable = false;
  uint64_t systemTotalBytes = 0;
  uint64_t systemAvailableBytes = 0;
};

struct ProfilerFrameData {
  uint64_t frameIndex = 0;
  double totalFrameMs = 0.0;
  double cpuWorkMs = 0.0;
  double presentAndWaitMs = 0.0;
  double sceneUpdateMs = 0.0;
  double sceneDraw2DMs = 0.0;
  double rendererCpuMs = 0.0;
  double engineToolsUiMs = 0.0;

  int physicsUpdateCalls = 0;
  double physicsUpdateMs = 0.0;
  double bulletStepMs = 0.0;
  bool physicsDebugExecuted = false;
  double physicsDebugMs = 0.0;
  uint64_t physicsDebugDrawCalls = 0;
  uint64_t physicsDebugTriangles = 0;

  double lightingGatherCpuMs = 0.0;
  int lightsInScene = 0;
  int lightsEnabled = 0;
  int lightsGathered = 0;
  int lightsSkippedOverLimit = 0;

  double weatherUpdateCpuMs = 0.0;
  double windUpdateCpuMs = 0.0;
  uint64_t vegetationDrawCalls = 0;
  uint64_t vegetationTriangles = 0;

  bool gpuTimerSupported = false;
  bool gpuFrameValid = false;
  double rendererGpuMs = 0.0;
  uint64_t maxGpuFrameDelay = 0;

  uint64_t totalDrawCalls = 0;
  uint64_t totalTriangles = 0;
  uint64_t rendererDrawCalls = 0;
  uint64_t rendererTriangles = 0;
  uint64_t scene2DDrawCalls = 0;
  uint64_t scene2DTriangles = 0;
  uint64_t engineToolsDrawCalls = 0;
  uint64_t engineToolsTriangles = 0;

  std::array<RenderPassStats, static_cast<size_t>(RenderPassId::Count)> passes{};
};

class Profiler {
public:
  using Clock = std::chrono::steady_clock;

  static Profiler &Get();

  void SetEnabled(bool enabled);
  bool IsEnabled() const { return m_enabled; }

  void InitGpuQueries();
  void ShutdownGpuQueries();
  bool IsGpuTimerSupported() const { return m_gpuTimerSupported; }

  void BeginFrame();
  void EndFrame();

  void SetPaused(bool paused) { m_paused = paused; }
  bool IsPaused() const { return m_paused; }
  void ClearHistory();
  void ResetStats();

  // Subsystem CPU timing recorders
  void RecordSceneUpdate(double ms) { m_current.sceneUpdateMs = ms; }
  void RecordSceneDraw2D(double ms, uint64_t draws, uint64_t tris) {
    m_current.sceneDraw2DMs = ms;
    m_current.scene2DDrawCalls = draws;
    m_current.scene2DTriangles = tris;
  }
  void RecordRendererCpu(double ms, uint64_t draws, uint64_t tris) {
    m_current.rendererCpuMs = ms;
    m_current.rendererDrawCalls = draws;
    m_current.rendererTriangles = tris;
  }
  void AddEngineToolsUiTime(double ms) { m_current.engineToolsUiMs += ms; }
  void RecordEngineToolsDraws(uint64_t draws, uint64_t tris) {
    m_current.engineToolsDrawCalls = draws;
    m_current.engineToolsTriangles = tris;
  }
  void RecordCpuWorkMs(double ms) { m_current.cpuWorkMs = ms; }
  void RecordPresentAndWaitMs(double ms) { m_current.presentAndWaitMs = ms; }

  void AddPhysicsUpdate(double totalMs, double bulletStepMs) {
    m_current.physicsUpdateCalls++;
    m_current.physicsUpdateMs += totalMs;
    m_current.bulletStepMs += bulletStepMs;
  }
  void RecordPhysicsDebug(double ms, uint64_t drawCalls = 0,
                          uint64_t triangles = 0) {
    m_current.physicsDebugExecuted = true;
    m_current.physicsDebugMs += ms;
    m_current.physicsDebugDrawCalls += drawCalls;
    m_current.physicsDebugTriangles += triangles;
  }
  void RecordLightingGather(double ms, int totalLights, int enabledLights,
                            int gatheredLights, int skippedLights) {
    m_current.lightingGatherCpuMs = ms;
    m_current.lightsInScene = totalLights;
    m_current.lightsEnabled = enabledLights;
    m_current.lightsGathered = gatheredLights;
    m_current.lightsSkippedOverLimit = skippedLights;
  }
  void RecordEnvironmentMetrics(double weatherCpuMs, double windCpuMs,
                                uint64_t vegDraws, uint64_t vegTris) {
    m_current.weatherUpdateCpuMs = weatherCpuMs;
    m_current.windUpdateCpuMs = windCpuMs;
    m_current.vegetationDrawCalls = vegDraws;
    m_current.vegetationTriangles = vegTris;
  }

  // Render pass instrumentation (CPU + GPU + draw/tri deltas)
  void BeginRenderPass(RenderPassId passId);
  void EndRenderPass(RenderPassId passId);

  // Low-level render stats helpers (wraps rlgl counters)
  static void GetCurrentRenderStats(uint64_t &outDraws, uint64_t &outTris);

  // Memory sampling (throttled every ~500 ms)
  void UpdateMemoryInfoIfDue();
  const ProfilerMemoryInfo &GetMemoryInfo() const { return m_memoryInfo; }

  const ProfilerFrameData &GetLastFrame() const { return m_lastCompleted; }

  const RollingHistoryBuffer<300> &GetFrameTimeHistory() const {
    return m_frameTimeHistory;
  }
  const RollingHistoryBuffer<300> &GetCpuWorkHistory() const {
    return m_cpuWorkHistory;
  }
  const RollingHistoryBuffer<300> &GetGpuTimeHistory() const {
    return m_gpuTimeHistory;
  }
  const RollingHistoryBuffer<300> &GetPhysicsHistory() const {
    return m_physicsHistory;
  }
  const RollingHistoryBuffer<300> &GetRendererCpuHistory() const {
    return m_rendererCpuHistory;
  }
  const RollingHistoryBuffer<300> &GetFpsHistory() const {
    return m_fpsHistory;
  }

  static const char *GetPassName(RenderPassId passId);
  static bool PassSupportsGpuTiming(RenderPassId passId);

private:
  Profiler();
  ~Profiler() = default;

  void PollGpuQueries();
  void QueryProcessMemory();

  bool m_enabled = false;
  bool m_paused = false;
  bool m_frameActive = false;
  bool m_gpuQueriesInitialized = false;
  bool m_gpuTimerSupported = false;

  uint64_t m_frameCounter = 0;
  Clock::time_point m_frameStartTime{};
  Clock::time_point m_lastMemQueryTime{};
  bool m_hasMemQuery = false;

  ProfilerFrameData m_current{};
  ProfilerFrameData m_lastCompleted{};
  ProfilerMemoryInfo m_memoryInfo{};

  // Per-pass active state during current frame
  std::array<Clock::time_point, static_cast<size_t>(RenderPassId::Count)>
      m_passStartTimes{};
  std::array<uint64_t, static_cast<size_t>(RenderPassId::Count)>
      m_passStartDraws{};
  std::array<uint64_t, static_cast<size_t>(RenderPassId::Count)>
      m_passStartTris{};
  std::array<int, static_cast<size_t>(RenderPassId::Count)> m_activeGpuSlot{};
  std::array<GpuQueryRingState, static_cast<size_t>(RenderPassId::Count)>
      m_gpuRings{};

  RollingHistoryBuffer<300> m_frameTimeHistory;
  RollingHistoryBuffer<300> m_cpuWorkHistory;
  RollingHistoryBuffer<300> m_gpuTimeHistory;
  RollingHistoryBuffer<300> m_physicsHistory;
  RollingHistoryBuffer<300> m_rendererCpuHistory;
  RollingHistoryBuffer<300> m_fpsHistory;
};
