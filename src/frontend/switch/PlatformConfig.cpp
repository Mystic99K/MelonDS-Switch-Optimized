#include "PlatformConfig.h"

namespace Config
{

int GlobalRotation;

int TouchscreenMode;
int TouchscreenClickMode;
int LeftHandedMode;

int ScreenRotation;
int ScreenGap;
int ScreenLayout;
int ScreenSwap;
int ScreenSizing;
int Filtering;
int InternalResolution;
int SuperResolution;
int IntegerScaling;
int ScreenAspectTop;
int ScreenAspectBot;

int SavestateRelocSRAM;

char LastROMFolder[512];

char LastROMPath[5][512];

int SwitchOverclock;

int ConsoleType;
int DirectBoot;

int LimitFramerate;

int ShowPerformanceMetrics;
int PerfHudMode;
int ThreadedEmu;
int UITheme;
int RapidFireEnable;
int RapidFireModifier;
int RapidFireRate;
int TurboButton;
int TurboMode;
int TurboSpeed;

ConfigEntry PlatformConfigFile[] =
{
    {"GlobalRotation",          0, &GlobalRotation,         0, NULL, 0},
    
    {"TouchscreenMode",         0, &TouchscreenMode,        0, NULL, 0},
    {"TouchscreenClickMode",    0, &TouchscreenClickMode,   0, NULL, 0},
    {"LeftHandedMode",          0, &LeftHandedMode,         0, NULL, 0},

    {"SavStaRelocSRAM",         0, &SavestateRelocSRAM,     0, NULL, 0},

    {"ScreenRotation",          0, &ScreenRotation,         0, NULL, 0},
    {"ScreenGap",               0, &ScreenGap,              0, NULL, 0},
    {"ScreenLayout",            0, &ScreenLayout,           0, NULL, 0},
    {"ScreenSwap",              0, &ScreenSwap,             0, NULL, 0},
    {"ScreenSizing",            0, &ScreenSizing,           0, NULL, 0},
    {"Filtering",               0, &Filtering,              1, NULL, 0},
    {"InternalResolution",      0, &InternalResolution,     0, NULL, 0},
    {"SuperResolution",         0, &SuperResolution,        0, NULL, 0},
    {"IntegerScaling",          0, &IntegerScaling,         0, NULL, 0},
    {"ScreenAspectTop",         0, &ScreenAspectTop,        0, NULL, 0},
    {"ScreenAspectBot",         0, &ScreenAspectBot,        0, NULL, 0},

    {"LastROMPath0",            1, LastROMPath[0],          0, "",   511},
    {"LastROMPath1",            1, LastROMPath[1],          0, "",   511},
    {"LastROMPath2",            1, LastROMPath[2],          0, "",   511},
    {"LastROMPath3",            1, LastROMPath[3],          0, "",   511},
    {"LastROMPath4",            1, LastROMPath[4],          0, "",   511},

    {"LastROMFolder",           1, LastROMFolder,           0, "/", 511},

    {"SwitchOverclock",         0, &SwitchOverclock,        0, NULL, 0},

    {"ConsoleType",             0, &ConsoleType,            0, NULL, 0},
    {"DirectBoot",              0, &DirectBoot,             1, NULL, 0},

    {"ShowPerformanceMetrics",  0, &ShowPerformanceMetrics, 0, NULL, 0},
    {"PerfHudMode",             0, &PerfHudMode,            0, NULL, 0},
    {"ThreadedEmu",             0, &ThreadedEmu,            1, NULL, 0},
    {"UITheme",                 0, &UITheme,                0, NULL, 0},
    {"RapidFireEnable",         0, &RapidFireEnable,        0, NULL, 0},
    {"RapidFireModifier",       0, &RapidFireModifier,      0, NULL, 0},
    {"RapidFireRate",           0, &RapidFireRate,          1, NULL, 0},
    {"TurboButton",             0, &TurboButton,            1, NULL, 0},
    {"TurboMode",               0, &TurboMode,              0, NULL, 0},
    {"TurboSpeed",              0, &TurboSpeed,             1, NULL, 0},

    {"LimitFramerate",          0, &LimitFramerate,         1, NULL, 0},

    {"", -1, NULL, 0, NULL, 0}
};

}