#include "main.h"

#include <stdio.h>
#include <dirent.h>
#include <assert.h>
#include <malloc.h>
#include <atomic>

#include <switch.h>

#include "NDS.h"
#include "GPU.h"
#include "GPU2D_Deko.h"
#include "SPU.h"
#include "FrontendUtil.h"
#include "Config.h"
#include "Platform.h"
#include "PerfStats.h"

#include "PlatformConfig.h"

#include "Gfx.h"
#include "BoxGui.h"

#include "Style.h"
#include "Filebrowser.h"
#include "StartMenu.h"
#include "KeyExplanations.h"
#include "SettingsDialog.h"
#include "ROMMetaDatabase.h"
#include "ErrorDialog.h"

#include "mm_vec/mm_vec.h"

#include <string.h>
#include <time.h>

Gfx::Color WallpaperColor = {(u32)0x12151EFF};
Gfx::Color DarkColor = {(u32)0xF0F4FAFF};
Gfx::Color DarkColorTransparent = {(u32)0x1C2130E0};
Gfx::Color WidgetColorBright = {(u32)0x1C2130FF};
Gfx::Color WidgetColorVibrant = {(u32)0x1B7A4EFF};
Gfx::Color SeparatorColor = {(u32)0x2E364DFF};

Gfx::Color HudBgColor = {(u32)0x0E1118DC};
Gfx::Color HudTextColor = {(u32)0xF5F8FFFF};
Gfx::Color PopupDimColor = {(u32)0x06080EC0};

void ApplyTheme(int theme)
{
    switch (theme)
    {
    case 1: // Midnight OLED
        WallpaperColor = {(u32)0x000000FF};
        WidgetColorBright = {(u32)0x111318FF};
        DarkColorTransparent = {(u32)0x0A0C10E8};
        DarkColor = {(u32)0xF5F7FAFF};
        WidgetColorVibrant = {(u32)0x1D5FA7FF};
        SeparatorColor = {(u32)0x222633FF};
        break;
    case 2: // Classic Melon
        WallpaperColor = {(u32)0xE03548FF};
        DarkColor = {(u32)0x292F36FF};
        DarkColorTransparent = {(u32)0x292F36CC};
        WidgetColorBright = {(u32)0xF7FFF7FF};
        WidgetColorVibrant = {(u32)0x3B8224FF};
        SeparatorColor = {(u32)0x909797FF};
        break;
    case 0: // Dark Slate (Default)
    default:
        WallpaperColor = {(u32)0x12151EFF};
        WidgetColorBright = {(u32)0x1C2130FF};
        DarkColorTransparent = {(u32)0x1C2130E0};
        DarkColor = {(u32)0xF0F4FAFF};
        WidgetColorVibrant = {(u32)0x1B7A4EFF};
        SeparatorColor = {(u32)0x2E364DFF};
        break;
    }
}

static char ToastText[128] = "";
static double ToastEndTime = 0.0;

void ShowToast(const char* text)
{
    if (!text) return;
    strncpy(ToastText, text, sizeof(ToastText) - 1);
    ToastText[sizeof(ToastText) - 1] = '\0';
    ToastEndTime = Gfx::AnimationTimestamp + 2.0;
}

static void DrawToast(int screenWidth, int screenHeight)
{
    if (ToastText[0] == '\0' || Gfx::AnimationTimestamp >= ToastEndTime)
        return;

    const float fontSize = TextLineHeight * 0.95f;
    Gfx::Vector2f textSize = Gfx::MeasureText(Gfx::SystemFontStandard, fontSize, ToastText);
    Gfx::Vector2f boxSize = textSize + Gfx::Vector2f{28.f, 16.f};
    Gfx::Vector2f boxPos = {(screenWidth - boxSize.X) * 0.5f, (float)screenHeight - boxSize.Y - 28.f};

    Gfx::DrawRectangle(boxPos, boxSize, HudBgColor);
    Gfx::DrawRectangle({boxPos.X, boxPos.Y + boxSize.Y - 3.f}, {boxSize.X, 3.f}, WidgetColorVibrant);
    Gfx::DrawText(Gfx::SystemFontStandard, boxPos + Gfx::Vector2f{14.f, 8.f}, fontSize, HudTextColor,
        Gfx::align_Left, Gfx::align_Left, ToastText);
}

static bool PsmAvailable = false;

static void DrawStatusPill(int screenWidth)
{
    char statusBuf[64];
    time_t now = time(NULL);
    struct tm* tmInfo = localtime(&now);
    int hour = tmInfo ? tmInfo->tm_hour : 0;
    int min = tmInfo ? tmInfo->tm_min : 0;

    u32 batteryPct = 100;
    if (PsmAvailable && R_SUCCEEDED(psmGetBatteryChargePercentage(&batteryPct)))
        snprintf(statusBuf, sizeof(statusBuf), "%02d:%02d  |  %u%%", hour, min, batteryPct);
    else
        snprintf(statusBuf, sizeof(statusBuf), "%02d:%02d", hour, min);

    const float fontSize = TextLineHeight * 0.85f;
    Gfx::Vector2f textSize = Gfx::MeasureText(Gfx::SystemFontStandard, fontSize, statusBuf);
    Gfx::Vector2f pillSize = textSize + Gfx::Vector2f{20.f, 10.f};
    Gfx::Vector2f pillPos = {(float)screenWidth - pillSize.X - 14.f, (BackButtonHeight - pillSize.Y) * 0.5f};

    Gfx::DrawRectangle(pillPos, pillSize, HudBgColor);
    Gfx::DrawText(Gfx::SystemFontStandard, pillPos + Gfx::Vector2f{10.f, 5.f}, fontSize, HudTextColor,
        Gfx::align_Left, Gfx::align_Left, statusBuf);
}

bool Done = false;
int CurrentUiScreen = uiScreen_Start;

PadState Pad;

namespace Profiler
{

double Sum;

void Clear()
{
    Sum = 0.0;
}

u64 SectionStartTimestamp;

void StartSection()
{
    SectionStartTimestamp = armGetSystemTick();
}

void EndSection()
{
    Sum += armTicksToNs(armGetSystemTick() - SectionStartTimestamp) * 0.000001;
}

}

namespace Overclocking
{

bool UsePCV = false;
bool Available = false;
bool ClkrstInit = false;
bool OverclockApplied = false;
ClkrstSession Session;
bool EmcAvailable = false;
ClkrstSession EmcSession;
bool GpuAvailable = false;
ClkrstSession GpuSession;

void ApplyOverclock(int setting)
{
    if (!Available)
        return;

    const int clockSpeeds[] = { 1020000000, 1224000000, 1581000000, 1785000000, 918000000, 816000000, 714000000 };
    if (setting < 0 || setting >= (int)(sizeof(clockSpeeds) / sizeof(clockSpeeds[0])))
        setting = 0;

    // Do not overwrite external sys-clk clocks when internal OC is stock (0) and was never applied.
    if (setting == 0 && !OverclockApplied)
        return;

    OverclockApplied = (setting != 0);
    printf("applying overclock %d\n", clockSpeeds[setting]);
    if (UsePCV)
    {
        pcvSetClockRate(PcvModule_CpuBus, clockSpeeds[setting]);
    }
    else
    {
        clkrstSetClockRate(&Session, clockSpeeds[setting]);
        bool boosted = (setting >= 1 && setting <= 3);
        bool docked = (appletGetOperationMode() == AppletOperationMode_Console);
        if (EmcAvailable)
            clkrstSetClockRate(&EmcSession, boosted ? 1600000000 : 1331200000);
        if (GpuAvailable)
            clkrstSetClockRate(&GpuSession, docked ? 768000000 : (boosted ? 460800000 : 307200000));
    }
}

void OnAppletHook(AppletHookType hook)
{
    if ((hook == AppletHookType_OnOperationMode
        || hook == AppletHookType_OnPerformanceMode
        || hook == AppletHookType_OnResume
        || hook == AppletHookType_OnExitRequest)
        && Emulation::State == Emulation::emuState_Running)
    {
        ApplyOverclock(Config::SwitchOverclock);
    }
}

void Init()
{
    UsePCV = hosversionBefore(8, 0, 0);
    if (UsePCV)
    {
        Available = R_SUCCEEDED(pcvInitialize());
    }
    else
    {
        ClkrstInit = R_SUCCEEDED(clkrstInitialize());
        if (ClkrstInit)
        {
            Available = R_SUCCEEDED(clkrstOpenSession(&Session, PcvModuleId_CpuBus, 0));
            EmcAvailable = R_SUCCEEDED(clkrstOpenSession(&EmcSession, PcvModuleId_EMC, 0));
            GpuAvailable = R_SUCCEEDED(clkrstOpenSession(&GpuSession, PcvModuleId_GPU, 0));
        }
    }
}

void DeInit()
{
    if (Available)
        ApplyOverclock(0);
    if (UsePCV)
    {
        if (Available)
            pcvExit();
    }
    else
    {
        if (GpuAvailable)
            clkrstCloseSession(&GpuSession);
        if (EmcAvailable)
            clkrstCloseSession(&EmcSession);
        if (Available)
            clkrstCloseSession(&Session);
        if (ClkrstInit)
            clkrstExit();
    }
    Available = false;
    EmcAvailable = false;
    GpuAvailable = false;
    ClkrstInit = false;
    OverclockApplied = false;
}

}

namespace Emulation
{

u64 PlatformKeysHeld;

u32 FramebufferTextures[2][2];
bool NewFrameReady = false;
u32 CurrentFrontBuffer;

const int FrametimeHistogramLen = 120;
int FrametimeHistogramNextValue;
float FrametimeHistogram[FrametimeHistogramLen];

int ScreensVisible, FirstBotScreen;
Gfx::Vector2f ScreenPoints[Frontend::MaxScreenTransforms][4];
BoxGui::Rect BotScreenRect;
int ScreenKinds[Frontend::MaxScreenTransforms];

Thread AudioThread;
Thread EmuThread;

Mutex EmuStateMutex;
CondVar EmuWakeCond;
CondVar EmuPausedCond;
bool EmuThreadShouldRun = false;
bool EmuThreadRunning = false;
bool EmuThreadQuit = false;

struct SharedInputState
{
    u32 KeyMask = 0xFFF;
    bool TouchDown = false;
    u16 TouchX = 0;
    u16 TouchY = 0;
    bool FeedMicNoise = false;
    bool LidClosed = false;
    bool FastForward = false;
};
Mutex InputStateMutex;
SharedInputState LatestInput;
std::atomic<u16> PowerControl9Atomic{0};

int State;
std::atomic<int> StateAtomic;

const int AudioFrameSize = 768 * 2 * sizeof(s16);
AudioDriver AudioDrv;
void* AudMemPool = NULL;

bool TouchHeld;
Gfx::Vector2f TouchCursorVelocity;
Gfx::Vector2f TouchCursorPosition;

bool TouchDown;
int TouchFinalPositionX, TouchFinalPositionY;
float TouchScale;

int MainScreenPosition[3];
int AutoScreenSizing, LastAutoScreenSizing;

HidSixAxisSensorHandle JoyconSixaxisHandles[2];
HidSixAxisSensorHandle ConsoleSixAxisHandle;
HidSixAxisSensorHandle FullKeySixAxisHandle;

float GyroCalibrationUp[3];
float GyroCalibrationRight[3];
float GyroCalibrationForward[3];

bool UseRealTouchscreen;

bool LidClosed;

void RecalibrateGyro(HidSixAxisSensorState& values)
{
    xv3_cpy(GyroCalibrationRight, values.direction.direction[0]);
    xv3_cpy(GyroCalibrationForward, values.direction.direction[1]);
    xv3_cpy(GyroCalibrationUp, values.direction.direction[2]);
    xv_norm(GyroCalibrationUp, GyroCalibrationUp, 3);
    xv_norm(GyroCalibrationRight, GyroCalibrationRight, 3);
    xv_norm(GyroCalibrationForward, GyroCalibrationForward, 3);
}

void EmuThreadPauseAndWait()
{
    mutexLock(&EmuStateMutex);
    EmuThreadShouldRun = false;
    while (EmuThreadRunning)
        condvarWait(&EmuPausedCond, &EmuStateMutex);
    mutexUnlock(&EmuStateMutex);
}

void EmuThreadResume()
{
    if (!Config::ThreadedEmu)
        return;
    mutexLock(&EmuStateMutex);
    EmuThreadShouldRun = true;
    condvarWakeAll(&EmuWakeCond);
    mutexUnlock(&EmuStateMutex);
}

void EmuThreadFunc(void* args)
{
    u64 nextFrameNs = 0;

    while (true)
    {
        mutexLock(&EmuStateMutex);
        while (!EmuThreadShouldRun && !EmuThreadQuit)
        {
            EmuThreadRunning = false;
            condvarWakeAll(&EmuPausedCond);
            condvarWait(&EmuWakeCond, &EmuStateMutex);
            nextFrameNs = 0;
        }
        if (EmuThreadQuit)
        {
            EmuThreadRunning = false;
            condvarWakeAll(&EmuPausedCond);
            mutexUnlock(&EmuStateMutex);
            break;
        }
        EmuThreadRunning = true;
        mutexUnlock(&EmuStateMutex);

        SharedInputState input;
        mutexLock(&InputStateMutex);
        input = LatestInput;
        mutexUnlock(&InputStateMutex);

        if (input.FeedMicNoise)
            Frontend::Mic_FeedNoise();
        else
            Frontend::Mic_FeedSilence();
        NDS::SetKeyMask(input.KeyMask);
        if (input.TouchDown)
            NDS::TouchScreen(input.TouchX, input.TouchY);
        else
            NDS::ReleaseScreen();
        if (input.LidClosed != NDS::IsLidClosed())
            NDS::SetLidClosed(input.LidClosed);

        u64 frameStart = armGetSystemTick();
        NDS::RunFrame();
        u64 frameEnd = armGetSystemTick();
        u64 frameLength = armTicksToNs(frameEnd - frameStart);

        PowerControl9Atomic.store(NDS::PowerControl9, std::memory_order_relaxed);

        FrametimeHistogram[FrametimeHistogramNextValue] = (float)frameLength * 0.000001f;
        FrametimeHistogramNextValue++;
        if (FrametimeHistogramNextValue >= FrametimeHistogramLen)
            FrametimeHistogramNextValue = 0;

        if (Config::LimitFramerate || input.FastForward)
        {
            static const double turboMults[] = { 1.5, 2.0, 3.0, 4.0, 0.0 };
            double mult = 1.0;
            if (input.FastForward)
            {
                int spd = Config::TurboSpeed;
                if (spd < 0 || spd > 4) spd = 1;
                mult = turboMults[spd];
            }
            if (mult > 0.0)
            {
                u64 targetStepNs = (u64)(1000000000.0 / (60.0 * mult));
                u64 nowNs = armTicksToNs(frameEnd);
                if (nextFrameNs == 0 || nowNs > nextFrameNs + targetStepNs * 4)
                    nextFrameNs = nowNs + targetStepNs;
                else
                    nextFrameNs += targetStepNs;

                if (nextFrameNs > nowNs)
                    svcSleepThread(nextFrameNs - nowNs);
            }
            else
            {
                nextFrameNs = 0;
            }
        }
        else
        {
            nextFrameNs = 0;
        }
    }
}

void AudioOutput(void *args)
{
    int state = StateAtomic;

    AudioDriverWaveBuf buffers[2];
    memset(&buffers[0], 0, sizeof(AudioDriverWaveBuf) * 2);
    for (int i = 0; i < 2; i++)
    {
        buffers[i].data_pcm16 = (s16*)AudMemPool;
        buffers[i].size = AudioFrameSize;
        buffers[i].start_sample_offset = i * AudioFrameSize / 2 / sizeof(s16);
        buffers[i].end_sample_offset = buffers[i].start_sample_offset + AudioFrameSize / 2 / sizeof(s16);
    }

    while (state != emuState_Quit)
    {
        while (state != emuState_Running && state != emuState_Quit)
        {
            svcSleepThread(17000000); // a bit more than a frame...
            state = StateAtomic;
        }
        while (state == emuState_Running)
        {
            AudioDriverWaveBuf* refillBuf = NULL;
            for (int i = 0; i < 2; i++)
            {
                if (buffers[i].state == AudioDriverWaveBufState_Free || buffers[i].state == AudioDriverWaveBufState_Done)
                {
                    refillBuf = &buffers[i];
                    break;
                }
            }

            if (refillBuf)
            {
                PerfStats::ScopedCoreTimer coreTimer(0);
                s16* data = (s16*)AudMemPool + refillBuf->start_sample_offset * 2;

                int nSamples = SPU::ReadOutput(data, 768);
                if (nSamples > 0)
                {
                    u32 last = ((u32*)data)[nSamples - 1];
                    while (nSamples < 768)
                        ((u32*)data)[nSamples++] = last;

                    armDCacheFlush(data, nSamples * 2 * sizeof(u16));
                    refillBuf->end_sample_offset = refillBuf->start_sample_offset + nSamples;

                    audrvVoiceAddWaveBuf(&AudioDrv, 0, refillBuf);
                    audrvVoiceStart(&AudioDrv, 0);
                }
            }

            audrvUpdate(&AudioDrv);
            audrenWaitFrame();

            state = StateAtomic;
        }
    }
}

void Init()
{
    NDS::Init();
    GPU::InitRenderer(0);
    GPU::RenderSettings settings{true, 1, false};
    GPU::SetRenderSettings(0, settings);

    for (int j = 0; j < 2; j++)
    {
        for (int i = 0; i < 2; i++)
        {
            FramebufferTextures[j][i] = Gfx::TextureCreateExternal(1024, 768, 
                ((GPU2D::DekoRenderer*)GPU::GPU2D_Renderer.get())->GetFramebuffer(j, i));
        }
    }
    ((GPU2D::DekoRenderer*)GPU::GPU2D_Renderer.get())->SetRenderScale(Config::InternalResolution + 1);

    UpdateScreenLayout();

    const AudioRendererConfig arConfig =
    {
        .output_rate     = AudioRendererOutputRate_48kHz,
        .num_voices      = 4,
        .num_effects     = 0,
        .num_sinks       = 1,
        .num_mix_objs    = 1,
        .num_mix_buffers = 2,
    };

    Result code;
    if (!R_SUCCEEDED(code = audrenInitialize(&arConfig)))
    {
        printf("audren init failed! %d\n", code);
        abort();
    }

    if (!R_SUCCEEDED(code = audrvCreate(&AudioDrv, &arConfig, 2)))
    {
        printf("audrv create failed! %d\n", code);
        abort();
    }

    const int poolSize = (AudioFrameSize * 2 + (AUDREN_MEMPOOL_ALIGNMENT-1)) & ~(AUDREN_MEMPOOL_ALIGNMENT-1);
    AudMemPool = memalign(AUDREN_MEMPOOL_ALIGNMENT, poolSize);

    int mpid = audrvMemPoolAdd(&AudioDrv, AudMemPool, poolSize);
    audrvMemPoolAttach(&AudioDrv, mpid);

    static const u8 sink_channels[] = { 0, 1 };
    audrvDeviceSinkAdd(&AudioDrv, AUDREN_DEFAULT_DEVICE_NAME, 2, sink_channels);

    audrvUpdate(&AudioDrv);

    if (!R_SUCCEEDED(code = audrenStartAudioRenderer()))
        printf("audrv create failed! %d\n", code);

    if (!audrvVoiceInit(&AudioDrv, 0, 2, PcmFormat_Int16, 32823)) // cheating
        printf("failed to create voice\n");

    audrvVoiceSetDestinationMix(&AudioDrv, 0, AUDREN_FINAL_MIX_ID);
    audrvVoiceSetMixFactor(&AudioDrv, 0, 1.0f, 0, 0);
    audrvVoiceSetMixFactor(&AudioDrv, 0, 1.0f, 1, 1);
    audrvVoiceStart(&AudioDrv, 0);

    mutexInit(&EmuStateMutex);
    condvarInit(&EmuWakeCond);
    condvarInit(&EmuPausedCond);
    mutexInit(&InputStateMutex);

    threadCreate(&EmuThread, EmuThreadFunc, nullptr, nullptr, 1024*1024*2, 0x24, 1);
    threadStart(&EmuThread);

    threadCreate(&AudioThread, AudioOutput, nullptr, nullptr, 1024*32, 0x20, 0);
    threadStart(&AudioThread);

    hidGetSixAxisSensorHandles(JoyconSixaxisHandles, 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual);
    hidGetSixAxisSensorHandles(&ConsoleSixAxisHandle, 1, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
    hidGetSixAxisSensorHandles(&FullKeySixAxisHandle, 1, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
    hidStartSixAxisSensor(JoyconSixaxisHandles[0]);
    hidStartSixAxisSensor(JoyconSixaxisHandles[1]);
    hidStartSixAxisSensor(ConsoleSixAxisHandle);
    hidStartSixAxisSensor(FullKeySixAxisHandle);
}

void DeInit()
{
    hidStopSixAxisSensor(JoyconSixaxisHandles[0]);
    hidStopSixAxisSensor(JoyconSixaxisHandles[1]);
    hidStopSixAxisSensor(ConsoleSixAxisHandle);
    hidStopSixAxisSensor(FullKeySixAxisHandle);

    State = emuState_Quit;
    StateAtomic = State;

    mutexLock(&EmuStateMutex);
    EmuThreadShouldRun = false;
    EmuThreadQuit = true;
    condvarWakeAll(&EmuWakeCond);
    mutexUnlock(&EmuStateMutex);

    threadWaitForExit(&EmuThread);
    threadClose(&EmuThread);

    threadWaitForExit(&AudioThread);
    threadClose(&AudioThread);

    GPU::DeInitRenderer();
    NDS::DeInit();

    audrvClose(&AudioDrv);
    audrenExit();

    free(AudMemPool);

    for (u32 j = 0; j < 2; j++)
        for (u32 i = 0; i < 2; i++)
            Gfx::TextureDelete(FramebufferTextures[j][i]);
}

const u32 KeyMappings[] =
{
    HidNpadButton_A,
    HidNpadButton_B,
    HidNpadButton_Minus,
    HidNpadButton_Plus,
    HidNpadButton_Right | HidNpadButton_StickLRight,
    HidNpadButton_Left | HidNpadButton_StickLLeft,
    HidNpadButton_Up | HidNpadButton_StickLUp,
    HidNpadButton_Down | HidNpadButton_StickLDown,
    HidNpadButton_R,
    HidNpadButton_L,
    HidNpadButton_X,
    HidNpadButton_Y,
};

static bool TurboToggled = false;
static bool TurboActive = false;

static u64 GetRapidFireModifierMask(int idx)
{
    static const u64 masks[] = {
        HidNpadButton_ZL, HidNpadButton_ZR, HidNpadButton_L, HidNpadButton_R,
        HidNpadButton_StickL, HidNpadButton_StickR, HidNpadButton_Minus
    };
    if (idx < 0 || idx >= 7) idx = 0;
    return masks[idx];
}

static u64 GetTurboButtonMask(int idx)
{
    static const u64 masks[] = {
        HidNpadButton_ZL, HidNpadButton_ZR, HidNpadButton_StickL,
        HidNpadButton_StickR, HidNpadButton_Minus, 0ULL
    };
    if (idx < 0 || idx >= 6) idx = 1;
    return masks[idx];
}

void UpdateAndDraw(u64& keysDown, u64& keysUp)
{
    bool touchUseCursor = !UseRealTouchscreen;

    if (State == emuState_Running)
    {
        padUpdate(&Pad);
        keysDown = padGetButtonsDown(&Pad);
        keysUp = padGetButtonsUp(&Pad);

        PlatformKeysHeld |= keysDown;
        PlatformKeysHeld &= ~keysUp;

        bool lrHeld = (PlatformKeysHeld & (HidNpadButton_L | HidNpadButton_R)) == (HidNpadButton_L | HidNpadButton_R);
        if (lrHeld && (keysDown & HidNpadButton_Minus))
        {
            Config::PerfHudMode = (Config::PerfHudMode + 1) % 3;
            PerfStats::SetEnabled(Config::PerfHudMode != 0);
        }
        if (lrHeld && (keysDown & HidNpadButton_Y))
        {
            Config::ScreenSwap ^= 1;
            UpdateScreenLayout();
            ShowToast("Screens Swapped");
        }
        if (lrHeld && (keysDown & HidNpadButton_X))
        {
            Config::InternalResolution = (Config::InternalResolution + 1) % 4;
            ((GPU2D::DekoRenderer*)GPU::GPU2D_Renderer.get())->SetRenderScale(Config::InternalResolution + 1);
            Config::Save();
            static const char* resNames[] = {
                "Render Resolution: 1x (256x192)",
                "Render Resolution: 2x (512x384)",
                "Render Resolution: 3x (768x576)",
                "Render Resolution: 4x (1024x768)"
            };
            ShowToast(resNames[Config::InternalResolution]);
        }
        if (lrHeld && (keysDown & HidNpadButton_ZL))
        {
            EmuThreadPauseAndWait();
            char filename[512];
            Frontend::GetSavestateName(1, filename, sizeof(filename));
            bool ok = Frontend::SaveState(filename);
            EmuThreadResume();
            ShowToast(ok ? "Quick Saved (Slot 1)" : "Quick Save Failed");
        }
        if (lrHeld && (keysDown & HidNpadButton_ZR))
        {
            EmuThreadPauseAndWait();
            char filename[512];
            Frontend::GetSavestateName(1, filename, sizeof(filename));
            bool ok = Frontend::LoadState(filename);
            EmuThreadResume();
            ShowToast(ok ? "Quick Loaded (Slot 1)" : "Quick Load Failed");
        }

        if (!lrHeld && (PlatformKeysHeld & (HidNpadButton_ZL|HidNpadButton_ZR)) == (HidNpadButton_ZL|HidNpadButton_ZR))
        {
            SetPause(true);
        }
        else
        {
            u32 rotatedKeyMappings[12];
            memcpy(rotatedKeyMappings, KeyMappings, 12*4);
            switch (Config::ScreenRotation)
            {
            case 0: // nothing needs to be handled
                break;
            case 1: // 90 degrees
                rotatedKeyMappings[4] = KeyMappings[6]; // right -> up
                rotatedKeyMappings[5] = KeyMappings[7]; // left -> down
                rotatedKeyMappings[6] = KeyMappings[5]; // up -> left
                rotatedKeyMappings[7] = KeyMappings[4]; // down -> right

                rotatedKeyMappings[0] = KeyMappings[10]; // X -> A
                rotatedKeyMappings[1] = KeyMappings[0]; // A -> B
                rotatedKeyMappings[10] = KeyMappings[11]; // X -> Y
                rotatedKeyMappings[11] = KeyMappings[1]; // Y -> B
                break;
            case 2: // 180 degrees
                rotatedKeyMappings[4] = KeyMappings[5]; // right -> left
                rotatedKeyMappings[5] = KeyMappings[4]; // left -> right
                rotatedKeyMappings[6] = KeyMappings[7]; // up -> down
                rotatedKeyMappings[7] = KeyMappings[6]; // down -> up

                rotatedKeyMappings[0] = KeyMappings[11]; // Y -> A
                rotatedKeyMappings[1] = KeyMappings[10]; // X -> B
                rotatedKeyMappings[10] = KeyMappings[1]; // B -> X
                rotatedKeyMappings[11] = KeyMappings[0]; // A -> Y
                break;
            case 3: // 270 degrees
                rotatedKeyMappings[4] = KeyMappings[7]; // right -> down
                rotatedKeyMappings[5] = KeyMappings[6]; // left -> up
                rotatedKeyMappings[6] = KeyMappings[4]; // up -> right
                rotatedKeyMappings[7] = KeyMappings[5]; // down -> left

                rotatedKeyMappings[0] = KeyMappings[1]; // A -> B
                rotatedKeyMappings[1] = KeyMappings[11]; // B -> Y
                rotatedKeyMappings[10] = KeyMappings[0]; // X -> A
                rotatedKeyMappings[11] = KeyMappings[10]; // Y -> X
                break;
            }

            HidTouchScreenState touchPosition;
            if (FirstBotScreen != -1)
            {
                Gfx::Vector2f botScreenCenter = BotScreenRect.Position + BotScreenRect.Size * 0.5f;
                if (Config::TouchscreenMode < 2)
                {
                    HidAnalogStickState rstick = padGetStickPos(&Pad, 1);

                    Gfx::Vector2f rstickVec = {(float)rstick.x / JOYSTICK_MAX, -(float)rstick.y / JOYSTICK_MAX};

                    touchUseCursor = true;
                    if (Config::TouchscreenMode == 0) // mouse mode
                    {
                        if (rstickVec.LengthSqr() < 0.1f * 0.1f)
                            TouchCursorVelocity = {0.f, 0.f};
                        else
                            UseRealTouchscreen = false;

                        float maxSpeed = std::max(BotScreenRect.Size.X, BotScreenRect.Size.Y) * 1.5f;
                        TouchCursorVelocity += rstickVec * std::max(BotScreenRect.Size.X, BotScreenRect.Size.Y) * 0.125f;
                        TouchCursorVelocity = TouchCursorVelocity.Clamp({-maxSpeed, -maxSpeed}, {maxSpeed, maxSpeed});

                        // allow for quick turns
                        if ((TouchCursorVelocity.X > 0.f && rstick.x < 0) || (TouchCursorVelocity.X < 0.f && rstick.x > 0))
                            TouchCursorVelocity.X = 0.f;
                        if ((TouchCursorVelocity.Y > 0.f && rstick.y > 0) || (TouchCursorVelocity.Y < 0.f && rstick.y < 0))
                            TouchCursorVelocity.Y = 0.f;
                        TouchCursorPosition += TouchCursorVelocity * Gfx::AnimationTimestep;
                    }
                    else // offset mode
                    {
                        // project ray from screen origin with
                        Gfx::Vector2f direction = rstickVec;
                        Gfx::Vector2f origin = botScreenCenter;

                        if (rstickVec.LengthSqr() < 0.1f * 0.1f)
                        {
                            TouchCursorPosition = origin;
                        }
                        else
                        {
                            UseRealTouchscreen = false;

                            // we project the ray from the center of the bottom screen with the direction of the analog stick
                            // onto the border of the bottom screen so we can calculate the distance
                            float topX = origin.X + direction.X * ((BotScreenRect.Position.Y - origin.Y) / direction.Y);
                            float bottomX = origin.X + direction.X * ((BotScreenRect.Position.Y + BotScreenRect.Size.Y - origin.Y) / direction.Y);
                            float leftY = origin.Y + direction.Y * ((BotScreenRect.Position.X - origin.X) / direction.X);
                            float rightY = origin.Y + direction.Y * ((BotScreenRect.Position.X + BotScreenRect.Size.X - origin.X) / direction.X);

                            Gfx::Vector2f hitPoint;
                            if (topX >= BotScreenRect.Position.X && topX < BotScreenRect.Position.X + BotScreenRect.Size.X)
                                hitPoint = {topX, BotScreenRect.Position.Y};
                            else if (bottomX >= BotScreenRect.Position.X && bottomX < BotScreenRect.Position.X + BotScreenRect.Size.X)
                                hitPoint = {bottomX, BotScreenRect.Position.Y + BotScreenRect.Size.Y};
                            else if (leftY >= BotScreenRect.Position.Y && leftY < BotScreenRect.Position.Y + BotScreenRect.Size.Y)
                                hitPoint = {BotScreenRect.Position.X, leftY};
                            else if (rightY >= BotScreenRect.Position.Y && rightY < BotScreenRect.Position.Y + BotScreenRect.Size.Y)
                                hitPoint = {BotScreenRect.Position.X + BotScreenRect.Size.X, rightY};

                            TouchCursorPosition = origin + rstickVec * sqrtf((hitPoint - origin).LengthSqr());
                        }
                    }
                }
                else
                {
                    touchUseCursor = true;
                    UseRealTouchscreen = false;

                    HidSixAxisSensorState sixaxisValues;
                    u32 styleSet = padGetStyleSet(&Pad);

                    float xAngle, yAngle;
                    if (styleSet & HidNpadStyleTag_NpadHandheld)
                    {
                        hidGetSixAxisSensorStates(ConsoleSixAxisHandle, &sixaxisValues, 1);
                        float up[3];
                        xv3_cpy(up, sixaxisValues.direction.direction[2]);
                        xv_norm(up, up, 3);

                        switch (Config::GlobalRotation)
                        {
                        case 0:
                            xAngle = xv3_dot(up, GyroCalibrationRight);
                            yAngle = xv3_dot(up, GyroCalibrationForward);
                            break;
                        case 1:
                            xAngle = -(xv3_dot(up, GyroCalibrationForward));
                            yAngle = xv3_dot(up, GyroCalibrationRight);
                            break;
                        case 2:
                            xAngle = -(xv3_dot(up, GyroCalibrationRight));
                            yAngle = -(xv3_dot(up, GyroCalibrationForward));
                            break;
                        case 3:
                            xAngle = xv3_dot(up, GyroCalibrationForward);
                            yAngle = -(xv3_dot(up, GyroCalibrationRight));
                            break;
                        }
                    }
                    else
                    {
                        HidSixAxisSensorHandle handle;
                        int preferedPad = Config::LeftHandedMode ? 0 : 1;
                        u32 preferedPadMask = Config::LeftHandedMode ? HidNpadAttribute_IsLeftConnected : HidNpadAttribute_IsRightConnected;
                        if (styleSet & HidNpadStyleTag_NpadFullKey)
                            handle = FullKeySixAxisHandle;
                        else if (padGetAttributes(&Pad) & preferedPadMask)
                            handle = JoyconSixaxisHandles[preferedPad];
                        else
                            handle = JoyconSixaxisHandles[preferedPad ^ 1];
                        hidGetSixAxisSensorStates(handle, &sixaxisValues, 1);

                        float forward[3];
                        xv3_cpy(forward, sixaxisValues.direction.direction[1]);
                        xv_norm(forward, forward, 3);

                        xAngle = xv3_dot(forward, GyroCalibrationRight);
                        yAngle = xv3_dot(forward, GyroCalibrationUp);
                    }

                    TouchCursorPosition = botScreenCenter
                        + Gfx::Vector2f{xAngle / (float)M_PI * 10.f, -yAngle / (float)M_PI * 10.f} * std::max(BotScreenRect.Size.X, BotScreenRect.Size.Y);

                    if (keysDown & (!Config::LeftHandedMode
                        ? HidNpadButton_ZL : HidNpadButton_ZR))
                        RecalibrateGyro(sixaxisValues);
                }

                if (hidGetTouchScreenStates(&touchPosition, 1) && touchPosition.count > 0)
                {
                    touchUseCursor = false;
                    UseRealTouchscreen = true;
                }

                if (TouchCursorPosition.X < BotScreenRect.Position.X)
                {
                    TouchCursorPosition.X = BotScreenRect.Position.X - 1.f;
                    touchUseCursor = false;
                }
                if (TouchCursorPosition.X >= BotScreenRect.Position.X + BotScreenRect.Size.X)
                {
                    TouchCursorPosition.X = BotScreenRect.Position.X + BotScreenRect.Size.X + 1.f;
                    touchUseCursor = false;
                }
                if (TouchCursorPosition.Y < BotScreenRect.Position.Y)
                {
                    TouchCursorPosition.Y = BotScreenRect.Position.Y - 1.f;
                    touchUseCursor = false;
                }
                if (TouchCursorPosition.Y >= BotScreenRect.Position.Y + BotScreenRect.Size.Y)
                {
                    TouchCursorPosition.Y = BotScreenRect.Position.Y + BotScreenRect.Size.Y + 1.f;
                    touchUseCursor = false;
                }
            }
            else
            {
                touchUseCursor = false;
            }

            u32 keyMask = 0xFFF;
            for (int i = 0; i < 12; i++)
                keyMask &= ~(!!(PlatformKeysHeld & rotatedKeyMappings[i]) << i);

            if (Config::RapidFireEnable && (PlatformKeysHeld & GetRapidFireModifierMask(Config::RapidFireModifier)))
            {
                static u32 rfFrameCounter = 0;
                rfFrameCounter++;
                static const u32 rfHalfPeriods[] = { 1, 2, 3 }; // 30Hz (2f), 15Hz (4f), 10Hz (6f)
                int rateIdx = Config::RapidFireRate;
                if (rateIdx < 0 || rateIdx > 2) rateIdx = 1;
                if ((rfFrameCounter / rfHalfPeriods[rateIdx]) & 1)
                {
                    // Pulse A(0), B(1), R(8), L(9), X(10), Y(11) OFF during off-phase
                    keyMask |= (1 << 0) | (1 << 1) | (1 << 8) | (1 << 9) | (1 << 10) | (1 << 11);
                }
            }

            bool feedMicNoise = PlatformKeysHeld & HidNpadButton_StickL;
            if (keysDown & HidNpadButton_StickR)
            {
                switch (Config::ScreenSizing)
                {
                case 0:
                    Config::ScreenSizing = AutoScreenSizing == 0 ? 1 : AutoScreenSizing;
                    break;
                case 1:
                    Config::ScreenSizing = 2;
                    break;
                case 2:
                    Config::ScreenSizing = 1;
                    break;
                case 3:
                    Config::ScreenSizing = AutoScreenSizing == 2 ? 1 : 2;
                    break;
                case 4:
                    Config::ScreenSizing = 5;
                    break;
                case 5:
                    Config::ScreenSizing = 4;
                    break;
                }
                UpdateScreenLayout();
            }

            {
                MainScreenPosition[2] = MainScreenPosition[1];
                MainScreenPosition[1] = MainScreenPosition[0];
                MainScreenPosition[0] = (Config::ThreadedEmu ? PowerControl9Atomic.load(std::memory_order_relaxed) : NDS::PowerControl9) >> 15;
                int guess;
                if (MainScreenPosition[0] == MainScreenPosition[2] &&
                    MainScreenPosition[0] != MainScreenPosition[1])
                {
                    // constant flickering, likely displaying 3D on both screens
                    // TODO: when both screens are used for 2D only...???
                    guess = 0;
                }
                else
                {
                    if (MainScreenPosition[0] == 1)
                        guess = 1;
                    else
                        guess = 2;
                }
                AutoScreenSizing = guess;

                if (AutoScreenSizing != LastAutoScreenSizing)
                {
                    UpdateScreenLayout();
                    LastAutoScreenSizing = AutoScreenSizing;
                }
            }

            if (FirstBotScreen != -1)
            {
                if (!UseRealTouchscreen)
                {
                    u32 touchButtonMask = !Config::LeftHandedMode ? HidNpadButton_ZR : HidNpadButton_ZL;
                    if (Config::TouchscreenClickMode == 0)
                        TouchHeld = PlatformKeysHeld & touchButtonMask;
                    else if (keysDown & touchButtonMask)
                        TouchHeld ^= true;

                    TouchFinalPositionX = (int)(TouchCursorPosition.X * TouchScale);
                    TouchFinalPositionY = (int)(TouchCursorPosition.Y * TouchScale);
                    bool inside = Frontend::GetTouchCoords(TouchFinalPositionX, TouchFinalPositionY);
                    TouchDown = TouchHeld && inside;
                }
                else
                {
                    Gfx::Rotate90Deg(touchPosition.touches[0].x, touchPosition.touches[0].y, touchPosition.touches[0].x, touchPosition.touches[0].y, Config::GlobalRotation);
                    TouchFinalPositionX = (int)(touchPosition.touches[0].x * TouchScale);
                    TouchFinalPositionY = (int)(touchPosition.touches[0].y * TouchScale);
                    bool inside = Frontend::GetTouchCoords(TouchFinalPositionX, TouchFinalPositionY);
                    TouchDown = touchPosition.count > 0 && inside;
                }
            }

            u64 turboMask = GetTurboButtonMask(Config::TurboButton);
            bool fastForward = false;
            if (turboMask != 0)
            {
                if (Config::TurboMode == 0)
                {
                    fastForward = (PlatformKeysHeld & turboMask) != 0;
                }
                else
                {
                    if (keysDown & turboMask)
                    {
                        TurboToggled = !TurboToggled;
                        ShowToast(TurboToggled ? "Turbo ON" : "Turbo OFF");
                    }
                    fastForward = TurboToggled;
                }
            }
            else
            {
                TurboToggled = false;
            }
            TurboActive = fastForward;

            if (Config::ThreadedEmu)
            {
                mutexLock(&InputStateMutex);
                LatestInput.KeyMask = keyMask;
                LatestInput.TouchDown = TouchDown;
                LatestInput.TouchX = (u16)TouchFinalPositionX;
                LatestInput.TouchY = (u16)TouchFinalPositionY;
                LatestInput.FeedMicNoise = feedMicNoise;
                LatestInput.LidClosed = LidClosed;
                LatestInput.FastForward = fastForward;
                mutexUnlock(&InputStateMutex);
            }
            else
            {
                if (feedMicNoise)
                    Frontend::Mic_FeedNoise();
                else
                    Frontend::Mic_FeedSilence();
                NDS::SetKeyMask(keyMask);
                if (TouchDown)
                    NDS::TouchScreen((u16)TouchFinalPositionX, (u16)TouchFinalPositionY);
                else
                    NDS::ReleaseScreen();
                if (LidClosed != NDS::IsLidClosed())
                    NDS::SetLidClosed(LidClosed);

                u64 totalFrameLength = 0;
                do
                {
                    u64 frameStart = armGetSystemTick();
                    NDS::RunFrame();
                    u64 frameLength = armTicksToNs(armGetSystemTick() - frameStart);
                    FrametimeHistogram[FrametimeHistogramNextValue] = (float)frameLength * 0.000001f;
                    FrametimeHistogramNextValue++;
                    if (FrametimeHistogramNextValue >= FrametimeHistogramLen)
                        FrametimeHistogramNextValue = 0;

                    totalFrameLength += frameLength;
                    //svcSleepThread(1000*1000*500);
                } while ((!Config::LimitFramerate || fastForward) && totalFrameLength < 1000000000/60);
            }
        }
    }

    if (State != emuState_Nothing)
    {
        auto* deko2D = (GPU2D::DekoRenderer*)GPU::GPU2D_Renderer.get();
        deko2D->SetRenderScale(Config::InternalResolution + 1);
        int frontBuf = GPU::FrontBuffer;
        Gfx::WaitForFenceReady(deko2D->FramebufferReady[frontBuf]);
        int fbScale = deko2D->GetFramebufferScale(frontBuf);
        if (fbScale < 1) fbScale = 1;
        if (fbScale > 4) fbScale = 4;
        Gfx::SetSampler(((Config::SuperResolution > 0 || Config::Filtering != 0) ? Gfx::sampler_Linear : Gfx::sampler_Nearest) | Gfx::sampler_ClampToEdge);
        Gfx::SetScreenShader(Config::SuperResolution);
        for (int i = 0; i < ScreensVisible; i++)
        {
            Gfx::DrawRectangle(FramebufferTextures[frontBuf][ScreenKinds[i]], 
                ScreenPoints[i][0], ScreenPoints[i][1],
                ScreenPoints[i][2], ScreenPoints[i][3],
                {0.f, 0.f}, {256.f * fbScale, 192.f * fbScale});
        }
        Gfx::SetScreenShader(0);
        Gfx::SignalFence(deko2D->FramebufferPresented[frontBuf]);
    }

    if (State == emuState_Running && touchUseCursor)
    {
        // draw shadow first
        Gfx::DrawText(Gfx::SystemFontNintendoExt,
            TouchCursorPosition + Gfx::Vector2f{2.f, 3.f}, TextLineHeight * 2.f, DarkColorTransparent,
            Gfx::align_Center, Gfx::align_Center,
            TouchDown
                ? GFX_NINTENDOFONT_WII_HAND_HOLD
                : GFX_NINTENDOFONT_WII_HAND);
        Gfx::DrawText(Gfx::SystemFontNintendoExt,
            TouchCursorPosition, TextLineHeight * 2.f, WidgetColorBright,
            Gfx::align_Center, Gfx::align_Center,
            TouchDown
                ? GFX_NINTENDOFONT_WII_HAND_HOLD
                : GFX_NINTENDOFONT_WII_HAND);
    }

    if (Config::ShowPerformanceMetrics && Config::PerfHudMode == 0 && State == emuState_Running)
    {
        Gfx::DrawRectangle({0.f, 0.f}, {4.f*FrametimeHistogramLen, TextLineHeight * 4.f}, HudBgColor);
        float sum = 0.f, max = 0.f, min = infinityf();
        for (int i = 0; i < FrametimeHistogramLen; i++)
        {
            sum += FrametimeHistogram[i];
            max = std::max(max, FrametimeHistogram[i]);
            min = std::min(min, FrametimeHistogram[i]);
        }

        int idx = FrametimeHistogramNextValue;
        for (int i = 0; i < FrametimeHistogramLen; i++)
        {
            float frametime = FrametimeHistogram[idx];
            Gfx::DrawRectangle({i * 3.f, TextLineHeight}, {3.f, frametime / max * TextLineHeight}, HudTextColor);
            idx++;
            if (idx == FrametimeHistogramLen)
                idx = 0;
        }

        float averageFrametime = sum / (float)FrametimeHistogramLen;
        Gfx::DrawText(Gfx::SystemFontStandard, {0.f, 0.f}, TextLineHeight, HudTextColor, "avg: %.2fms min %.2fms max: %.2fms\n\nprof: %.2fms", averageFrametime, min, max, Profiler::Sum);
    }

    if (Config::PerfHudMode > 0 && State == emuState_Running)
    {
        PerfStats::Snapshot snap = PerfStats::GetSnapshot();
        char hudBuf[2048];
        if (Config::PerfHudMode == 1)
            PerfStats::FormatHudCompact(snap, hudBuf, sizeof(hudBuf));
        else
            PerfStats::FormatHudDetailed(snap, hudBuf, sizeof(hudBuf));

        const float hudFontSize = TextLineHeight * (Config::PerfHudMode == 2 ? 0.78f : 0.85f);
        const float hudOffsetY = 8.f;
        Gfx::Vector2f textSize = Gfx::MeasureText(Gfx::SystemFontStandard, hudFontSize, hudBuf);
        Gfx::DrawRectangle({8.f, hudOffsetY}, textSize + Gfx::Vector2f{20.f, 14.f}, HudBgColor);
        Gfx::DrawText(Gfx::SystemFontStandard, {18.f, hudOffsetY + 7.f}, hudFontSize, HudTextColor,
            Gfx::align_Left, Gfx::align_Left, hudBuf);
    }

    if (TurboActive && State == emuState_Running)
    {
        static const char* turboLabels[] = { "TURBO 1.5x", "TURBO 2x", "TURBO 3x", "TURBO 4x", "TURBO MAX" };
        int spd = Config::TurboSpeed;
        if (spd < 0 || spd > 4) spd = 1;
        const char* label = turboLabels[spd];
        int screenW = (Config::GlobalRotation % 2 == 1) ? 720 : 1280;
        const float badgeFont = TextLineHeight * 0.85f;
        Gfx::Vector2f textSize = Gfx::MeasureText(Gfx::SystemFontStandard, badgeFont, label);
        Gfx::Vector2f badgeSize = textSize + Gfx::Vector2f{18.f, 10.f};
        Gfx::Vector2f badgePos = {(float)screenW - badgeSize.X - 12.f, 10.f};
        Gfx::DrawRectangle(badgePos, badgeSize, WidgetColorVibrant);
        Gfx::DrawText(Gfx::SystemFontStandard, badgePos + Gfx::Vector2f{9.f, 5.f}, badgeFont, HudTextColor,
            Gfx::align_Left, Gfx::align_Left, label);
    }

    Profiler::Clear();

    if (State == emuState_Paused)
    {
        // blend down
        Gfx::DrawRectangle({0.f, 0.f}, {1280.f, 1280.f}, PopupDimColor);
    }
}

std::string GetLoadErrorStr(int error)
{
    switch (error)
    {
    case Frontend::Load_BIOS9Missing:
        return "DS ARM9 BIOS was not found or could not be accessed.\nIt should be named bios9.bin and be put into /switch/melonds";
    case Frontend::Load_BIOS9Bad:
        return "DS ARM9 BIOS is not a valid BIOS dump.";

    case Frontend::Load_BIOS7Missing:
        return "DS ARM7 BIOS was not found or could not be accessed.\nIt should be named bios7.bin and be put into /switch/melonds";
    case Frontend::Load_BIOS7Bad:
        return "DS ARM7 BIOS is not a valid BIOS dump.";

    case Frontend::Load_FirmwareMissing:
        return "DS firmware was not found or could not be accessed.\nIt should be named firmware.bin and be put into /switch/melonds";
    case Frontend::Load_FirmwareBad:
        return "DS firmware is not a valid firmware dump.";
    case Frontend::Load_FirmwareNotBootable:
        return "DS firmware is not bootable.";

    case Frontend::Load_DSiBIOS9Missing:
        return "DSi ARM9 BIOS was not found or could not be accessed.\nIt should be named biosdsi9.rom and be put into /switch/melonds";
    case Frontend::Load_DSiBIOS9Bad:
        return "DSi ARM9 BIOS is not a valid BIOS dump.";

    case Frontend::Load_DSiBIOS7Missing:
        return "DSi ARM7 BIOS was not found or could not be accessed.\nIt should be named biosdsi7.rom and be put into /switch/melonds";
    case Frontend::Load_DSiBIOS7Bad:
        return "DSi ARM7 BIOS is not a valid BIOS dump.";

    case Frontend::Load_DSiNANDMissing:
        return "DSi NAND was not found or could not be accessed.\nIt should be named nand.bin and be put into /switch/melonds";
    case Frontend::Load_DSiNANDBad:
        return "DSi NAND is not a valid NAND dump.";

    case Frontend::Load_ROMLoadError:
        return "Failed to load the ROM.";

    default: return "Unknown error during launch; smack Generic/RSDuck/catlover007.";
    }
}

void LoadROM(const char* file)
{
    Overclocking::ApplyOverclock(Config::SwitchOverclock);

    assert(State == emuState_Nothing);
    int res = Frontend::LoadROM(file, 0);
    if (res != Frontend::Load_OK)
    {
        ErrorDialog::Open(GetLoadErrorStr(res));
    }
    else
    {
        State = emuState_Running;
        StateAtomic = State;
        CurrentUiScreen = uiScreen_Start;
        EmuThreadResume();
    }
}

void LoadBIOS()
{
    Overclocking::ApplyOverclock(Config::SwitchOverclock);

    assert(State == emuState_Nothing);
    int res = Frontend::LoadBIOS();
    if (res != Frontend::Load_OK)
    {
        ErrorDialog::Open(GetLoadErrorStr(res));
    }
    else
    {
        State = emuState_Running;
        StateAtomic = State;
        CurrentUiScreen = uiScreen_Start;
        EmuThreadResume();
    }
}

void SetPause(bool pause)
{
    Overclocking::ApplyOverclock(pause ? 0 : Config::SwitchOverclock);

    PlatformKeysHeld = 0;
    assert(State == (pause ? emuState_Running : emuState_Paused));
    if (pause)
        EmuThreadPauseAndWait();
    State = pause ? emuState_Paused : emuState_Running;
    StateAtomic = State;
    if (!pause)
        EmuThreadResume();
}

void Stop()
{
    EmuThreadPauseAndWait();
    Frontend::UnloadROM(Frontend::ROMSlot_NDS);
    Frontend::UnloadROM(Frontend::ROMSlot_GBA);
    NDS::Stop();
    State = emuState_Nothing;
    StateAtomic = State;
}

void Reset()
{
    assert(State != emuState_Running);
    EmuThreadPauseAndWait();
    Frontend::Reset();
    State = emuState_Running;
    StateAtomic = State;
    EmuThreadResume();
}

void DeriveScreenPoints(float* mat, Gfx::Vector2f* points, float scale)
{
    points[0] = {0.f, 0.f};
    points[1] = {256.f, 0.f};
    points[2] = {0.f, 192.f};
    points[3] = {256.f, 192.f};
    for (int i = 0; i < 4; i++)
    {
        Frontend::M23_Transform(mat, points[i].X, points[i].Y);
        points[i] *= scale;
    }
}

void UpdateScreenLayout()
{
    // we use the actual resolution otherwise integer scaling won't work properly
    int screenWidth = 1280;
    int screenHeight = 720;
    if (appletGetOperationMode() == AppletOperationMode_Console)
    {
        screenWidth = 1920;
        screenHeight = 1080;
    }
    TouchScale = screenHeight / 720.f;
    float invTouchScale = 720.f / screenHeight;
    if ((Config::GlobalRotation % 2) == 1)
        std::swap(screenWidth, screenHeight);
    const int screengap[] = {0, 1, 8, 16, 32, 64, 90, 128};
    const float aspectratios[] = {1, (16.f/9.f)/(4.f/3.f)};
    Frontend::SetupScreenLayout(screenWidth, screenHeight,
        Config::ScreenLayout,
        Config::ScreenRotation,
        Config::ScreenSizing == 3 ? AutoScreenSizing : Config::ScreenSizing,
        screengap[Config::ScreenGap],
        Config::IntegerScaling,
        Config::ScreenSwap,
        aspectratios[Config::ScreenAspectTop], aspectratios[Config::ScreenAspectBot]);
    float matrices[Frontend::MaxScreenTransforms][6];
    ScreensVisible = Frontend::GetScreenTransforms(matrices[0], ScreenKinds);
    FirstBotScreen = -1;
    for (int i = 0; i < ScreensVisible; i++)
    {
        DeriveScreenPoints(matrices[i], ScreenPoints[i], invTouchScale);
        if (FirstBotScreen == -1 && ScreenKinds[i] == 1)
        {
            FirstBotScreen = i;
            Gfx::Vector2f lowerBounds = {infinityf(), infinityf()};
            Gfx::Vector2f upperBounds = {-infinityf(), -infinityf()};
            for (int j = 0; j < 4; j++)
            {
                lowerBounds = lowerBounds.Min(ScreenPoints[i][j]);
                upperBounds = upperBounds.Max(ScreenPoints[i][j]);
            }
            BotScreenRect.Position = lowerBounds;
            BotScreenRect.Size = upperBounds - lowerBounds;
        }
    }
}

}

namespace Platform
{
extern char ExecutableDir[];
}

void OnAppletHook(AppletHookType hook, void *param)
{
    if (hook == AppletHookType_OnPerformanceMode || hook == AppletHookType_OnOperationMode)
        Emulation::UpdateScreenLayout();

    Overclocking::OnAppletHook(hook);
}

int main(int argc, const char* argv[])
{
    appletLockExit();

#ifndef NDEBUG
    bool socketInit = R_SUCCEEDED(socketInitializeDefault());
    if (socketInit)
        nxlinkStdio();
#endif

    romfsInit();
    setInitialize();

    padConfigureInput(1, HidNpadStyleSet_NpadFullCtrl);
    padInitializeDefault(&Pad);

    hidInitializeTouchScreen();
    PsmAvailable = R_SUCCEEDED(psmInitialize());

    Gfx::Init();

    Overclocking::Init();

    AppletHookCookie aptCookie;
    appletHook(&aptCookie, OnAppletHook, NULL);

    Config::Load();
    ApplyTheme(Config::UITheme);
    PerfStats::SetEnabled(Config::PerfHudMode != 0);
    strcpy(Config::FirmwarePath, "firmware.bin");
    strcpy(Config::BIOS9Path, "bios9.bin");
    strcpy(Config::BIOS7Path, "bios7.bin");
    strcpy(Config::DSiBIOS9Path, "biosdsi9.rom");
    strcpy(Config::DSiBIOS7Path, "biosdsi7.rom");
    strcpy(Config::DSiFirmwarePath, "firmware_dsi.bin");
    strcpy(Config::DSiNANDPath, "nand.bin");
    strcpy(Config::DSiSDPath, "sd.bin");
    {
        FILE* f = Platform::OpenLocalFile("sd.bin", "rb");
        Config::DSiSDEnable = f != nullptr;
        if (f)
            fclose(f);
    }

    ROMMetaDatabase::Init();
    Filebrowser::Init();
    StartMenu::Init();

    Frontend::Init_ROM();
    Emulation::Init();

    bool argvLoaded = false;

    while (appletMainLoop() && !Done)
    {
        Gfx::StartFrame();

        PerfStats::ScopedCoreTimer core0Timer(0);

        int rotation = Config::GlobalRotation;
        int screenWidth = 1280, screenHeight = 720;
        if ((rotation % 2) == 1)
            std::swap(screenWidth, screenHeight);

        Gfx::PushScissor(0, 0, screenWidth, screenHeight);
        BoxGui::Frame rootFrame{Gfx::Vector2f{(float)screenWidth, (float)screenHeight}};

        u64 keysUp, keysDown;
        if (Emulation::State != Emulation::emuState_Nothing)
        {
            Emulation::UpdateAndDraw(keysDown, keysUp);
        }
        // the way we process input is weird, but we want to poll late
        // so we have to do some gymnastics
        if (Emulation::State != Emulation::emuState_Running)
        {
            padUpdate(&Pad);
            keysDown = padGetButtonsDown(&Pad);
            keysUp = padGetButtonsUp(&Pad);

            HidTouchScreenState uiTouch;
            if (hidGetTouchScreenStates(&uiTouch, 1) && uiTouch.count > 0)
            {
                u32 tx = uiTouch.touches[0].x;
                u32 ty = uiTouch.touches[0].y;
                Gfx::Rotate90Deg(tx, ty, tx, ty, Config::GlobalRotation);
                BoxGui::FeedTouch(true, {(float)tx, (float)ty});
            }
            else
            {
                BoxGui::FeedTouch(false, {0.f, 0.f});
            }
        }
        else
        {
            BoxGui::FeedTouch(false, {0.f, 0.f});
        }

        switch (CurrentUiScreen)
        {
        case uiScreen_Start:
            if (Emulation::State != Emulation::emuState_Running)
                StartMenu::DoGui(rootFrame);
            break;
        case uiScreen_BrowseROM:
            Filebrowser::DoGui(rootFrame);
            break;
        case uiScreen_EmulationSettings:
        case uiScreen_DisplaySettings:
        case uiScreen_InputSettings:
            SettingsDialog::DoGui(rootFrame);
            break;
        }

        if (!argvLoaded && argc == 2)
        {
            Emulation::LoadROM(argv[1]);
            argvLoaded = true;
        }

        if (!BoxGui::HasModalDialog())
            KeyExplanation::DoGui(rootFrame);
        else
            KeyExplanation::Reset();

        if (Emulation::State != Emulation::emuState_Running)
            DrawStatusPill(screenWidth);

        DrawToast(screenWidth, screenHeight);

        BoxGui::Update(rootFrame, keysDown, keysUp);

        Gfx::PopScissor();

        Gfx::EndFrame(Emulation::State == Emulation::emuState_Running
            ? Gfx::Color() : WallpaperColor, rotation);
    }

    Emulation::DeInit();
    Frontend::DeInit_ROM();

    StartMenu::DeInit();
    Filebrowser::DeInit();

    Overclocking::DeInit();

    Config::Save();

    appletUnhook(&aptCookie);

    Gfx::DeInit();

    if (PsmAvailable)
        psmExit();
    setExit();
    romfsExit();

#ifndef NDEBUG
    if (socketInit)
        socketExit();
#endif

    appletUnlockExit();

    return 0;
}