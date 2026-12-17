// Application look: Fusion style with a dark or a light palette and one style sheet (8 px spacing grid, 4 px radius).
#pragma once
#include <string>
class QApplication;
// mode: "auto" (follow the system colour scheme, switching live), "dark" or "light". Safe to call again at any time.
void applyTheme(QApplication& app, const std::string& mode);
bool themeIsDark();                 // the scheme in use now
