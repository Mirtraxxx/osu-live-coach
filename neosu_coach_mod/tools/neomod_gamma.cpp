#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <string>

namespace {

using GammaRamp = WORD[3][256];
constexpr DWORD kRampBytes = sizeof(GammaRamp);  // 1536 bytes

HDC acquireDisplayDC(const wchar_t *deviceName, bool &outCreatedDC) {
    if(deviceName && deviceName[0] != L'\0' && std::wcscmp(deviceName, L"__DEFAULT__") != 0) {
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

void fillIdentityRamp(GammaRamp &ramp) {
    for(int i = 0; i < 256; i++) {
        const WORD w = static_cast<WORD>((static_cast<double>(i) / 255.0) * 65535.0);
        ramp[0][i] = ramp[1][i] = ramp[2][i] = w;
    }
}

void buildGammaSlaveRamp(GammaRamp &ramp, double gamma, double brightness, double contrast) {
    const double gVal = std::max(0.1, gamma);
    const double cVal = contrast / 100.0;
    const double bVal = brightness / 255.0;
    for(int i = 0; i < 256; i++) {
        const double x = static_cast<double>(i) / 255.0;
        const double g = std::pow(x, 1.0 / gVal);
        const double c = (g - 0.5) * cVal + 0.5;
        const double v = std::clamp(c + bVal, 0.0, 1.0);
        const WORD w = static_cast<WORD>(v * 65535.0);
        ramp[0][i] = ramp[1][i] = ramp[2][i] = w;
    }
}

bool fileExists(const wchar_t *path) {
    const DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool writeRampAtomically(const wchar_t *path, const GammaRamp &ramp) {
    std::wstring tmpPath(path);
    tmpPath += L".tmp";

    HANDLE hFile = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if(hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    const BOOL ok = WriteFile(hFile, ramp, kRampBytes, &written, nullptr);
    CloseHandle(hFile);

    if(!ok || written != kRampBytes) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    if(!MoveFileExW(tmpPath.c_str(), path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    return true;
}

bool readRampFromFile(const wchar_t *path, GammaRamp &ramp) {
    HANDLE hFile = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if(hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD readBytes = 0;
    const BOOL ok = ReadFile(hFile, ramp, kRampBytes, &readBytes, nullptr);
    CloseHandle(hFile);
    return ok && readBytes == kRampBytes;
}

int handleApply(int argc, wchar_t **argv) {
    if(argc < 7) return 1;

    const wchar_t *deviceName = argv[2];
    const double gamma = std::wcstod(argv[3], nullptr);
    const double brightness = std::wcstod(argv[4], nullptr);
    const double contrast = std::wcstod(argv[5], nullptr);
    const wchar_t *savedRampPath = argv[6];

    bool createdDC = false;
    HDC hdc = acquireDisplayDC(deviceName, createdDC);
    if(!hdc) return 1;

    if(!fileExists(savedRampPath)) {
        GammaRamp savedRamp{};
        if(!GetDeviceGammaRamp(hdc, savedRamp)) {
            fillIdentityRamp(savedRamp);
        }
        writeRampAtomically(savedRampPath, savedRamp);
    }

    GammaRamp ramp{};
    buildGammaSlaveRamp(ramp, gamma, brightness, contrast);
    const BOOL applied = SetDeviceGammaRamp(hdc, ramp);
    releaseDisplayDC(hdc, createdDC);

    return applied ? 0 : 1;
}

int handleRestore(int argc, wchar_t **argv) {
    if(argc < 4) return 1;

    const wchar_t *deviceName = argv[2];
    const wchar_t *savedRampPath = argv[3];

    bool createdDC = false;
    HDC hdc = acquireDisplayDC(deviceName, createdDC);
    if(!hdc) return 1;

    GammaRamp savedRamp{};
    if(!readRampFromFile(savedRampPath, savedRamp)) {
        fillIdentityRamp(savedRamp);
    }

    const BOOL restored = SetDeviceGammaRamp(hdc, savedRamp);
    releaseDisplayDC(hdc, createdDC);

    DeleteFileW(savedRampPath);
    return restored ? 0 : 1;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if(!argv || argc < 2) {
        if(argv) LocalFree(argv);
        return 1;
    }

    int rc = 1;
    if(std::wcscmp(argv[1], L"apply") == 0) {
        rc = handleApply(argc, argv);
    } else if(std::wcscmp(argv[1], L"restore") == 0) {
        rc = handleRestore(argc, argv);
    }
    LocalFree(argv);
    return rc;
}
