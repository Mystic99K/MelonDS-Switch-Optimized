/*
    Copyright 2016-2021 Arisotura

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

#ifndef PERFSTATS_H
#define PERFSTATS_H

#include "types.h"
#include <atomic>
#include <cstddef>

namespace PerfStats
{

enum class Metric : u32
{
    FrameTotal = 0,
    FrameSync,
    Arm9Cpu,
    Arm7Cpu,
    JitCompile,
    Gpu2D,
    Gpu3DGeom,
    Gpu3DRaster,
    Gpu3DWait,
    GpuDekoSubmit,
    SpuAudio,
    GpuPresent,
    SystemEvents,
    Gpu2DScanline,
    DmaTimers,
    Gpu3DPush,
    SpuWait,
    OtherC1,
    Count
};

constexpr size_t MetricCount = static_cast<size_t>(Metric::Count);
constexpr u32 CoreCount = 3;

enum class Bottleneck : u32
{
    Vsync = 0,
    Arm9Cpu,
    Arm7Cpu,
    JitCompile,
    Gpu2D,
    Gpu3DRaster,
    Gpu3DDeko,
    GpuPresent,
    Spu
};

struct TimingStat
{
    float LastUs;
    float AvgUs;
    float PeakUs;
};

struct JitCounters
{
    u64 BlockExecs;
    u64 CacheHits;
    u64 CacheMisses;
    u64 Invalidations;
    u64 Flushes;

    u64 FrameBlockExecs;
    u64 FrameCacheHits;
    u64 FrameCacheMisses;
    u64 FrameInvalidations;
    u64 FrameFlushes;

    float CacheHitRatePct;
};

struct Snapshot
{
    u64 FrameCount;
    float Fps;
    float InstantFps;
    TimingStat Metrics[MetricCount];
    JitCounters Jit;
    float CoreUtilPct[CoreCount];
    Bottleneck ActiveBottleneck;
    float BottleneckPct;
};

// Internal state exposed for zero-overhead inline hot-path updates.
extern std::atomic<bool> gEnabled;
extern std::atomic<bool> gSampleThisFrame;
extern u64 gEmuMetricTicks[MetricCount];
extern std::atomic<u64> gCrossCoreMetricTicks[MetricCount];
extern u64 gJitFrameBlockExecs;
extern u64 gJitFrameCacheHits;
extern u64 gJitFrameCacheMisses;
extern u64 gJitFrameInvalidations;
extern u64 gJitFrameFlushes;

inline bool IsEnabled() noexcept
{
    return gEnabled.load(std::memory_order_relaxed);
}

inline bool IsSamplingFrame() noexcept
{
    return gSampleThisFrame.load(std::memory_order_relaxed);
}

void SetEnabled(bool enabled) noexcept;

// High-resolution platform clock helpers.
u64 GetTicks() noexcept;
u64 TicksToNs(u64 ticks) noexcept;
float TicksToUs(u64 ticks) noexcept;

// Metric and core-busy accumulators.
// Single-threaded emu metrics use plain non-atomic accumulation;
// cross-core metrics (GpuPresent, Gpu3DRaster) and CoreBusyTicks remain atomic.
inline void AddMetricTicks(Metric metric, u64 ticks) noexcept
{
    const size_t idx = static_cast<size_t>(metric);
    if (idx >= MetricCount)
        return;

    if (metric == Metric::GpuPresent || metric == Metric::Gpu3DRaster)
        gCrossCoreMetricTicks[idx].fetch_add(ticks, std::memory_order_relaxed);
    else
        gEmuMetricTicks[idx] += ticks;
}

void AddCoreBusyTicks(u32 coreIndex, u64 ticks) noexcept;

// Plain non-atomic JIT counters (emu-thread only, flushed once per frame in EndFrame).
inline void RecordJitBlockExec(u64 count = 1) noexcept
{
    if (IsEnabled())
        gJitFrameBlockExecs += count;
}

inline void RecordJitCacheHit(u64 count = 1) noexcept
{
    if (IsEnabled())
        gJitFrameCacheHits += count;
}

inline void RecordJitCacheMiss(u64 count = 1) noexcept
{
    if (IsEnabled())
        gJitFrameCacheMisses += count;
}

inline void RecordJitInvalidation(u64 count = 1) noexcept
{
    if (IsEnabled())
        gJitFrameInvalidations += count;
}

inline void RecordJitFlush(u64 count = 1) noexcept
{
    if (IsEnabled())
        gJitFrameFlushes += count;
}

#if defined(__GNUC__) || defined(__clang__)
#define PERFSTATS_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define PERFSTATS_UNLIKELY(x) (x)
#endif

// RAII scoped timers (zero CNTVCT_EL0 reads when PerfStats is disabled or on non-sampled frames).
class ScopedTimer
{
public:
    explicit ScopedTimer(Metric metric) noexcept
        : mMetric(metric), mActive(false), mStartTicks(0)
    {
        if (PERFSTATS_UNLIKELY(IsSamplingFrame()))
        {
            mActive = true;
            mStartTicks = GetTicks();
        }
    }

    ~ScopedTimer() noexcept
    {
        if (PERFSTATS_UNLIKELY(mActive))
            AddMetricTicks(mMetric, GetTicks() - mStartTicks);
    }

    ScopedTimer(const ScopedTimer&) = delete;
    ScopedTimer& operator=(const ScopedTimer&) = delete;

private:
    Metric mMetric;
    bool mActive;
    u64 mStartTicks;
};

class ScopedCoreTimer
{
public:
    explicit ScopedCoreTimer(u32 coreIndex) noexcept
        : mCoreIndex(coreIndex), mActive(false), mStartTicks(0)
    {
        if (PERFSTATS_UNLIKELY(IsSamplingFrame() && coreIndex < CoreCount))
        {
            mActive = true;
            mStartTicks = GetTicks();
        }
    }

    ~ScopedCoreTimer() noexcept
    {
        if (PERFSTATS_UNLIKELY(mActive))
            AddCoreBusyTicks(mCoreIndex, GetTicks() - mStartTicks);
    }

    ScopedCoreTimer(const ScopedCoreTimer&) = delete;
    ScopedCoreTimer& operator=(const ScopedCoreTimer&) = delete;

private:
    u32 mCoreIndex;
    bool mActive;
    u64 mStartTicks;
};

// Frame lifecycle.
void BeginFrame() noexcept;
void EndFrame() noexcept;
void Reset() noexcept;
void ResetPeaks() noexcept;

// Thread-safe lock-free POD snapshot retrieval.
Snapshot GetSnapshot() noexcept;

// Formatting & reporting helpers.
const char* MetricName(Metric metric) noexcept;
const char* BottleneckToString(Bottleneck bottleneck) noexcept;
int FormatHudCompact(const Snapshot& snap, char* buf, size_t bufSize) noexcept;
int FormatHudDetailed(const Snapshot& snap, char* buf, size_t bufSize) noexcept;
bool DumpReportToFile(const char* path = "sdmc:/switch/melonDS/perf_stats.txt") noexcept;

} // namespace PerfStats

#endif // PERFSTATS_H
