#include "Themes/ThemeManager.h"

#include "OsuConVars.h"

UITheme ThemeManager::getTheme() {
    const std::string val = cv::ui_theme.getString();
    if(val == "neomod") return UITheme::Neomod;
    if(val == "stable") return UITheme::Stable;
    return UITheme::Lazer;
}

bool ThemeManager::isLazer() { return getTheme() == UITheme::Lazer; }
bool ThemeManager::isNeomod() { return getTheme() == UITheme::Neomod; }
bool ThemeManager::isStable() { return getTheme() == UITheme::Stable; }

void ThemeManager::setTheme(const std::string &name) {
    cv::ui_theme.setValue(name);
}

void ThemeManager::setTheme(UITheme theme) {
    switch(theme) {
        case UITheme::Lazer: cv::ui_theme.setValue("lazer"); break;
        case UITheme::Neomod: cv::ui_theme.setValue("neomod"); break;
        case UITheme::Stable: cv::ui_theme.setValue("stable"); break;
    }
}
