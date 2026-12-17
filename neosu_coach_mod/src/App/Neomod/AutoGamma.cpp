#include "AutoGamma.h"

#include "Environment.h"
#include "Logging.h"
#include "OsuConVars.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>

#ifdef MCENGINE_PLATFORM_WINDOWS
#include "WinDebloatDefs.h"
#undef NOGDI  // needed for CreateDCW / DeleteDC / GetDeviceGammaRamp / SetDeviceGammaRamp
#include <windows.h>
#endif

namespace AutoGamma {

#ifdef MCENGINE_PLATFORM_WINDOWS
namespace {

struct GammaState {
    bool isApplied{false};
    bool gameplayActive{false};
    bool hasSavedRamp{false};
    bool loggedMimallocSkip{false};
    f32 lastEffectiveAR{0.0f};
    std::array<wchar_t, CCHDEVICENAME> savedDeviceName{};
    WORD savedRamp[3][256]{};
};

GammaState s_state;

bool isGdiGammaUnsafe() {
    // Calling gdi32!GetDeviceGammaRamp/SetDeviceGammaRamp inside a process with
    // mimalloc-redirect.dll triggers STATUS_HEAP_CORRUPTION (0xC0000374) in
    // mscms.dll -> RtlFreeHeap on Windows 11.
    return GetModuleHandleW(L"mimalloc-redirect.dll") != nullptr;
}

HWND resolveGameHwnd() {
    HWND hwnd = env ? env->getHwnd() : nullptr;
    if(!hwnd) hwnd = GetActiveWindow();
    if(!hwnd) hwnd = GetForegroundWindow();
    return hwnd;
}

std::array<wchar_t, CCHDEVICENAME> resolveCurrentDeviceName() {
    std::array<wchar_t, CCHDEVICENAME> name{};
    if(HWND hwnd = resolveGameHwnd()) {
        if(HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)) {
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof(mi);
            if(GetMonitorInfoW(monitor, &mi)) {
                std::wcsncpy(name.data(), mi.szDevice, name.size() - 1);
                name.back() = L'\0';
            }
        }
    }
    return name;
}

HDC acquireDisplayDC(const wchar_t *deviceName, bool &outCreatedDC) {
    if(deviceName && deviceName[0] != L'\0') {
        if(HDC hdc = CreateDCW(L"DISPLAY", deviceName, nullptr, nullptr)) {
            outCreatedDC = true;
            return hdc;
        }
    }
    outCreatedDC = false;
    return GetDC(nullptr);
}

void releaseDisplayDC(HDC hdc, bool createdDC) {
    if(!hdc) return;
    if(createdDC) {
        DeleteDC(hdc);
    } else {
        ReleaseDC(nullptr, hdc);
    }
}

void fillIdentityRamp(WORD (&ramp)[3][256]) {
    for(int i = 0; i < 256; i++) {
        const WORD w = static_cast<WORD>((static_cast<double>(i) / 255.0) * 65535.0);
        ramp[0][i] = ramp[1][i] = ramp[2][i] = w;
    }
}

void restoreSavedRamp() {
    if(!s_state.isApplied) return;

    bool createdDC = false;
    if(HDC hdc = acquireDisplayDC(s_state.savedDeviceName.data(), createdDC)) {
        if(!SetDeviceGammaRamp(hdc, s_state.savedRamp)) {
            debugLog("AutoGamma: SetDeviceGammaRamp restore failed (err={})", GetLastError());
        }
        releaseDisplayDC(hdc, createdDC);
    }

    s_state.isApplied = false;
    s_state.hasSavedRamp = false;
    s_state.savedDeviceName.fill(L'\0');
}

void buildGammaSlaveRamp(WORD (&ramp)[3][256], f32 gamma, f32 brightness, f32 contrast) {
    const double gVal = std::max(0.1, static_cast<double>(gamma));
    const double cVal = static_cast<double>(contrast) / 100.0;
    const double bVal = static_cast<double>(brightness) / 255.0;
    for(int i = 0; i < 256; i++) {
        const double x = static_cast<double>(i) / 255.0;
        const double g = std::pow(x, 1.0 / gVal);
        const double c = (g - 0.5) * cVal + 0.5;
        const double v = std::clamp(c + bVal, 0.0, 1.0);
        const WORD w = static_cast<WORD>(v * 65535.0);
        ramp[0][i] = ramp[1][i] = ramp[2][i] = w;
    }
}

}  // namespace

void applyForGameplay(f32 effectiveAR) {
    s_state.gameplayActive = true;
    s_state.lastEffectiveAR = effectiveAR;

    if(isGdiGammaUnsafe()) {
        if(!s_state.loggedMimallocSkip) {
            s_state.loggedMimallocSkip = true;
            debugLog("AutoGamma: skipped because mimalloc-redirect.dll is loaded (avoids Windows GDI heap corruption)");
        }
        return;
    }

    const bool focused = env ? env->winFocused() : true;
    const bool shouldApply =
        focused && cv::auto_gamma_enable.getBool() && (effectiveAR + 0.005f >= cv::auto_gamma_ar_threshold.getFloat());
    if(!shouldApply) {
        restoreSavedRamp();
        return;
    }

    const auto currentDevice = resolveCurrentDeviceName();

    // If the window moved to a different monitor while gamma was applied, restore the old monitor first.
    if(s_state.isApplied && std::wcscmp(s_state.savedDeviceName.data(), currentDevice.data()) != 0) {
        restoreSavedRamp();
    }

    bool createdDC = false;
    HDC hdc = acquireDisplayDC(currentDevice.data(), createdDC);
    if(!hdc) {
        debugLog("AutoGamma: failed to acquire display DC");
        return;
    }

    if(!s_state.hasSavedRamp) {
        if(!GetDeviceGammaRamp(hdc, s_state.savedRamp)) {
            debugLog("AutoGamma: GetDeviceGammaRamp failed (err={}), using identity ramp for restore", GetLastError());
            fillIdentityRamp(s_state.savedRamp);
        }
        s_state.savedDeviceName = currentDevice;
        s_state.hasSavedRamp = true;
    }

    WORD ramp[3][256];
    buildGammaSlaveRamp(ramp, cv::auto_gamma_value.getFloat(), cv::auto_gamma_brightness.getFloat(),
                        cv::auto_gamma_contrast.getFloat());

    if(SetDeviceGammaRamp(hdc, ramp)) {
        s_state.isApplied = true;
    } else {
        debugLog("AutoGamma: SetDeviceGammaRamp apply failed (err={})", GetLastError());
        if(!s_state.isApplied) {
            s_state.hasSavedRamp = false;
            s_state.savedDeviceName.fill(L'\0');
        }
    }

    releaseDisplayDC(hdc, createdDC);
}

void restore() {
    s_state.gameplayActive = false;
    restoreSavedRamp();
}

void onFocusChanged(bool focused) {
    if(!focused) {
        restoreSavedRamp();
    } else if(s_state.gameplayActive) {
        applyForGameplay(s_state.lastEffectiveAR);
    }
}

void shutdown() {
    s_state.gameplayActive = false;
    restoreSavedRamp();
}

#else

void applyForGameplay(f32 /*effectiveAR*/) {}
void restore() {}
void onFocusChanged(bool /*focused*/) {}
void shutdown() {}

#endif

}  // namespace AutoGamma
