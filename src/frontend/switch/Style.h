#ifndef STYLE_H
#define STYLE_H

#include "Gfx.h"

const float TextLineHeight = 20.f;
const float UIRowHeight = TextLineHeight * 4.f;
const float BackButtonHeight = TextLineHeight * 3.f;

extern Gfx::Color WallpaperColor;
extern Gfx::Color DarkColor;
extern Gfx::Color DarkColorTransparent;
extern Gfx::Color WidgetColorBright;
extern Gfx::Color WidgetColorVibrant;
extern Gfx::Color SeparatorColor;

extern Gfx::Color HudBgColor;
extern Gfx::Color HudTextColor;
extern Gfx::Color PopupDimColor;

void ApplyTheme(int theme);

#endif