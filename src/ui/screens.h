#pragma once

#include "ui/state.h"

namespace tl::ui {

void drawMain(Ctx& c);
void drawGraphics(Ctx& c);
void drawPatch(Ctx& c);
void drawControls(Ctx& c);
void drawSettings(Ctx& c);
void drawBindings(Ctx& c);
// Settings › Licences, over the Settings page.
void drawLicences(Ctx& c);
// The racer import's progress and result, over the Patch page.
void drawRacerImport(Ctx& c);

// "1920 × 1080 · High": Launch's subtitle and the Graphics row on Main.
std::string graphicsSummary(const GameSettings& s);
const char* languageName(int language);

} // namespace tl::ui
