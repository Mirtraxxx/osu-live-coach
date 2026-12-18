#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <string>
#include <type_traits>
#include <vector>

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

constexpr USHORT DRUNKDEER_VID = 0x352D;
constexpr USHORT DRUNKDEER_USAGE_PAGE = 0xFF00;
constexpr USHORT DRUNKDEER_REPORT_LEN = 64;
constexpr DWORD WIN_DIGCF_PRESENT = 0x00000002;
constexpr DWORD WIN_DIGCF_DEVICEINTERFACE = 0x00000010;
constexpr LONG WIN_HIDP_STATUS_SUCCESS = 0x00110000L;

using HDEVINFO_T = HANDLE;

struct SpDeviceInterfaceData {
    DWORD cbSize;
    GUID InterfaceClassGuid;
    DWORD Flags;
    ULONG_PTR Reserved;
};

#pragma pack(push, 8)
struct SpDeviceInterfaceDetailDataW64 {
    DWORD cbSize;
    WCHAR DevicePath[1];
};
#pragma pack(pop)

#pragma pack(push, 1)
struct SpDeviceInterfaceDetailDataW32 {
    DWORD cbSize;
    WCHAR DevicePath[1];
};
#pragma pack(pop)

using SpDeviceInterfaceDetailDataW =
    std::conditional_t<sizeof(void *) == 8, SpDeviceInterfaceDetailDataW64, SpDeviceInterfaceDetailDataW32>;

struct HiddAttributes {
    ULONG Size;
    USHORT VendorID;
    USHORT ProductID;
    USHORT VersionNumber;
};

struct HidpCaps {
    USHORT Usage;
    USHORT UsagePage;
    USHORT InputReportByteLength;
    USHORT OutputReportByteLength;
    USHORT FeatureReportByteLength;
    USHORT Reserved[17];
    USHORT NumberLinkCollectionNodes;
    USHORT NumberInputButtonCaps;
    USHORT NumberInputValueCaps;
    USHORT NumberInputDataIndices;
    USHORT NumberOutputButtonCaps;
    USHORT NumberOutputValueCaps;
    USHORT NumberOutputDataIndices;
    USHORT NumberFeatureButtonCaps;
    USHORT NumberFeatureValueCaps;
    USHORT NumberFeatureDataIndices;
};

struct HidApi {
    HMODULE hidDll{nullptr};
    HMODULE setupDll{nullptr};

    void(__stdcall *pHidD_GetHidGuid)(GUID *HidGuid){nullptr};
    BOOLEAN(__stdcall *pHidD_GetAttributes)(HANDLE HidDeviceObject, HiddAttributes *Attributes){nullptr};
    BOOLEAN(__stdcall *pHidD_GetPreparsedData)(HANDLE HidDeviceObject, void **PreparsedData){nullptr};
    BOOLEAN(__stdcall *pHidD_FreePreparsedData)(void *PreparsedData){nullptr};
    LONG(__stdcall *pHidP_GetCaps)(void *PreparsedData, HidpCaps *Capabilities){nullptr};

    HDEVINFO_T(__stdcall *pSetupDiGetClassDevsW)(const GUID *ClassGuid, PCWSTR Enumerator, HWND hwndParent,
                                                 DWORD Flags){nullptr};
    BOOL(__stdcall *pSetupDiEnumDeviceInterfaces)(HDEVINFO_T DeviceInfoSet, void *DeviceInfoData,
                                                  const GUID *InterfaceClassGuid, DWORD MemberIndex,
                                                  SpDeviceInterfaceData *DeviceInterfaceData){nullptr};
    BOOL(__stdcall *pSetupDiGetDeviceInterfaceDetailW)(HDEVINFO_T DeviceInfoSet,
                                                      SpDeviceInterfaceData *DeviceInterfaceData,
                                                      SpDeviceInterfaceDetailDataW *DeviceInterfaceDetailData,
                                                      DWORD DeviceInterfaceDetailDataSize, DWORD *RequiredSize,
                                                      void *DeviceInfoData){nullptr};
    BOOL(__stdcall *pSetupDiDestroyDeviceInfoList)(HDEVINFO_T DeviceInfoSet){nullptr};

    bool load() {
        this->hidDll = LoadLibraryW(L"hid.dll");
        this->setupDll = LoadLibraryW(L"setupapi.dll");
        if(!this->hidDll || !this->setupDll) {
            unload();
            return false;
        }

        auto loadProc = [](HMODULE mod, const char *name, auto &fnOut) -> bool {
            fnOut = reinterpret_cast<std::remove_reference_t<decltype(fnOut)>>(GetProcAddress(mod, name));
            return fnOut != nullptr;
        };

        const bool ok =
            loadProc(this->hidDll, "HidD_GetHidGuid", this->pHidD_GetHidGuid) &&
            loadProc(this->hidDll, "HidD_GetAttributes", this->pHidD_GetAttributes) &&
            loadProc(this->hidDll, "HidD_GetPreparsedData", this->pHidD_GetPreparsedData) &&
            loadProc(this->hidDll, "HidD_FreePreparsedData", this->pHidD_FreePreparsedData) &&
            loadProc(this->hidDll, "HidP_GetCaps", this->pHidP_GetCaps) &&
            loadProc(this->setupDll, "SetupDiGetClassDevsW", this->pSetupDiGetClassDevsW) &&
            loadProc(this->setupDll, "SetupDiEnumDeviceInterfaces", this->pSetupDiEnumDeviceInterfaces) &&
            loadProc(this->setupDll, "SetupDiGetDeviceInterfaceDetailW", this->pSetupDiGetDeviceInterfaceDetailW) &&
            loadProc(this->setupDll, "SetupDiDestroyDeviceInfoList", this->pSetupDiDestroyDeviceInfoList);

        if(!ok) {
            unload();
            return false;
        }
        return true;
    }

    void unload() {
        if(this->hidDll) {
            FreeLibrary(this->hidDll);
            this->hidDll = nullptr;
        }
        if(this->setupDll) {
            FreeLibrary(this->setupDll);
            this->setupDll = nullptr;
        }
    }
};

int handleFindDrunkDeer() {
    HidApi api;
    if(!api.load()) return 1;

    GUID hidGuid{};
    api.pHidD_GetHidGuid(&hidGuid);

    HDEVINFO_T devInfo =
        api.pSetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, WIN_DIGCF_PRESENT | WIN_DIGCF_DEVICEINTERFACE);
    if(devInfo == INVALID_HANDLE_VALUE) {
        api.unload();
        return 1;
    }

    std::wstring matchedPath;
    SpDeviceInterfaceData ifData{};
    ifData.cbSize = sizeof(SpDeviceInterfaceData);

    for(DWORD idx = 0; api.pSetupDiEnumDeviceInterfaces(devInfo, nullptr, &hidGuid, idx, &ifData); ++idx) {
        DWORD reqSize = 0;
        api.pSetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, nullptr, 0, &reqSize, nullptr);
        if(reqSize < sizeof(SpDeviceInterfaceDetailDataW) || reqSize > 4096) continue;

        std::vector<std::uint8_t> buf(reqSize, 0);
        auto *detail = reinterpret_cast<SpDeviceInterfaceDetailDataW *>(buf.data());
        detail->cbSize = sizeof(SpDeviceInterfaceDetailDataW);
        if(!api.pSetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, detail, reqSize, nullptr, nullptr)) continue;

        HANDLE probe =
            CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if(probe == INVALID_HANDLE_VALUE) continue;

        bool match = false;
        HiddAttributes attrs{};
        attrs.Size = sizeof(HiddAttributes);
        if(api.pHidD_GetAttributes(probe, &attrs) && attrs.VendorID == DRUNKDEER_VID) {
            void *ppData = nullptr;
            if(api.pHidD_GetPreparsedData(probe, &ppData) && ppData != nullptr) {
                HidpCaps caps{};
                if(api.pHidP_GetCaps(ppData, &caps) == WIN_HIDP_STATUS_SUCCESS) {
                    if(caps.UsagePage == DRUNKDEER_USAGE_PAGE && caps.InputReportByteLength == DRUNKDEER_REPORT_LEN &&
                       caps.OutputReportByteLength == DRUNKDEER_REPORT_LEN) {
                        match = true;
                    }
                }
                api.pHidD_FreePreparsedData(ppData);
            }
        }
        CloseHandle(probe);

        if(match) {
            matchedPath = detail->DevicePath;
            break;
        }
    }

    api.pSetupDiDestroyDeviceInfoList(devInfo);
    api.unload();

    if(matchedPath.empty()) return 1;

    const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, matchedPath.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if(utf8Len <= 1) return 1;

    std::string utf8Path(static_cast<size_t>(utf8Len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, matchedPath.c_str(), -1, utf8Path.data(), utf8Len, nullptr, nullptr);

    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if(!hOut || hOut == INVALID_HANDLE_VALUE) return 1;

    DWORD written = 0;
    const BOOL ok = WriteFile(hOut, utf8Path.data(), static_cast<DWORD>(utf8Path.size()), &written, nullptr);
    return (ok && written == utf8Path.size()) ? 0 : 1;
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
    } else if(std::wcscmp(argv[1], L"--find-drunkdeer") == 0) {
        rc = handleFindDrunkDeer();
    }
    LocalFree(argv);
    return rc;
}
