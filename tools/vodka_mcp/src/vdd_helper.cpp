// tools/vodka_mcp/src/vdd_helper.cpp
// Lightweight user-mode Parsec Virtual Display Driver controller.
// Plugs in 1 virtual display on start, keeps it alive via VDD_IOCTL_UPDATE,
// writes its Win32 display device name (e.g. \\.\DISPLAY6) to a JSON state file,
// and cleanly unplugs it when stopped (via Local\VodkaVddStop event or Ctrl+C).
//
// Usage:
//   vdd_helper.exe start <state_json_path>
//   vdd_helper.exe stop

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "user32.lib")

// {00b41627-04c4-429e-a26e-0265cf50c8fa}
static const GUID kVddAdapterGuid = {
    0x00b41627, 0x04c4, 0x429e, {0xa2, 0x6e, 0x02, 0x65, 0xcf, 0x50, 0xc8, 0xfa}
};

static constexpr DWORD kIoctlAdd     = 0x0022e004;
static constexpr DWORD kIoctlRemove  = 0x0022a008;
static constexpr DWORD kIoctlUpdate  = 0x0022a00c;
static constexpr DWORD kIoctlVersion = 0x0022e010;
static constexpr const wchar_t* kStopEventName = L"Local\\VodkaVddStopEvent";

static HANDLE openVddAdapter() {
    HDEVINFO devInfo = SetupDiGetClassDevsW(
        &kVddAdapterGuid, nullptr, nullptr,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devInfo == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    SP_DEVICE_INTERFACE_DATA ifData{};
    ifData.cbSize = sizeof(ifData);
    HANDLE hDev = INVALID_HANDLE_VALUE;

    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(devInfo, nullptr, &kVddAdapterGuid, i, &ifData); ++i) {
        DWORD reqSize = 0;
        SetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, nullptr, 0, &reqSize, nullptr);
        if (reqSize == 0) continue;
        std::vector<uint8_t> buf(reqSize);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (SetupDiGetDeviceInterfaceDetailW(devInfo, &ifData, detail, reqSize, nullptr, nullptr)) {
            hDev = CreateFileW(
                detail->DevicePath,
                GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED | FILE_FLAG_WRITE_THROUGH,
                nullptr);
            if (hDev != INVALID_HANDLE_VALUE) break;
        }
    }
    SetupDiDestroyDeviceInfoList(devInfo);
    return hDev;
}

static bool vddIoctl(HANDLE hDev, DWORD code, const void* inBuf, DWORD inSize, void* outBuf, DWORD outSize, DWORD* outBytes = nullptr) {
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) return false;

    DWORD bytes = 0;
    BOOL ok = DeviceIoControl(
        hDev, code,
        const_cast<void*>(inBuf), inSize,
        outBuf, outSize,
        &bytes, &ov);
    if (!ok) {
        if (GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(ov.hEvent, 3000) == WAIT_OBJECT_0) {
                ok = GetOverlappedResult(hDev, &ov, &bytes, FALSE);
            } else {
                CancelIoEx(hDev, &ov);
                ok = FALSE;
            }
        }
    }
    CloseHandle(ov.hEvent);
    if (outBytes) *outBytes = bytes;
    return ok != FALSE;
}

struct DisplayInfo {
    std::string deviceName;
    int x = 0, y = 0, w = 0, h = 0;
    bool primary = false;
    bool isParsec = false;
};

static std::vector<DisplayInfo> listActiveDisplays() {
    std::vector<DisplayInfo> res;
    DISPLAY_DEVICEA dd{};
    dd.cb = sizeof(dd);
    for (DWORD i = 0; EnumDisplayDevicesA(nullptr, i, &dd, 0); ++i) {
        if (!(dd.StateFlags & DISPLAY_DEVICE_ACTIVE)) continue;
        DEVMODEA dm{};
        dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsA(dd.DeviceName, ENUM_CURRENT_SETTINGS, &dm)) continue;
        DisplayInfo info;
        info.deviceName = dd.DeviceName;
        info.x = dm.dmPosition.x;
        info.y = dm.dmPosition.y;
        info.w = static_cast<int>(dm.dmPelsWidth);
        info.h = static_cast<int>(dm.dmPelsHeight);
        info.primary  = (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
        info.isParsec = (std::strstr(dd.DeviceString, "Parsec") != nullptr);
        res.push_back(info);
    }
    return res;
}

static std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else out.push_back(c);
    }
    return out;
}

static void writeState(const char* path, bool ok, int vddIndex, const DisplayInfo* disp, const char* err = nullptr) {
    if (!path || !*path) return;
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    if (ok && disp) {
        std::fprintf(
            f,
            "{\"ok\":true,\"pid\":%lu,\"vdd_index\":%d,\"display\":\"%s\",\"bounds\":[%d,%d,%d,%d]}\n",
            static_cast<unsigned long>(GetCurrentProcessId()),
            vddIndex,
            jsonEscape(disp->deviceName).c_str(),
            disp->x, disp->y, disp->w, disp->h);
    } else {
        std::fprintf(f, "{\"ok\":false,\"error\":\"%s\"}\n", err ? err : "unknown");
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "stop") == 0) {
        HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, kStopEventName);
        if (ev) {
            SetEvent(ev);
            CloseHandle(ev);
            std::printf("{\"ok\":true,\"signaled\":true}\n");
            return 0;
        }
        std::printf("{\"ok\":true,\"signaled\":false,\"note\":\"no running vdd_helper\"}\n");
        return 0;
    }

    const char* statePath = (argc >= 3) ? argv[2] : nullptr;

    HANDLE hStop = CreateEventW(nullptr, TRUE, FALSE, kStopEventName);
    if (hStop) ResetEvent(hStop);

    HANDLE hDev = openVddAdapter();
    if (hDev == INVALID_HANDLE_VALUE) {
        writeState(statePath, false, -1, nullptr, "Parsec Virtual Display Adapter not found or inaccessible");
        std::fprintf(stderr, "Parsec VDD adapter open failed (err=%lu)\n", GetLastError());
        return 2;
    }

    // Add 1 virtual display (input 32-byte zeroed buffer, output 4-byte index)
    uint8_t inBuf[32]{};
    int32_t outIndex = -1;
    DWORD bytes = 0;
    if (!vddIoctl(hDev, kIoctlAdd, inBuf, sizeof(inBuf), &outIndex, sizeof(outIndex), &bytes)) {
        writeState(statePath, false, -1, nullptr, "VDD_IOCTL_ADD failed");
        std::fprintf(stderr, "VDD_IOCTL_ADD failed (err=%lu)\n", GetLastError());
        CloseHandle(hDev);
        return 3;
    }

    // Ping update while waiting up to 5s for Windows to activate the new Parsec display
    DisplayInfo found{};
    bool hasFound = false;
    for (int i = 0; i < 50; ++i) {
        uint8_t upd[32]{};
        vddIoctl(hDev, kIoctlUpdate, upd, sizeof(upd), nullptr, 0);
        auto disps = listActiveDisplays();
        for (const auto& d : disps) {
            if (d.isParsec || !d.primary) {
                found = d;
                hasFound = true;
                break;
            }
        }
        if (hasFound) break;
        Sleep(100);
    }

    if (!hasFound) {
        writeState(statePath, false, outIndex, nullptr, "virtual display added but did not become active");
        uint8_t rem[32]{};
        rem[1] = static_cast<uint8_t>(outIndex & 0xFF);
        vddIoctl(hDev, kIoctlRemove, rem, sizeof(rem), nullptr, 0);
        CloseHandle(hDev);
        return 4;
    }

    writeState(statePath, true, outIndex, &found);
    std::printf("{\"ok\":true,\"pid\":%lu,\"vdd_index\":%d,\"display\":\"%s\",\"bounds\":[%d,%d,%d,%d]}\n",
                static_cast<unsigned long>(GetCurrentProcessId()),
                outIndex, jsonEscape(found.deviceName).c_str(),
                found.x, found.y, found.w, found.h);
    std::fflush(stdout);

    // Keep alive via VDD_IOCTL_UPDATE every 100ms until stop event is signaled
    while (WaitForSingleObject(hStop, 100) == WAIT_TIMEOUT) {
        uint8_t upd[32]{};
        vddIoctl(hDev, kIoctlUpdate, upd, sizeof(upd), nullptr, 0);
    }

    // Cleanly unplug virtual display
    uint8_t rem[32]{};
    rem[1] = static_cast<uint8_t>(outIndex & 0xFF);
    vddIoctl(hDev, kIoctlRemove, rem, sizeof(rem), nullptr, 0);
    CloseHandle(hDev);
    if (hStop) CloseHandle(hStop);
    if (statePath && *statePath) DeleteFileA(statePath);
    return 0;
}
