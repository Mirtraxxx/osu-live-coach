#include "DrunkDeerAnalog.h"

#include "FsPath.h"
#include "KeyBindings.h"
#include "Logging.h"
#include "OsuConVars.h"
#include "OsuKeyBinds.h"
#include "Paths.h"
#include "SyncMutex.h"
#include "Timing.h"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

#ifdef MCENGINE_PLATFORM_WINDOWS
#include "WinDebloatDefs.h"
#include <windows.h>
#endif

namespace DrunkDeerAnalog {

namespace {

constexpr f32 TAP_ONSET_MM = 0.35f;
constexpr f32 TAP_RELEASE_MM = 0.25f;
constexpr f32 BOTTOM_OUT_MM = 3.5f;
constexpr u64 PEAK_HOLD_MS = 350;
constexpr f32 PEAK_DECAY_MM_PER_SEC = 10.0f;
constexpr size_t MAX_MRU_RUNS = 16;
constexpr i64 TIMESTAMP_MATCH_WINDOW_SEC = 5;

struct FingerPulseState {
    bool active{false};
    i32 onsetMS{0};
    f32 peakMm{0.f};
};

struct RecordingSession {
    bool active{false};
    MD5Hash mapHash{};
    i32 lastMusicPosMS{std::numeric_limits<i32>::min()};
    FingerPulseState k1{};
    FingerPulseState k2{};
    std::vector<AnalogTapRecord> taps;
};

std::atomic<bool> s_connected{false};
std::atomic<f32> s_liveK1Mm{0.f};
std::atomic<f32> s_liveK2Mm{0.f};
std::atomic<f32> s_peakHoldK1Mm{0.f};
std::atomic<f32> s_peakHoldK2Mm{0.f};
std::atomic<i32> s_k1MatrixIdx{-1};
std::atomic<i32> s_k2MatrixIdx{-1};

Sync::mutex s_recMutex;
RecordingSession s_rec;

Sync::mutex s_cacheMutex;
std::vector<AnalogRunData> s_mruCache;

// Verified DrunkDeer A75 matrix table (row * 21 + col -> USB HID / MC_Scancode)
consteval std::array<i16, 256> buildMatrixTable() {
    std::array<i16, 256> t{};
    t.fill(-1);
    auto set = [&t](int row, int col, int hid) {
        if(hid >= 0 && hid < 256) t[static_cast<size_t>(hid)] = static_cast<i16>(row * 21 + col);
    };

    // Row 0
    set(0, 0, 0x29);  // Esc
    for(int c = 2, hid = 0x3A; hid <= 0x45; ++c, ++hid) set(0, c, hid);  // F1..F12
    set(0, 14, 0x4C);                                                   // Del

    // Row 1
    set(1, 0, 0x35);  // `
    for(int c = 1, hid = 0x1E; hid <= 0x27; ++c, ++hid) set(1, c, hid);  // 1..0
    set(1, 11, 0x2D);  // -
    set(1, 12, 0x2E);  // =
    set(1, 13, 0x2A);  // Backspace

    // Row 2
    set(2, 0, 0x2B);   // Tab
    set(2, 1, 0x14);   // Q
    set(2, 2, 0x1A);   // W
    set(2, 3, 0x08);   // E
    set(2, 4, 0x15);   // R
    set(2, 5, 0x17);   // T
    set(2, 6, 0x1C);   // Y
    set(2, 7, 0x18);   // U
    set(2, 8, 0x0C);   // I
    set(2, 9, 0x12);   // O
    set(2, 10, 0x13);  // P
    set(2, 11, 0x2F);  // [
    set(2, 12, 0x30);  // ]
    set(2, 13, 0x31);  // backslash

    // Row 3
    set(3, 0, 0x39);   // Caps
    set(3, 1, 0x04);   // A
    set(3, 2, 0x16);   // S
    set(3, 3, 0x07);   // D
    set(3, 4, 0x09);   // F
    set(3, 5, 0x0A);   // G
    set(3, 6, 0x0B);   // H
    set(3, 7, 0x0D);   // J
    set(3, 8, 0x0E);   // K
    set(3, 9, 0x0F);   // L
    set(3, 10, 0x33);  // ;
    set(3, 11, 0x34);  // '
    set(3, 13, 0x28);  // Enter

    // Row 4
    set(4, 0, 0xE1);   // LShift
    set(4, 2, 0x1D);   // Z
    set(4, 3, 0x1B);   // X
    set(4, 4, 0x06);   // C
    set(4, 5, 0x19);   // V
    set(4, 6, 0x05);   // B
    set(4, 7, 0x11);   // N
    set(4, 8, 0x10);   // M
    set(4, 9, 0x36);   // ,
    set(4, 10, 0x37);  // .
    set(4, 11, 0x38);  // /
    set(4, 13, 0xE5);  // RShift

    // Row 5
    set(5, 0, 0xE0);   // LCtrl
    set(5, 2, 0xE2);   // LAlt
    set(5, 6, 0x2C);   // Space
    set(5, 10, 0xE6);  // RAlt

    return t;
}

constexpr std::array<i16, 256> MATRIX_TABLE = buildMatrixTable();

[[nodiscard]] i32 scancodeToMatrixIndex(SCANCODE sc) noexcept {
    if(sc < MATRIX_TABLE.size()) return static_cast<i32>(MATRIX_TABLE[sc]);
    return -1;
}

void storeInMruCache(AnalogRunData run) {
    Sync::scoped_lock lock(s_cacheMutex);
    for(auto it = s_mruCache.begin(); it != s_mruCache.end(); ++it) {
        if(it->mapHash == run.mapHash && it->unixTimestamp == run.unixTimestamp) {
            s_mruCache.erase(it);
            break;
        }
    }
    s_mruCache.insert(s_mruCache.begin(), std::move(run));
    if(s_mruCache.size() > MAX_MRU_RUNS) {
        s_mruCache.resize(MAX_MRU_RUNS);
    }
}

void computeRunStats(AnalogRunData &run) {
    f64 k1Sum = 0.0;
    f64 k2Sum = 0.0;
    i32 k1Cnt = 0;
    i32 k2Cnt = 0;
    i32 bottomOutCnt = 0;

    for(const auto &t : run.taps) {
        if(t.finger == 1) {
            k1Sum += t.peakMm;
            k1Cnt++;
        } else if(t.finger == 2) {
            k2Sum += t.peakMm;
            k2Cnt++;
        }
        if(t.peakMm >= BOTTOM_OUT_MM) {
            bottomOutCnt++;
        }
    }

    run.k1Count = k1Cnt;
    run.k2Count = k2Cnt;
    run.avgPeakK1Mm = (k1Cnt > 0) ? static_cast<f32>(k1Sum / static_cast<f64>(k1Cnt)) : 0.f;
    run.avgPeakK2Mm = (k2Cnt > 0) ? static_cast<f32>(k2Sum / static_cast<f64>(k2Cnt)) : 0.f;
    const i32 total = static_cast<i32>(run.taps.size());
    run.bottomOutPct = (total > 0) ? (100.f * static_cast<f32>(bottomOutCnt) / static_cast<f32>(total)) : 0.f;
    run.valid = !run.taps.empty();
}

[[nodiscard]] std::filesystem::path getAnalogCacheDir() {
    return Mc::getFsPath(Mc::Paths::cache()) / "analog_depth";
}

[[nodiscard]] std::filesystem::path getAnalogRunFilePath(const MD5Hash &mapHash, i64 unixTimestamp) {
    return getAnalogCacheDir() / fmt::format("{}_{}.txt", mapHash, unixTimestamp);
}

void writeRunToDisk(const AnalogRunData &run) {
    std::error_code ec;
    const std::filesystem::path dir = getAnalogCacheDir();
    std::filesystem::create_directories(dir, ec);
    if(ec) return;

    const std::filesystem::path filePath = getAnalogRunFilePath(run.mapHash, run.unixTimestamp);
    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if(!out.is_open()) return;

    out << fmt::format("v1 {:.3f} {:.3f} {:.2f} {} {} {}\n", run.avgPeakK1Mm, run.avgPeakK2Mm, run.bottomOutPct,
                       run.k1Count, run.k2Count, run.taps.size());
    for(const auto &t : run.taps) {
        out << fmt::format("{} {} {:.2f}\n", t.timeMS, t.finger, t.peakMm);
    }
}

[[nodiscard]] bool parseIntView(std::string_view sv, i32 &out) noexcept {
    if(sv.empty()) return false;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
    return ec == std::errc{} && ptr == sv.data() + sv.size();
}

[[nodiscard]] bool parseInt64View(std::string_view sv, i64 &out) noexcept {
    if(sv.empty()) return false;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
    return ec == std::errc{} && ptr == sv.data() + sv.size();
}

[[nodiscard]] bool parseFloatView(std::string_view sv, f32 &out) noexcept {
    if(sv.empty()) return false;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
    return ec == std::errc{} && ptr == sv.data() + sv.size();
}

[[nodiscard]] AnalogRunData readRunFromDisk(const std::filesystem::path &filePath, const MD5Hash &mapHash,
                                            i64 fileTimestamp) {
    AnalogRunData run;
    std::ifstream in(filePath, std::ios::binary);
    if(!in.is_open()) return run;

    std::string line;
    if(!std::getline(in, line)) return run;

    run.mapHash = mapHash;
    run.unixTimestamp = fileTimestamp;

    while(std::getline(in, line)) {
        if(!line.empty() && line.back() == '\r') line.pop_back();
        if(line.empty()) continue;

        const std::string_view sv(line);
        const size_t sp1 = sv.find(' ');
        if(sp1 == std::string_view::npos) continue;
        const size_t sp2 = sv.find(' ', sp1 + 1);
        if(sp2 == std::string_view::npos) continue;

        i32 timeMS = 0;
        i32 finger = 0;
        f32 peakMm = 0.f;
        if(!parseIntView(sv.substr(0, sp1), timeMS)) continue;
        if(!parseIntView(sv.substr(sp1 + 1, sp2 - sp1 - 1), finger)) continue;
        if(!parseFloatView(sv.substr(sp2 + 1), peakMm)) continue;
        if(finger != 1 && finger != 2) continue;

        peakMm = std::clamp(peakMm, 0.f, 4.0f);
        run.taps.push_back(AnalogTapRecord{timeMS, finger, peakMm});
    }

    if(!run.taps.empty()) {
        std::sort(run.taps.begin(), run.taps.end(),
                  [](const AnalogTapRecord &a, const AnalogTapRecord &b) { return a.timeMS < b.timeMS; });
        computeRunStats(run);
    }
    return run;
}

#ifdef MCENGINE_PLATFORM_WINDOWS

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
        if(this->hidDll != nullptr && this->setupDll != nullptr) return true;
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

struct PeakTracker {
    f32 peak{0.f};
    u64 holdStartMS{0};
    u64 lastTickMS{0};

    f32 update(f32 liveMm, u64 nowMS) {
        if(liveMm >= this->peak) {
            this->peak = liveMm;
            this->holdStartMS = nowMS;
        } else if(nowMS >= this->holdStartMS + PEAK_HOLD_MS) {
            const f32 dtSec = static_cast<f32>(nowMS - this->lastTickMS) * 0.001f;
            this->peak = std::max(liveMm, this->peak - dtSec * PEAK_DECAY_MM_PER_SEC);
        }
        this->lastTickMS = nowMS;
        return this->peak;
    }

    void reset() {
        this->peak = 0.f;
        this->holdStartMS = 0;
        this->lastTickMS = 0;
    }
};

Sync::mutex s_lifecycleMutex;
std::thread s_worker;
std::atomic<bool> s_running{false};
std::atomic<bool> s_stopRequested{false};
HANDLE s_stopEvent{nullptr};

[[nodiscard]] HANDLE openDrunkDeerDevice(const HidApi &api) {
    GUID hidGuid{};
    api.pHidD_GetHidGuid(&hidGuid);

    HDEVINFO_T devInfo = api.pSetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, WIN_DIGCF_PRESENT | WIN_DIGCF_DEVICEINTERFACE);
    if(devInfo == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    HANDLE matchedHandle = INVALID_HANDLE_VALUE;
    SpDeviceInterfaceData ifData{};
    ifData.cbSize = sizeof(SpDeviceInterfaceData);

    for(DWORD idx = 0; api.pSetupDiEnumDeviceInterfaces(devInfo, nullptr, &hidGuid, idx, &ifData); ++idx) {
        DWORD reqSize = 0;
        api.pSetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, nullptr, 0, &reqSize, nullptr);
        if(reqSize < sizeof(SpDeviceInterfaceDetailDataW) || reqSize > 4096) continue;

        std::vector<u8> buf(reqSize, 0);
        auto *detail = reinterpret_cast<SpDeviceInterfaceDetailDataW *>(buf.data());
        detail->cbSize = sizeof(SpDeviceInterfaceDetailDataW);
        if(!api.pSetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, detail, reqSize, nullptr, nullptr)) continue;

        HANDLE probe = CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                   0, nullptr);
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
            matchedHandle = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                        FILE_FLAG_OVERLAPPED, nullptr);
            if(matchedHandle != INVALID_HANDLE_VALUE) {
                break;
            }
        }
    }

    api.pSetupDiDestroyDeviceInfoList(devInfo);
    return matchedHandle;
}

enum class IoResult : u8 { OK, TIMEOUT, STOP_SIGNALED, IO_ERROR };

[[nodiscard]] IoResult writeReportOverlapped(HANDLE hDev, const std::array<u8, 64> &report, OVERLAPPED &ov) {
    ResetEvent(ov.hEvent);
    DWORD bytesWritten = 0;
    if(WriteFile(hDev, report.data(), static_cast<DWORD>(report.size()), &bytesWritten, &ov)) {
        return IoResult::OK;
    }

    const DWORD err = GetLastError();
    if(err != ERROR_IO_PENDING) return IoResult::IO_ERROR;

    HANDLE waitHandles[2] = {s_stopEvent, ov.hEvent};
    const DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 50);
    if(waitRes == WAIT_OBJECT_0) {
        CancelIo(hDev);
        DWORD dummy = 0;
        GetOverlappedResult(hDev, &ov, &dummy, TRUE);
        return IoResult::STOP_SIGNALED;
    }
    if(waitRes == WAIT_OBJECT_0 + 1) {
        if(!GetOverlappedResult(hDev, &ov, &bytesWritten, FALSE)) return IoResult::IO_ERROR;
        return IoResult::OK;
    }

    CancelIo(hDev);
    DWORD dummy = 0;
    GetOverlappedResult(hDev, &ov, &dummy, TRUE);
    return (waitRes == WAIT_TIMEOUT) ? IoResult::TIMEOUT : IoResult::IO_ERROR;
}

[[nodiscard]] IoResult readReportOverlapped(HANDLE hDev, std::array<u8, 64> &report, DWORD &bytesRead, OVERLAPPED &ov) {
    ResetEvent(ov.hEvent);
    bytesRead = 0;
    if(ReadFile(hDev, report.data(), static_cast<DWORD>(report.size()), &bytesRead, &ov)) {
        return IoResult::OK;
    }

    const DWORD err = GetLastError();
    if(err != ERROR_IO_PENDING) return IoResult::IO_ERROR;

    HANDLE waitHandles[2] = {s_stopEvent, ov.hEvent};
    const DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 50);
    if(waitRes == WAIT_OBJECT_0) {
        CancelIo(hDev);
        DWORD dummy = 0;
        GetOverlappedResult(hDev, &ov, &dummy, TRUE);
        return IoResult::STOP_SIGNALED;
    }
    if(waitRes == WAIT_OBJECT_0 + 1) {
        if(!GetOverlappedResult(hDev, &ov, &bytesRead, FALSE)) return IoResult::IO_ERROR;
        return IoResult::OK;
    }

    CancelIo(hDev);
    DWORD dummy = 0;
    GetOverlappedResult(hDev, &ov, &dummy, TRUE);
    return (waitRes == WAIT_TIMEOUT) ? IoResult::TIMEOUT : IoResult::IO_ERROR;
}

void readerThreadMain() {
    HidApi api;
    if(!api.load()) {
        debugLog("DrunkDeerAnalog: failed to load hid.dll or setupapi.dll");
        return;
    }

    HANDLE writeEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE readEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if(!writeEvt || !readEvt) {
        if(writeEvt) CloseHandle(writeEvt);
        if(readEvt) CloseHandle(readEvt);
        api.unload();
        return;
    }

    HANDLE hDev = INVALID_HANDLE_VALUE;
    std::array<u8, 180> matrixRaw{};
    std::array<u8, 64> req{};
    req[0] = 0x04;
    req[1] = 0xB6;
    req[2] = 0x03;
    req[3] = 0x01;
    std::array<u8, 64> resp{};

    PeakTracker peakK1{};
    PeakTracker peakK2{};
    u64 lastKeyRefreshMS = 0;
    int consecutiveTimeouts = 0;

    auto closeDevice = [&]() {
        if(hDev != INVALID_HANDLE_VALUE) {
            CloseHandle(hDev);
            hDev = INVALID_HANDLE_VALUE;
        }
        s_connected.store(false, std::memory_order_relaxed);
        s_liveK1Mm.store(0.f, std::memory_order_relaxed);
        s_liveK2Mm.store(0.f, std::memory_order_relaxed);
        s_peakHoldK1Mm.store(0.f, std::memory_order_relaxed);
        s_peakHoldK2Mm.store(0.f, std::memory_order_relaxed);
        peakK1.reset();
        peakK2.reset();
        consecutiveTimeouts = 0;
    };

    while(!s_stopRequested.load(std::memory_order_acquire)) {
        if(!cv::drunkdeer_analog_enable.getBool()) {
            closeDevice();
            WaitForSingleObject(s_stopEvent, 250);
            continue;
        }

        if(hDev == INVALID_HANDLE_VALUE) {
            hDev = openDrunkDeerDevice(api);
            if(hDev == INVALID_HANDLE_VALUE) {
                WaitForSingleObject(s_stopEvent, 2500);
                continue;
            }
            s_connected.store(true, std::memory_order_relaxed);
            matrixRaw.fill(0);
            consecutiveTimeouts = 0;
            refreshBoundKeys();
            lastKeyRefreshMS = Timing::getTicksMS();
            debugLog("DrunkDeerAnalog: connected to DrunkDeer HID interface");
        }

        const u64 nowMS = Timing::getTicksMS();
        if(nowMS - lastKeyRefreshMS >= 500) {
            refreshBoundKeys();
            lastKeyRefreshMS = nowMS;
        }

        OVERLAPPED ovWrite{};
        ovWrite.hEvent = writeEvt;
        const IoResult wr = writeReportOverlapped(hDev, req, ovWrite);
        if(wr == IoResult::STOP_SIGNALED) break;
        if(wr == IoResult::IO_ERROR) {
            debugLog("DrunkDeerAnalog: write error, closing device");
            closeDevice();
            continue;
        }
        if(wr == IoResult::TIMEOUT) {
            if(++consecutiveTimeouts >= 20) {
                closeDevice();
            }
            continue;
        }

        u8 chunksMask = 0;
        bool deviceFailed = false;
        bool stopNow = false;
        for(int attempt = 0; attempt < 6 && chunksMask != 0x07; ++attempt) {
            OVERLAPPED ovRead{};
            ovRead.hEvent = readEvt;
            DWORD bytesRead = 0;
            const IoResult rr = readReportOverlapped(hDev, resp, bytesRead, ovRead);
            if(rr == IoResult::STOP_SIGNALED) {
                stopNow = true;
                break;
            }
            if(rr == IoResult::IO_ERROR) {
                deviceFailed = true;
                break;
            }
            if(rr == IoResult::TIMEOUT) {
                break;
            }

            if(bytesRead >= 64 && resp[0] == 0x04 && resp[1] == 0xB7) {
                const u8 n = resp[4];
                if(n < 3) {
                    const int base = static_cast<int>(n) * 59;
                    for(int i = 5; i < 64; ++i) {
                        const int idx = base + (i - 5);
                        if(idx >= 0 && idx < static_cast<int>(matrixRaw.size())) {
                            matrixRaw[static_cast<size_t>(idx)] = resp[static_cast<size_t>(i)];
                        }
                    }
                    chunksMask |= static_cast<u8>(1u << n);
                }
            }
        }

        if(stopNow) break;
        if(deviceFailed) {
            debugLog("DrunkDeerAnalog: read error, closing device");
            closeDevice();
            continue;
        }

        if(chunksMask == 0x07) {
            consecutiveTimeouts = 0;
            const i32 k1Idx = s_k1MatrixIdx.load(std::memory_order_relaxed);
            const i32 k2Idx = s_k2MatrixIdx.load(std::memory_order_relaxed);

            f32 k1Mm = 0.f;
            if(k1Idx >= 0 && k1Idx < static_cast<i32>(matrixRaw.size())) {
                k1Mm = std::clamp(static_cast<f32>(matrixRaw[static_cast<size_t>(k1Idx)]) / 10.0f, 0.f, 4.0f);
            }
            f32 k2Mm = 0.f;
            if(k2Idx >= 0 && k2Idx < static_cast<i32>(matrixRaw.size())) {
                k2Mm = std::clamp(static_cast<f32>(matrixRaw[static_cast<size_t>(k2Idx)]) / 10.0f, 0.f, 4.0f);
            }

            const u64 sampleMS = Timing::getTicksMS();
            s_liveK1Mm.store(k1Mm, std::memory_order_relaxed);
            s_liveK2Mm.store(k2Mm, std::memory_order_relaxed);
            s_peakHoldK1Mm.store(peakK1.update(k1Mm, sampleMS), std::memory_order_relaxed);
            s_peakHoldK2Mm.store(peakK2.update(k2Mm, sampleMS), std::memory_order_relaxed);
        } else {
            if(++consecutiveTimeouts >= 40) {
                closeDevice();
                continue;
            }
        }

        if(WaitForSingleObject(s_stopEvent, 4) == WAIT_OBJECT_0) break;
    }

    closeDevice();
    CloseHandle(writeEvt);
    CloseHandle(readEvt);
    api.unload();
}

#endif  // MCENGINE_PLATFORM_WINDOWS

}  // namespace

void start() {
#ifdef MCENGINE_PLATFORM_WINDOWS
    Sync::scoped_lock lock(s_lifecycleMutex);
    if(s_running.load(std::memory_order_acquire)) return;

    refreshBoundKeys();
    s_stopRequested.store(false, std::memory_order_release);
    s_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if(!s_stopEvent) return;

    s_running.store(true, std::memory_order_release);
    s_worker = std::thread(readerThreadMain);
#endif
}

void stop() {
#ifdef MCENGINE_PLATFORM_WINDOWS
    Sync::scoped_lock lock(s_lifecycleMutex);
    if(!s_running.load(std::memory_order_acquire)) return;

    s_stopRequested.store(true, std::memory_order_release);
    if(s_stopEvent) SetEvent(s_stopEvent);
    if(s_worker.joinable()) s_worker.join();
    if(s_stopEvent) {
        CloseHandle(s_stopEvent);
        s_stopEvent = nullptr;
    }
    s_running.store(false, std::memory_order_release);
    s_connected.store(false, std::memory_order_relaxed);
    s_liveK1Mm.store(0.f, std::memory_order_relaxed);
    s_liveK2Mm.store(0.f, std::memory_order_relaxed);
    s_peakHoldK1Mm.store(0.f, std::memory_order_relaxed);
    s_peakHoldK2Mm.store(0.f, std::memory_order_relaxed);
#endif
}

bool isConnected() {
    return cv::drunkdeer_analog_enable.getBool() && s_connected.load(std::memory_order_relaxed);
}

f32 getLiveDepthK1Mm() { return s_liveK1Mm.load(std::memory_order_relaxed); }
f32 getLiveDepthK2Mm() { return s_liveK2Mm.load(std::memory_order_relaxed); }
f32 getPeakHoldK1Mm() { return s_peakHoldK1Mm.load(std::memory_order_relaxed); }
f32 getPeakHoldK2Mm() { return s_peakHoldK2Mm.load(std::memory_order_relaxed); }

void refreshBoundKeys() {
    i32 k1 = scancodeToMatrixIndex(binds::LEFT_CLICK.get());
    if(k1 < 0) k1 = scancodeToMatrixIndex(binds::LEFT_CLICK_2.get());

    i32 k2 = scancodeToMatrixIndex(binds::RIGHT_CLICK.get());
    if(k2 < 0) k2 = scancodeToMatrixIndex(binds::RIGHT_CLICK_2.get());

    s_k1MatrixIdx.store(k1, std::memory_order_relaxed);
    s_k2MatrixIdx.store(k2, std::memory_order_relaxed);
}

void beginPlayRecording(const MD5Hash &mapHash) {
    refreshBoundKeys();
    Sync::scoped_lock lock(s_recMutex);
    s_rec.active = true;
    s_rec.mapHash = mapHash;
    s_rec.lastMusicPosMS = std::numeric_limits<i32>::min();
    s_rec.k1 = FingerPulseState{};
    s_rec.k2 = FingerPulseState{};
    s_rec.taps.clear();
}

void sampleAt(i32 curMusicPosMS) {
    if(!isConnected()) return;

    const f32 k1Mm = getLiveDepthK1Mm();
    const f32 k2Mm = getLiveDepthK2Mm();

    Sync::scoped_lock lock(s_recMutex);
    if(!s_rec.active) return;

    // Handle seek-back (e.g. slice loop restart) cleanly
    if(s_rec.lastMusicPosMS != std::numeric_limits<i32>::min() && curMusicPosMS < s_rec.lastMusicPosMS - 500) {
        s_rec.k1 = FingerPulseState{};
        s_rec.k2 = FingerPulseState{};
    }
    s_rec.lastMusicPosMS = curMusicPosMS;

    auto updateFinger = [&](FingerPulseState &st, i32 finger, f32 depthMm) {
        if(!st.active) {
            if(depthMm >= TAP_ONSET_MM) {
                st.active = true;
                st.onsetMS = curMusicPosMS;
                st.peakMm = depthMm;
            }
        } else {
            if(depthMm > st.peakMm) {
                st.peakMm = depthMm;
            }
            if(depthMm < TAP_RELEASE_MM) {
                s_rec.taps.push_back(AnalogTapRecord{st.onsetMS, finger, st.peakMm});
                st.active = false;
                st.peakMm = 0.f;
            }
        }
    };

    updateFinger(s_rec.k1, 1, k1Mm);
    updateFinger(s_rec.k2, 2, k2Mm);
}

void finishPlayRecording(const MD5Hash &mapHash, i64 unixTimestamp, bool persist) {
    AnalogRunData run;
    {
        Sync::scoped_lock lock(s_recMutex);
        if(!s_rec.active) return;
        s_rec.active = false;

        if(s_rec.k1.active) {
            s_rec.taps.push_back(AnalogTapRecord{s_rec.k1.onsetMS, 1, s_rec.k1.peakMm});
            s_rec.k1 = FingerPulseState{};
        }
        if(s_rec.k2.active) {
            s_rec.taps.push_back(AnalogTapRecord{s_rec.k2.onsetMS, 2, s_rec.k2.peakMm});
            s_rec.k2 = FingerPulseState{};
        }

        if(!s_rec.taps.empty() && s_rec.mapHash == mapHash) {
            run.mapHash = mapHash;
            run.unixTimestamp = unixTimestamp;
            run.taps = std::move(s_rec.taps);
            std::sort(run.taps.begin(), run.taps.end(),
                      [](const AnalogTapRecord &a, const AnalogTapRecord &b) { return a.timeMS < b.timeMS; });
            computeRunStats(run);
        }
        s_rec.taps.clear();
    }

    if(!run.valid) return;

    storeInMruCache(run);
    if(persist && run.taps.size() >= 5 && unixTimestamp > 0) {
        writeRunToDisk(run);
    }
}

AnalogRunData loadRunData(const MD5Hash &mapHash, i64 unixTimestamp) {
    if(mapHash.empty()) return AnalogRunData{};

    // 1. Check in-memory MRU cache (exact first, then within +-5s)
    {
        Sync::scoped_lock lock(s_cacheMutex);
        for(const auto &entry : s_mruCache) {
            if(entry.mapHash == mapHash && entry.unixTimestamp == unixTimestamp) {
                return entry;
            }
        }

        const AnalogRunData *bestNear = nullptr;
        i64 bestDiff = TIMESTAMP_MATCH_WINDOW_SEC + 1;
        for(const auto &entry : s_mruCache) {
            if(entry.mapHash != mapHash) continue;
            const i64 diff = std::abs(entry.unixTimestamp - unixTimestamp);
            if(diff < bestDiff) {
                bestDiff = diff;
                bestNear = &entry;
            }
        }
        if(bestNear != nullptr) {
            return *bestNear;
        }
    }

    // 2. Check disk cache (exact path first)
    std::error_code ec;
    const std::filesystem::path exactPath = getAnalogRunFilePath(mapHash, unixTimestamp);
    if(std::filesystem::is_regular_file(exactPath, ec)) {
        AnalogRunData loaded = readRunFromDisk(exactPath, mapHash, unixTimestamp);
        if(loaded.valid) {
            storeInMruCache(loaded);
            return loaded;
        }
    }

    // 3. Scan disk directory for nearest timestamp within +-5s
    const std::filesystem::path dir = getAnalogCacheDir();
    if(!std::filesystem::is_directory(dir, ec)) return AnalogRunData{};

    const std::string prefix = fmt::format("{}_", mapHash);
    std::filesystem::path bestPath;
    i64 bestFileTs = 0;
    i64 bestDiff = TIMESTAMP_MATCH_WINDOW_SEC + 1;

    for(const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
        if(ec) break;
        if(!entry.is_regular_file(ec)) continue;
        const std::wstring wname = entry.path().filename().wstring();
        if(!std::all_of(wname.begin(), wname.end(), [](wchar_t ch) { return ch >= 0x20 && ch <= 0x7E; })) continue;
        std::string fname;
        fname.reserve(wname.size());
        for(wchar_t ch : wname) fname.push_back(static_cast<char>(ch));
        if(!fname.starts_with(prefix) || !fname.ends_with(".txt")) continue;

        const std::string_view tsView =
            std::string_view(fname).substr(prefix.size(), fname.size() - prefix.size() - 4);
        i64 fileTs = 0;
        if(!parseInt64View(tsView, fileTs)) continue;

        const i64 diff = std::abs(fileTs - unixTimestamp);
        if(diff < bestDiff) {
            bestDiff = diff;
            bestFileTs = fileTs;
            bestPath = entry.path();
        }
    }

    if(!bestPath.empty()) {
        AnalogRunData loaded = readRunFromDisk(bestPath, mapHash, bestFileTs);
        if(loaded.valid) {
            storeInMruCache(loaded);
            return loaded;
        }
    }

    return AnalogRunData{};
}

}  // namespace DrunkDeerAnalog
