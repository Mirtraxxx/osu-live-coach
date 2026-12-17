#pragma once

#include <string>

enum class UITheme {
    Lazer,
    Neomod,
    Stable,
};

class ThemeManager {
   public:
    static UITheme getTheme();
    static bool isLazer();
    static bool isNeomod();
    static bool isStable();
    static void setTheme(const std::string &name);
    static void setTheme(UITheme theme);
};
