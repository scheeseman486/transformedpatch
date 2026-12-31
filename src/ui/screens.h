#pragma once

#include "ui/state.h"

namespace tl::ui {

void drawMain(Ctx& c);
// The menu beside LAUNCH, over Main.
void drawLaunchMenu(Ctx& c);
void drawDisplay(Ctx& c);
void drawQuality(Ctx& c);
void drawFixes(Ctx& c);
void drawMods(Ctx& c);
void drawControls(Ctx& c);
void drawSettings(Ctx& c);
void drawBindings(Ctx& c);
// Settings › Licences, over the Settings page.
void drawLicences(Ctx& c);
// The racer import's progress and result, over the Mods page.
void drawRacerImport(Ctx& c);
void drawDlssInstall(Ctx& c);
// What has to be answered before anything else, over Main.
void drawNotice(Ctx& c);

const char* languageName(int language);

} // namespace tl::ui
