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

// Internal enabled flag exposed for zero-overhead inline checks.
extern std::atomic<bool> gEnabled;

inline bool IsEnabled() noexcept
{
    return gEnabled.load(std::memory_order_relaxed);
}

void SetEnabled(bool enabled) noexcept;

// High-resolution platform clock helpers.
u64 GetTicks() noexcept;
u64 TicksToNs(u64 ticks) noexcept;
float TicksToUs(u64 ticks) noexcept;

// Lock-free metric and core-busy accumulators.
void AddMetricTicks(Metric metric, u64 ticks) noexcept;
void AddCoreBusyTicks(u32 coreIndex, u64 ticks) noexcept;

// Lock-free JIT counters.
void RecordJitBlockExec(u64 count = 1) noexcept;
void RecordJitCacheHit(u64 count = 1) noexcept;
void RecordJitCacheMiss(u64 count = 1) noexcept;
void RecordJitInvalidation(u64 count = 1) noexcept;
void RecordJitFlush(u64 count = 1) noexcept;

// RAII scoped timers.
class ScopedTimer
{
public:
    explicit ScopedTimer(Metric metric) noexcept
        : mMetric(metric), mActive(IsEnabled()), mStartTicks(0)
    {
        if (mActive)
            mStartTicks = GetTicks();
    }

    ~ScopedTimer() noexcept
    {
        if (mActive)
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
        : mCoreIndex(coreIndex), mActive(IsEnabled() && coreIndex < CoreCount), mStartTicks(0)
    {
        if (mActive)
            mStartTicks = GetTicks();
    }

    ~ScopedCoreTimer() noexcept
    {
        if (mActive)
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
