#include "engine/Profiler.h"
#include "raylib.h"
#include "rlgl.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

extern "C" {
void jugaad_rl_set_render_stats_enabled(bool enabled);
void jugaad_rl_get_render_stats(unsigned long long *outDrawCalls,
                                unsigned long long *outTriangles);
void jugaad_rl_reset_render_stats(void);

bool jugaad_rl_gpu_timer_supported(void);
unsigned int jugaad_rl_gpu_query_create(void);
void jugaad_rl_gpu_query_destroy(unsigned int id);
void jugaad_rl_gpu_query_begin(unsigned int id);
void jugaad_rl_gpu_query_end(void);
bool jugaad_rl_gpu_query_try_read_ns(unsigned int id,
                                     unsigned long long *outNs);
}

Profiler &Profiler::Get() {
  static Profiler instance;
  return instance;
}

Profiler::Profiler() { m_activeGpuSlot.fill(-1); }

const char *Profiler::GetPassName(RenderPassId passId) {
  switch (passId) {
  case RenderPassId::ShadowMap:
    return "Shadow Map";
  case RenderPassId::SkyAndLightingPrep:
    return "Sky & Lighting Prep";
  case RenderPassId::PlanarReflection:
    return "Planar Reflection";
  case RenderPassId::MainOpaqueWorld:
    return "Main Opaque World";
  case RenderPassId::VolumetricClouds:
    return "Volumetric Clouds";
  case RenderPassId::TransparentExtra3D:
    return "Transparent / Extra 3D";
  case RenderPassId::Debug3D:
    return "Physics / Tools Debug 3D";
  case RenderPassId::VolumetricFog:
    return "Volumetric Fog";
  case RenderPassId::FinalComposition:
    return "Final Composition";
  default:
    return "Unknown";
  }
}

bool Profiler::PassSupportsGpuTiming(RenderPassId passId) {
  return passId != RenderPassId::SkyAndLightingPrep;
}

void Profiler::SetEnabled(bool enabled) {
  if (m_enabled == enabled)
    return;
  m_enabled = enabled;
  jugaad_rl_set_render_stats_enabled(enabled);
  if (enabled) {
    jugaad_rl_reset_render_stats();
  } else {
    m_frameActive = false;
  }
}

void Profiler::InitGpuQueries() {
  if (m_gpuQueriesInitialized || !IsWindowReady()) {
    return;
  }

  m_gpuTimerSupported = jugaad_rl_gpu_timer_supported();
  if (m_gpuTimerSupported) {
    for (size_t p = 0; p < static_cast<size_t>(RenderPassId::Count); ++p) {
      if (!PassSupportsGpuTiming(static_cast<RenderPassId>(p)))
        continue;
      for (size_t s = 0; s < GpuQueryRingState::kSlots; ++s) {
        m_gpuRings[p].slots[s].queryId = jugaad_rl_gpu_query_create();
        m_gpuRings[p].slots[s].inFlight = false;
        m_gpuRings[p].slots[s].frameIndex = 0;
      }
      m_gpuRings[p].ResetResults();
    }
  }
  m_gpuQueriesInitialized = true;
}

void Profiler::ShutdownGpuQueries() {
  if (!m_gpuQueriesInitialized)
    return;

  for (size_t p = 0; p < static_cast<size_t>(RenderPassId::Count); ++p) {
    for (size_t s = 0; s < GpuQueryRingState::kSlots; ++s) {
      if (m_gpuRings[p].slots[s].queryId != 0) {
        jugaad_rl_gpu_query_destroy(m_gpuRings[p].slots[s].queryId);
      }
      m_gpuRings[p].slots[s] = {};
    }
    m_gpuRings[p].ResetResults();
  }

  m_gpuTimerSupported = false;
  m_gpuQueriesInitialized = false;
}

void Profiler::PollGpuQueries() {
  if (!m_gpuQueriesInitialized || !m_gpuTimerSupported)
    return;

  for (size_t p = 0; p < static_cast<size_t>(RenderPassId::Count); ++p) {
    if (!PassSupportsGpuTiming(static_cast<RenderPassId>(p)))
      continue;
    auto &ring = m_gpuRings[p];
    // Read oldest completed slots first in chronological order
    int bestSlot = -1;
    uint64_t bestFrame = 0;
    double bestMs = 0.0;
    for (size_t s = 0; s < GpuQueryRingState::kSlots; ++s) {
      const auto &slot = ring.slots[s];
      if (!slot.inFlight || slot.queryId == 0 ||
          slot.frameIndex >= m_frameCounter) {
        continue;
      }
      unsigned long long ns = 0;
      if (jugaad_rl_gpu_query_try_read_ns(slot.queryId, &ns)) {
        const double ms = static_cast<double>(ns) / 1.0e6;
        if (bestSlot == -1 || slot.frameIndex > bestFrame) {
          bestSlot = static_cast<int>(s);
          bestFrame = slot.frameIndex;
          bestMs = ms;
        } else {
          // Older completed slot: retire it
          ring.slots[s].inFlight = false;
        }
      }
    }
    if (bestSlot != -1) {
      ring.MarkCompleted(bestSlot, bestMs, m_frameCounter);
    }
  }
}

void Profiler::BeginFrame() {
  if (!m_enabled)
    return;

  if (!m_gpuQueriesInitialized && IsWindowReady()) {
    InitGpuQueries();
  }

  m_frameCounter++;
  m_frameActive = true;
  m_frameStartTime = Clock::now();
  m_activeGpuSlot.fill(-1);

  jugaad_rl_reset_render_stats();

  m_current = ProfilerFrameData{};
  m_current.frameIndex = m_frameCounter;
  m_current.gpuTimerSupported = m_gpuTimerSupported;

  for (size_t i = 0; i < static_cast<size_t>(RenderPassId::Count); ++i) {
    const RenderPassId id = static_cast<RenderPassId>(i);
    m_current.passes[i].name = GetPassName(id);
    m_current.passes[i].supportsGpuTiming = PassSupportsGpuTiming(id);
    m_current.passes[i].executed = false;
  }

  PollGpuQueries();
  UpdateMemoryInfoIfDue();
}

void Profiler::EndFrame() {
  if (!m_enabled || !m_frameActive)
    return;

  const auto endTime = Clock::now();
  m_current.totalFrameMs =
      std::chrono::duration<double, std::milli>(endTime - m_frameStartTime)
          .count();

  uint64_t totalDraws = 0;
  uint64_t totalTris = 0;
  GetCurrentRenderStats(totalDraws, totalTris);
  m_current.totalDrawCalls = totalDraws;
  m_current.totalTriangles = totalTris;

  // Compute total GPU time from active passes that have completed GPU queries
  double gpuSumMs = 0.0;
  bool anyGpuValid = false;
  uint64_t maxDelay = 0;

  for (size_t i = 0; i < static_cast<size_t>(RenderPassId::Count); ++i) {
    auto &pass = m_current.passes[i];
    if (pass.executed && pass.supportsGpuTiming && m_gpuTimerSupported) {
      const auto &ring = m_gpuRings[i];
      if (ring.hasValidResult) {
        pass.gpuValid = true;
        pass.gpuMs = ring.lastGpuMs;
        pass.gpuFrameDelay = ring.resultFrameDelay;
        gpuSumMs += pass.gpuMs;
        anyGpuValid = true;
        if (pass.gpuFrameDelay > maxDelay) {
          maxDelay = pass.gpuFrameDelay;
        }
      }
    }
  }

  m_current.gpuFrameValid = m_gpuTimerSupported && anyGpuValid;
  m_current.rendererGpuMs = m_current.gpuFrameValid ? gpuSumMs : 0.0;
  m_current.maxGpuFrameDelay = maxDelay;

  m_lastCompleted = m_current;
  m_frameActive = false;

  if (!m_paused) {
    m_frameTimeHistory.Push(static_cast<float>(m_lastCompleted.totalFrameMs));
    m_cpuWorkHistory.Push(static_cast<float>(m_lastCompleted.cpuWorkMs));
    m_gpuTimeHistory.Push(m_lastCompleted.gpuFrameValid
                              ? static_cast<float>(m_lastCompleted.rendererGpuMs)
                              : 0.0f);
    m_physicsHistory.Push(static_cast<float>(m_lastCompleted.physicsUpdateMs));
    m_rendererCpuHistory.Push(
        static_cast<float>(m_lastCompleted.rendererCpuMs));
    const float fps = (m_lastCompleted.totalFrameMs > 0.001)
                          ? static_cast<float>(1000.0 /
                                               m_lastCompleted.totalFrameMs)
                          : 0.0f;
    m_fpsHistory.Push(fps);
  }
}

void Profiler::BeginRenderPass(RenderPassId passId) {
  if (!m_enabled || !m_frameActive)
    return;

  const size_t idx = static_cast<size_t>(passId);
  m_current.passes[idx].executed = true;
  m_passStartTimes[idx] = Clock::now();
  GetCurrentRenderStats(m_passStartDraws[idx], m_passStartTris[idx]);

  m_activeGpuSlot[idx] = -1;
  if (m_gpuQueriesInitialized && m_gpuTimerSupported &&
      PassSupportsGpuTiming(passId)) {
    const int slotIdx = m_gpuRings[idx].TryAcquireSlot(m_frameCounter);
    if (slotIdx >= 0 && m_gpuRings[idx].slots[slotIdx].queryId != 0) {
      jugaad_rl_gpu_query_begin(m_gpuRings[idx].slots[slotIdx].queryId);
      m_activeGpuSlot[idx] = slotIdx;
    }
  }
}

void Profiler::EndRenderPass(RenderPassId passId) {
  if (!m_enabled || !m_frameActive)
    return;

  const size_t idx = static_cast<size_t>(passId);
  if (m_activeGpuSlot[idx] >= 0) {
    rlDrawRenderBatchActive();
    jugaad_rl_gpu_query_end();
    m_gpuRings[idx].MarkSubmitted(m_activeGpuSlot[idx], m_frameCounter);
    m_activeGpuSlot[idx] = -1;
  }

  const auto endTime = Clock::now();
  m_current.passes[idx].cpuMs =
      std::chrono::duration<double, std::milli>(endTime - m_passStartTimes[idx])
          .count();

  uint64_t endDraws = 0;
  uint64_t endTris = 0;
  GetCurrentRenderStats(endDraws, endTris);
  m_current.passes[idx].drawCalls =
      (endDraws >= m_passStartDraws[idx]) ? (endDraws - m_passStartDraws[idx])
                                          : 0;
  m_current.passes[idx].triangles =
      (endTris >= m_passStartTris[idx]) ? (endTris - m_passStartTris[idx]) : 0;
}

void Profiler::GetCurrentRenderStats(uint64_t &outDraws, uint64_t &outTris) {
  unsigned long long d = 0;
  unsigned long long t = 0;
  jugaad_rl_get_render_stats(&d, &t);
  outDraws = static_cast<uint64_t>(d);
  outTris = static_cast<uint64_t>(t);
}

void Profiler::ClearHistory() {
  m_frameTimeHistory.Clear();
  m_cpuWorkHistory.Clear();
  m_gpuTimeHistory.Clear();
  m_physicsHistory.Clear();
  m_rendererCpuHistory.Clear();
  m_fpsHistory.Clear();
}

void Profiler::ResetStats() {
  ClearHistory();
  for (auto &ring : m_gpuRings) {
    ring.ResetResults();
  }
  m_lastCompleted = ProfilerFrameData{};
  m_lastCompleted.gpuTimerSupported = m_gpuTimerSupported;
  for (size_t i = 0; i < static_cast<size_t>(RenderPassId::Count); ++i) {
    const RenderPassId id = static_cast<RenderPassId>(i);
    m_lastCompleted.passes[i].name = GetPassName(id);
    m_lastCompleted.passes[i].supportsGpuTiming = PassSupportsGpuTiming(id);
  }
}

void Profiler::UpdateMemoryInfoIfDue() {
  const auto now = Clock::now();
  if (m_hasMemQuery) {
    const double elapsedMs =
        std::chrono::duration<double, std::milli>(now - m_lastMemQueryTime)
            .count();
    if (elapsedMs < 500.0) {
      return;
    }
  }
  m_lastMemQueryTime = now;
  m_hasMemQuery = true;
  QueryProcessMemory();
}

void Profiler::QueryProcessMemory() {
  m_memoryInfo = ProfilerMemoryInfo{};

#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  if (GetProcessMemoryInfo(GetCurrentProcess(),
                           reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc),
                           sizeof(pmc))) {
    m_memoryInfo.processMemoryAvailable = true;
    m_memoryInfo.processRssBytes = static_cast<uint64_t>(pmc.WorkingSetSize);
    m_memoryInfo.processPeakRssBytes =
        static_cast<uint64_t>(pmc.PeakWorkingSetSize);
  }
  MEMORYSTATUSEX memStatus{};
  memStatus.dwLength = sizeof(memStatus);
  if (GlobalMemoryStatusEx(&memStatus)) {
    m_memoryInfo.systemMemoryAvailable = true;
    m_memoryInfo.systemTotalBytes = static_cast<uint64_t>(memStatus.ullTotalPhys);
    m_memoryInfo.systemAvailableBytes =
        static_cast<uint64_t>(memStatus.ullAvailPhys);
  }
#elif defined(__linux__)
  // Process RSS from /proc/self/statm (fast single-line read)
  if (FILE *statm = std::fopen("/proc/self/statm", "r")) {
    unsigned long sizePages = 0;
    unsigned long residentPages = 0;
    if (std::fscanf(statm, "%lu %lu", &sizePages, &residentPages) == 2) {
      long pageSize = sysconf(_SC_PAGESIZE);
      if (pageSize > 0) {
        m_memoryInfo.processMemoryAvailable = true;
        m_memoryInfo.processRssBytes =
            static_cast<uint64_t>(residentPages) *
            static_cast<uint64_t>(pageSize);
      }
    }
    std::fclose(statm);
  }

  // Peak RSS (VmHWM) from /proc/self/status
  if (FILE *status = std::fopen("/proc/self/status", "r")) {
    char line[256];
    while (std::fgets(line, sizeof(line), status)) {
      unsigned long kb = 0;
      if (std::sscanf(line, "VmHWM: %lu kB", &kb) == 1) {
        m_memoryInfo.processPeakRssBytes = static_cast<uint64_t>(kb) * 1024ULL;
        break;
      }
    }
    std::fclose(status);
  }

  // System RAM from /proc/meminfo
  if (FILE *meminfo = std::fopen("/proc/meminfo", "r")) {
    char line[256];
    bool gotTotal = false;
    bool gotAvail = false;
    while (std::fgets(line, sizeof(line), meminfo)) {
      unsigned long kb = 0;
      if (!gotTotal && std::sscanf(line, "MemTotal: %lu kB", &kb) == 1) {
        m_memoryInfo.systemTotalBytes = static_cast<uint64_t>(kb) * 1024ULL;
        gotTotal = true;
      } else if (!gotAvail &&
                 std::sscanf(line, "MemAvailable: %lu kB", &kb) == 1) {
        m_memoryInfo.systemAvailableBytes = static_cast<uint64_t>(kb) * 1024ULL;
        gotAvail = true;
      }
      if (gotTotal && gotAvail)
        break;
    }
    std::fclose(meminfo);
    m_memoryInfo.systemMemoryAvailable = gotTotal && gotAvail;
  }
#endif
}
