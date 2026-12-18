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

#include "PerfStats.h"

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace PerfStats
{

std::atomic<bool> gEnabled{false};
std::atomic<bool> gSampleThisFrame{false};
u64 gEmuMetricTicks[MetricCount] = {};
std::atomic<u64> gCrossCoreMetricTicks[MetricCount];
u64 gJitFrameBlockExecs = 0;
u64 gJitFrameCacheHits = 0;
u64 gJitFrameCacheMisses = 0;
u64 gJitFrameInvalidations = 0;
u64 gJitFrameFlushes = 0;

namespace
{

constexpr size_t HistoryWindow = 60;
constexpr size_t SampleWindow = 15; // 15 sampled frames = 60 wall frames at 1-in-4 sampling

// Lock-free cross-core per-frame accumulators (written from Cores 0/1/2, drained in EndFrame).
std::atomic<u64> gCoreBusyTicks[CoreCount];

std::atomic<bool> gResetRequested{false};
std::atomic<bool> gResetPeaksRequested{false};

// Frame-thread owned state (accessed only in BeginFrame / EndFrame).
u64 gFrameStartTicks = 0;
u64 gLastEndFrameTicks = 0;
bool gFrameActive = false;

u64 gFrameCount = 0;
size_t gHistoryIndex = 0;
size_t gHistoryCount = 0;

size_t gSampleIndex = 0;
size_t gSampleCount = 0;

float gFrameTotalHistoryUs[HistoryWindow] = {};
float gFrameTotalSumUs = 0.0f;

float gMetricHistoryUs[MetricCount][SampleWindow] = {};
float gMetricSumUs[MetricCount] = {};
float gMetricPeakUs[MetricCount] = {};

float gCoreHistoryUs[CoreCount][SampleWindow] = {};
float gCoreSumUs[CoreCount] = {};

float gWallPeriodHistoryUs[HistoryWindow] = {};
float gWallPeriodSumUs = 0.0f;

Snapshot gWorkingSnapshot = {};

u64 gJitTotalBlockExecs = 0;
u64 gJitTotalCacheHits = 0;
u64 gJitTotalCacheMisses = 0;
u64 gJitTotalInvalidations = 0;
u64 gJitTotalFlushes = 0;

// Lock-free seqlock-protected published snapshot.
std::atomic<u32> gSnapshotSeq{0};
Snapshot gPublishedSnapshot = {};

void PublishSnapshot(const Snapshot& snap) noexcept
{
    u32 seq = gSnapshotSeq.load(std::memory_order_relaxed);
    gSnapshotSeq.store(seq + 1, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_release);
    gPublishedSnapshot = snap;
    std::atomic_thread_fence(std::memory_order_release);
    gSnapshotSeq.store(seq + 2, std::memory_order_release);
}

void ClearFrameState() noexcept
{
    gFrameCount = 0;
    gHistoryIndex = 0;
    gHistoryCount = 0;
    gSampleIndex = 0;
    gSampleCount = 0;
    gLastEndFrameTicks = 0;

    std::memset(gFrameTotalHistoryUs, 0, sizeof(gFrameTotalHistoryUs));
    gFrameTotalSumUs = 0.0f;

    std::memset(gMetricHistoryUs, 0, sizeof(gMetricHistoryUs));
    std::memset(gMetricSumUs, 0, sizeof(gMetricSumUs));
    std::memset(gMetricPeakUs, 0, sizeof(gMetricPeakUs));

    std::memset(gCoreHistoryUs, 0, sizeof(gCoreHistoryUs));
    std::memset(gCoreSumUs, 0, sizeof(gCoreSumUs));

    std::memset(gWallPeriodHistoryUs, 0, sizeof(gWallPeriodHistoryUs));
    gWallPeriodSumUs = 0.0f;
    gWorkingSnapshot = {};

    gJitTotalBlockExecs = 0;
    gJitTotalCacheHits = 0;
    gJitTotalCacheMisses = 0;
    gJitTotalInvalidations = 0;
    gJitTotalFlushes = 0;
}

float ClampPct(float v) noexcept
{
    if (v <= 0.0f) return 0.0f;
    if (v > 100.0f) return 100.0f;
    return v;
}

float SanitizeNonNeg(float v) noexcept
{
    return (v <= 0.0f || (v > -0.05f && v < 0.0f)) ? 0.0f : v;
}

void ClassifyBottleneck(const Snapshot& snap, Bottleneck& outBottleneck, float& outPct) noexcept
{
    const float frameAvgUs = snap.Metrics[static_cast<size_t>(Metric::FrameTotal)].AvgUs;
    const float syncAvgUs = snap.Metrics[static_cast<size_t>(Metric::FrameSync)].AvgUs;

    if (frameAvgUs <= 0.001f)
    {
        outBottleneck = Bottleneck::Vsync;
        outPct = 0.0f;
        return;
    }

    // If running at ~60 FPS and spending meaningful time waiting on sync/vsync.
    if (snap.Fps >= 58.5f && syncAvgUs >= 500.0f)
    {
        outBottleneck = Bottleneck::Vsync;
        outPct = ClampPct((syncAvgUs / frameAvgUs) * 100.0f);
        return;
    }

    struct Candidate
    {
        Bottleneck kind;
        float us;
    };

    const Candidate candidates[] = {
        { Bottleneck::Arm9Cpu,     snap.Metrics[static_cast<size_t>(Metric::Arm9Cpu)].AvgUs },
        { Bottleneck::Arm7Cpu,     snap.Metrics[static_cast<size_t>(Metric::Arm7Cpu)].AvgUs },
        { Bottleneck::JitCompile,  snap.Metrics[static_cast<size_t>(Metric::JitCompile)].AvgUs },
        { Bottleneck::Gpu2D,       snap.Metrics[static_cast<size_t>(Metric::Gpu2D)].AvgUs },
        { Bottleneck::Gpu3DRaster, snap.Metrics[static_cast<size_t>(Metric::Gpu3DRaster)].AvgUs
                                 + snap.Metrics[static_cast<size_t>(Metric::Gpu3DGeom)].AvgUs },
        { Bottleneck::Gpu3DDeko,   snap.Metrics[static_cast<size_t>(Metric::GpuDekoSubmit)].AvgUs
                                 + snap.Metrics[static_cast<size_t>(Metric::Gpu3DWait)].AvgUs },
        { Bottleneck::GpuPresent,  snap.Metrics[static_cast<size_t>(Metric::GpuPresent)].AvgUs },
        { Bottleneck::Spu,         snap.Metrics[static_cast<size_t>(Metric::SpuAudio)].AvgUs },
    };

    Bottleneck best = Bottleneck::Vsync;
    float bestUs = syncAvgUs;

    for (const auto& c : candidates)
    {
        if (c.us > bestUs)
        {
            bestUs = c.us;
            best = c.kind;
        }
    }

    outBottleneck = best;
    outPct = ClampPct((bestUs / frameAvgUs) * 100.0f);
}

} // anonymous namespace

void SetEnabled(bool enabled) noexcept
{
    gEnabled.store(enabled, std::memory_order_relaxed);
    if (!enabled)
        gSampleThisFrame.store(false, std::memory_order_relaxed);
}

u64 GetTicks() noexcept
{
#ifdef __SWITCH__
    return armGetSystemTick();
#else
    auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
#endif
}

u64 TicksToNs(u64 ticks) noexcept
{
#ifdef __SWITCH__
    return armTicksToNs(ticks);
#else
    return ticks;
#endif
}

float TicksToUs(u64 ticks) noexcept
{
    return static_cast<float>(TicksToNs(ticks)) * 0.001f;
}

void AddCoreBusyTicks(u32 coreIndex, u64 ticks) noexcept
{
    if (coreIndex < CoreCount)
        gCoreBusyTicks[coreIndex].fetch_add(ticks, std::memory_order_relaxed);
}

void BeginFrame() noexcept
{
    if (!IsEnabled())
    {
        gSampleThisFrame.store(false, std::memory_order_relaxed);
        gFrameActive = false;
        return;
    }

    gSampleThisFrame.store((gFrameCount & 3u) == 0u, std::memory_order_relaxed);
    gFrameStartTicks = GetTicks();
    gFrameActive = true;
}

void EndFrame() noexcept
{
    if (gResetRequested.exchange(false, std::memory_order_acq_rel))
    {
        ClearFrameState();
        for (size_t i = 0; i < MetricCount; ++i)
        {
            gEmuMetricTicks[i] = 0;
            gCrossCoreMetricTicks[i].store(0, std::memory_order_relaxed);
        }
        for (u32 c = 0; c < CoreCount; ++c)
            gCoreBusyTicks[c].store(0, std::memory_order_relaxed);
        gJitFrameBlockExecs = 0;
        gJitFrameCacheHits = 0;
        gJitFrameCacheMisses = 0;
        gJitFrameInvalidations = 0;
        gJitFrameFlushes = 0;
    }

    if (gResetPeaksRequested.exchange(false, std::memory_order_acq_rel))
    {
        std::memset(gMetricPeakUs, 0, sizeof(gMetricPeakUs));
    }

    if (!IsEnabled())
    {
        gFrameActive = false;
        return;
    }

    const u64 endTicks = GetTicks();
    u64 frameTotalTicks = gEmuMetricTicks[static_cast<size_t>(Metric::FrameTotal)];
    gEmuMetricTicks[static_cast<size_t>(Metric::FrameTotal)] = 0;
    if (frameTotalTicks == 0 && gFrameActive && endTicks >= gFrameStartTicks)
    {
        frameTotalTicks = endTicks - gFrameStartTicks;
    }
    gFrameActive = false;

    const u64 wallPeriodTicks = (gLastEndFrameTicks != 0 && endTicks > gLastEndFrameTicks)
        ? (endTicks - gLastEndFrameTicks)
        : frameTotalTicks;
    gLastEndFrameTicks = endTicks;

    const bool sampled = gSampleThisFrame.load(std::memory_order_relaxed);

    ++gFrameCount;

    const size_t slot = gHistoryIndex;
    const bool windowFull = (gHistoryCount == HistoryWindow);
    if (!windowFull)
        ++gHistoryCount;
    gHistoryIndex = (gHistoryIndex + 1) % HistoryWindow;
    const float invWindow = 1.0f / static_cast<float>(gHistoryCount);

    Snapshot& snap = gWorkingSnapshot;
    snap.FrameCount = gFrameCount;

    // Always update FrameTotal, FPS, and wall-clock period every frame.
    const size_t ftIdx = static_cast<size_t>(Metric::FrameTotal);
    const float frameLastUs = TicksToUs(frameTotalTicks);
    if (windowFull)
        gFrameTotalSumUs -= gFrameTotalHistoryUs[slot];
    gFrameTotalHistoryUs[slot] = frameLastUs;
    gFrameTotalSumUs += frameLastUs;
    if (gFrameTotalSumUs < 0.0f)
        gFrameTotalSumUs = 0.0f;
    if (frameLastUs > gMetricPeakUs[ftIdx])
        gMetricPeakUs[ftIdx] = frameLastUs;

    snap.Metrics[ftIdx].LastUs = frameLastUs;
    snap.Metrics[ftIdx].AvgUs = gFrameTotalSumUs * invWindow;
    snap.Metrics[ftIdx].PeakUs = gMetricPeakUs[ftIdx];

    const float frameAvgUs = snap.Metrics[ftIdx].AvgUs;
    snap.InstantFps = (frameLastUs > 1.0f) ? (1000000.0f / frameLastUs) : 0.0f;
    snap.Fps = (frameAvgUs > 1.0f) ? (1000000.0f / frameAvgUs) : 0.0f;

    const float wallPeriodUs = TicksToUs(wallPeriodTicks);
    if (windowFull)
        gWallPeriodSumUs -= gWallPeriodHistoryUs[slot];
    gWallPeriodHistoryUs[slot] = wallPeriodUs;
    gWallPeriodSumUs += wallPeriodUs;
    const float wallPeriodAvgUs = gWallPeriodSumUs * invWindow;
    const float coreDenomUs = std::max(wallPeriodAvgUs, frameAvgUs);

    if (sampled)
    {
        const size_t sSlot = gSampleIndex;
        const bool sFull = (gSampleCount == SampleWindow);
        if (!sFull)
            ++gSampleCount;
        gSampleIndex = (gSampleIndex + 1) % SampleWindow;
        const float invSample = 1.0f / static_cast<float>(gSampleCount);

        for (size_t i = 0; i < MetricCount; ++i)
        {
            const auto m = static_cast<Metric>(i);
            if (m == Metric::FrameTotal || m == Metric::OtherC1)
                continue;

            u64 ticks = 0;
            if (m == Metric::GpuPresent || m == Metric::Gpu3DRaster)
            {
                ticks = gCrossCoreMetricTicks[i].exchange(0, std::memory_order_relaxed);
            }
            else
            {
                ticks = gEmuMetricTicks[i];
                gEmuMetricTicks[i] = 0;
            }

            const float lastUs = TicksToUs(ticks);

            if (sFull)
                gMetricSumUs[i] -= gMetricHistoryUs[i][sSlot];
            gMetricHistoryUs[i][sSlot] = lastUs;
            gMetricSumUs[i] += lastUs;
            if (gMetricSumUs[i] < 0.0f)
                gMetricSumUs[i] = 0.0f;

            if (lastUs > gMetricPeakUs[i])
                gMetricPeakUs[i] = lastUs;

            snap.Metrics[i].LastUs = lastUs;
            snap.Metrics[i].AvgUs = gMetricSumUs[i] * invSample;
            snap.Metrics[i].PeakUs = gMetricPeakUs[i];
        }

        // Compute OtherC1 = unaccounted Core 1 time so 100% of FrameTotal is visible.
        {
            const size_t idx = static_cast<size_t>(Metric::OtherC1);
            gEmuMetricTicks[idx] = 0;

            const float accountedUs =
                snap.Metrics[static_cast<size_t>(Metric::Arm9Cpu)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::Arm7Cpu)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::JitCompile)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::SystemEvents)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::Gpu2DScanline)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::DmaTimers)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::Gpu3DPush)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::Gpu3DWait)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::GpuDekoSubmit)].LastUs +
                snap.Metrics[static_cast<size_t>(Metric::SpuWait)].LastUs;

            const float otherUs = std::max(0.0f, frameLastUs - accountedUs);

            if (sFull)
                gMetricSumUs[idx] -= gMetricHistoryUs[idx][sSlot];
            gMetricHistoryUs[idx][sSlot] = otherUs;
            gMetricSumUs[idx] += otherUs;
            if (gMetricSumUs[idx] < 0.0f)
                gMetricSumUs[idx] = 0.0f;

            if (otherUs > gMetricPeakUs[idx])
                gMetricPeakUs[idx] = otherUs;

            snap.Metrics[idx].LastUs = otherUs;
            snap.Metrics[idx].AvgUs = gMetricSumUs[idx] * invSample;
            snap.Metrics[idx].PeakUs = gMetricPeakUs[idx];
        }

        for (u32 c = 0; c < CoreCount; ++c)
        {
            const u64 ticks = gCoreBusyTicks[c].exchange(0, std::memory_order_relaxed);
            const float busyUs = TicksToUs(ticks);

            if (sFull)
                gCoreSumUs[c] -= gCoreHistoryUs[c][sSlot];
            gCoreHistoryUs[c][sSlot] = busyUs;
            gCoreSumUs[c] += busyUs;

            const float avgBusyUs = gCoreSumUs[c] * invSample;
            snap.CoreUtilPct[c] = (coreDenomUs > 1.0f) ? ClampPct((avgBusyUs / coreDenomUs) * 100.0f) : 0.0f;
        }

        ClassifyBottleneck(snap, snap.ActiveBottleneck, snap.BottleneckPct);
    }
    else
    {
        // Drain any stray cross-core ticks from non-sampled frames without skewing averages.
        gCrossCoreMetricTicks[static_cast<size_t>(Metric::GpuPresent)].store(0, std::memory_order_relaxed);
        gCrossCoreMetricTicks[static_cast<size_t>(Metric::Gpu3DRaster)].store(0, std::memory_order_relaxed);
        for (u32 c = 0; c < CoreCount; ++c)
            gCoreBusyTicks[c].store(0, std::memory_order_relaxed);
    }

    const u64 fExecs = gJitFrameBlockExecs;     gJitFrameBlockExecs = 0;
    const u64 fHits = gJitFrameCacheHits;       gJitFrameCacheHits = 0;
    const u64 fMisses = gJitFrameCacheMisses;   gJitFrameCacheMisses = 0;
    const u64 fInval = gJitFrameInvalidations;  gJitFrameInvalidations = 0;
    const u64 fFlush = gJitFrameFlushes;        gJitFrameFlushes = 0;

    gJitTotalBlockExecs += fExecs;
    gJitTotalCacheHits += fHits;
    gJitTotalCacheMisses += fMisses;
    gJitTotalInvalidations += fInval;
    gJitTotalFlushes += fFlush;

    snap.Jit.FrameBlockExecs = fExecs;
    snap.Jit.FrameCacheHits = fHits;
    snap.Jit.FrameCacheMisses = fMisses;
    snap.Jit.FrameInvalidations = fInval;
    snap.Jit.FrameFlushes = fFlush;

    snap.Jit.BlockExecs = gJitTotalBlockExecs;
    snap.Jit.CacheHits = gJitTotalCacheHits;
    snap.Jit.CacheMisses = gJitTotalCacheMisses;
    snap.Jit.Invalidations = gJitTotalInvalidations;
    snap.Jit.Flushes = gJitTotalFlushes;

    const u64 totalLookups = gJitTotalCacheHits + gJitTotalCacheMisses;
    snap.Jit.CacheHitRatePct = (totalLookups > 0)
        ? ClampPct((static_cast<float>(gJitTotalCacheHits) / static_cast<float>(totalLookups)) * 100.0f)
        : 0.0f;

    PublishSnapshot(snap);
}

void Reset() noexcept
{
    gResetRequested.store(true, std::memory_order_release);
    Snapshot empty = {};
    PublishSnapshot(empty);
}

void ResetPeaks() noexcept
{
    gResetPeaksRequested.store(true, std::memory_order_release);
}

Snapshot GetSnapshot() noexcept
{
    Snapshot copy = {};
    for (;;)
    {
        const u32 seq1 = gSnapshotSeq.load(std::memory_order_acquire);
        if (seq1 & 1u)
            continue;

        std::atomic_thread_fence(std::memory_order_acquire);
        copy = gPublishedSnapshot;
        std::atomic_thread_fence(std::memory_order_acquire);

        const u32 seq2 = gSnapshotSeq.load(std::memory_order_acquire);
        if (seq1 == seq2)
            break;
    }
    return copy;
}

const char* MetricName(Metric metric) noexcept
{
    switch (metric)
    {
        case Metric::FrameTotal:    return "FrameTotal";
        case Metric::FrameSync:     return "FrameSync";
        case Metric::Arm9Cpu:       return "Arm9Cpu";
        case Metric::Arm7Cpu:       return "Arm7Cpu";
        case Metric::JitCompile:    return "JitCompile";
        case Metric::Gpu2D:         return "Gpu2D";
        case Metric::Gpu3DGeom:     return "Gpu3DGeom";
        case Metric::Gpu3DRaster:   return "Gpu3DRaster";
        case Metric::Gpu3DWait:     return "Gpu3DWait";
        case Metric::GpuDekoSubmit: return "GpuDekoSubmit";
        case Metric::SpuAudio:      return "SpuAudio";
        case Metric::GpuPresent:    return "GpuPresent";
        case Metric::SystemEvents:  return "SysEvents";
        case Metric::Gpu2DScanline: return "Gpu2DScan";
        case Metric::DmaTimers:     return "DmaTimers";
        case Metric::Gpu3DPush:     return "Gpu3DPush";
        case Metric::SpuWait:       return "SpuWait";
        case Metric::OtherC1:       return "OtherC1";
        case Metric::Count:         break;
    }
    return "Unknown";
}

const char* BottleneckToString(Bottleneck bottleneck) noexcept
{
    switch (bottleneck)
    {
        case Bottleneck::Vsync:       return "VSYNC / 60FPS";
        case Bottleneck::Arm9Cpu:     return "ARM9 CPU";
        case Bottleneck::Arm7Cpu:     return "ARM7 CPU";
        case Bottleneck::JitCompile:  return "JIT COMPILE";
        case Bottleneck::Gpu2D:       return "GPU2D";
        case Bottleneck::Gpu3DRaster: return "GPU3D RASTER";
        case Bottleneck::Gpu3DDeko:   return "GPU3D DEKO";
        case Bottleneck::GpuPresent:  return "GPU PRESENT";
        case Bottleneck::Spu:         return "SPU";
    }
    return "UNKNOWN";
}

int FormatHudCompact(const Snapshot& snap, char* buf, size_t bufSize) noexcept
{
    if (!buf || bufSize == 0)
        return 0;

    const float frameMs = SanitizeNonNeg(snap.Metrics[static_cast<size_t>(Metric::FrameTotal)].AvgUs * 0.001f);
    return std::snprintf(
        buf, bufSize,
        "FPS: %.1f (%.2f ms) | Limit: %s (%.0f%%) | C0:%.0f%% C1:%.0f%% C2:%.0f%%",
        SanitizeNonNeg(snap.Fps),
        frameMs,
        BottleneckToString(snap.ActiveBottleneck),
        SanitizeNonNeg(snap.BottleneckPct),
        SanitizeNonNeg(snap.CoreUtilPct[0]),
        SanitizeNonNeg(snap.CoreUtilPct[1]),
        SanitizeNonNeg(snap.CoreUtilPct[2])
    );
}

int FormatHudDetailed(const Snapshot& snap, char* buf, size_t bufSize) noexcept
{
    if (!buf || bufSize == 0)
        return 0;

    int written = std::snprintf(
        buf, bufSize,
        "Frame #%" PRIu64 " | FPS: %.1f (inst %.1f) | Limit: %s (%.1f%%)\n"
        "Cores: C0 %.1f%% | C1 %.1f%% | C2 %.1f%%\n"
        "Metric         Avg    Peak | Metric         Avg    Peak\n",
        snap.FrameCount,
        SanitizeNonNeg(snap.Fps),
        SanitizeNonNeg(snap.InstantFps),
        BottleneckToString(snap.ActiveBottleneck),
        SanitizeNonNeg(snap.BottleneckPct),
        SanitizeNonNeg(snap.CoreUtilPct[0]),
        SanitizeNonNeg(snap.CoreUtilPct[1]),
        SanitizeNonNeg(snap.CoreUtilPct[2])
    );

    if (written < 0)
        return written;

    size_t offset = static_cast<size_t>(written);
    if (offset >= bufSize)
        return static_cast<int>(bufSize - 1);

    const size_t half = (MetricCount + 1) / 2;
    for (size_t row = 0; row < half; ++row)
    {
        const size_t leftIdx = row;
        const size_t rightIdx = row + half;
        const auto& sl = snap.Metrics[leftIdx];

        int n = 0;
        if (rightIdx < MetricCount)
        {
            const auto& sr = snap.Metrics[rightIdx];
            n = std::snprintf(
                buf + offset, bufSize - offset,
                "%-11s %6.1f %7.1f | %-11s %6.1f %7.1f\n",
                MetricName(static_cast<Metric>(leftIdx)),
                SanitizeNonNeg(sl.AvgUs), SanitizeNonNeg(sl.PeakUs),
                MetricName(static_cast<Metric>(rightIdx)),
                SanitizeNonNeg(sr.AvgUs), SanitizeNonNeg(sr.PeakUs)
            );
        }
        else
        {
            n = std::snprintf(
                buf + offset, bufSize - offset,
                "%-11s %6.1f %7.1f\n",
                MetricName(static_cast<Metric>(leftIdx)),
                SanitizeNonNeg(sl.AvgUs), SanitizeNonNeg(sl.PeakUs)
            );
        }

        if (n < 0)
            break;
        offset += static_cast<size_t>(n);
        if (offset >= bufSize)
            return static_cast<int>(bufSize - 1);
    }

    int n = std::snprintf(
        buf + offset, bufSize - offset,
        "JIT: exec=%" PRIu64 " (+%" PRIu64 "/f) hit=%.1f%% miss=%" PRIu64 " inval=%" PRIu64 " flush=%" PRIu64,
        snap.Jit.BlockExecs,
        snap.Jit.FrameBlockExecs,
        snap.Jit.CacheHitRatePct,
        snap.Jit.CacheMisses,
        snap.Jit.Invalidations,
        snap.Jit.Flushes
    );
    if (n > 0)
        offset += static_cast<size_t>(n);

    return static_cast<int>(std::min(offset, bufSize - 1));
}

bool DumpReportToFile(const char* path) noexcept
{
    if (!path || path[0] == '\0')
        return false;

    FILE* fp = std::fopen(path, "w");
    if (!fp)
        return false;

    const Snapshot snap = GetSnapshot();
    char buf[2048];
    FormatHudDetailed(snap, buf, sizeof(buf));
    std::fprintf(fp, "%s\n", buf);
    std::fclose(fp);
    return true;
}

} // namespace PerfStats
