#include "wiimote_sync_pair.h"

#include <cstdarg>
#include <cstdio>

#if defined(_WIN32)

#include <winsock2.h>
#include <windows.h>
#include <initguid.h>
#include <bthdef.h>
#include <bluetoothapis.h>

#include <cwchar>

namespace WiimoteSyncPair {
namespace {

// The first radio. ponytail: first radio only; loop BluetoothFindNextRadio if a PC has two.
HANDLE OpenRadio(BLUETOOTH_RADIO_INFO* info) {
    BLUETOOTH_FIND_RADIO_PARAMS params{sizeof(params)};
    HANDLE radio = nullptr;
    HBLUETOOTH_RADIO_FIND find = BluetoothFindFirstRadio(&params, &radio);
    if (!find) {
        return nullptr;
    }
    BluetoothFindRadioClose(find);
    if (info) {
        *info = BLUETOOTH_RADIO_INFO{};
        info->dwSize = sizeof(*info);
        if (BluetoothGetRadioInfo(radio, info) != ERROR_SUCCESS) {
            CloseHandle(radio);
            return nullptr;
        }
    }
    return radio;
}

bool IsWiiRemote(const BLUETOOTH_DEVICE_INFO& d) {
    return wcscmp(d.szName, L"Nintendo RVL-CNT-01") == 0 || wcscmp(d.szName, L"Nintendo RVL-CNT-01-TR") == 0;
}

// Every Wii Remote the radio reports. inquiry: also search the air (blocks ~2.5 s).
std::vector<BLUETOOTH_DEVICE_INFO> WiiRemotes(HANDLE radio, bool inquiry) {
    std::vector<BLUETOOTH_DEVICE_INFO> out;
    BLUETOOTH_DEVICE_SEARCH_PARAMS search{};
    search.dwSize = sizeof(search);
    search.fReturnAuthenticated = TRUE;
    search.fReturnRemembered = TRUE;
    search.fReturnUnknown = TRUE;
    search.fReturnConnected = TRUE;
    search.fIssueInquiry = inquiry;
    search.cTimeoutMultiplier = 2;  // x 1.28 s
    search.hRadio = radio;
    BLUETOOTH_DEVICE_INFO dev{};
    dev.dwSize = sizeof(dev);
    HBLUETOOTH_DEVICE_FIND find = BluetoothFindFirstDevice(&search, &dev);
    if (!find) {
        return out;
    }
    do {
        if (IsWiiRemote(dev)) {
            out.push_back(dev);
        }
        dev = BLUETOOTH_DEVICE_INFO{};
        dev.dwSize = sizeof(dev);
    } while (BluetoothFindNextDevice(find, &dev));
    BluetoothFindDeviceClose(find);
    return out;
}

Remote ToRemote(const BLUETOOTH_DEVICE_INFO& d) {
    Remote r;
    char name[BLUETOOTH_MAX_NAME_SIZE * 3] = {};
    WideCharToMultiByte(CP_UTF8, 0, d.szName, -1, name, sizeof(name), nullptr, nullptr);
    r.name = name;
    r.address = d.Address.ullLong;
    r.connected = d.fConnected != FALSE;
    return r;
}

void Say(StatusFn status, void* user, const char* fmt, ...) {
    if (!status) {
        return;
    }
    char line[256];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    status(line, user);
}

}  // namespace

bool Supported() {
    return true;
}

bool RadioAddress(uint64_t& address) {
    BLUETOOTH_RADIO_INFO info;
    HANDLE radio = OpenRadio(&info);
    if (!radio) {
        return false;
    }
    address = info.address.ullLong;
    CloseHandle(radio);
    return true;
}

std::vector<Remote> Paired() {
    std::vector<Remote> out;
    HANDLE radio = OpenRadio(nullptr);
    if (!radio) {
        return out;
    }
    for (const auto& d : WiiRemotes(radio, false)) {
        if (d.fRemembered) {
            out.push_back(ToRemote(d));
        }
    }
    CloseHandle(radio);
    return out;
}

bool Forget(uint64_t address) {
    BLUETOOTH_ADDRESS a{};
    a.ullLong = address;
    return BluetoothRemoveDevice(&a) == ERROR_SUCCESS;
}

std::string FormatAddress(uint64_t address) {
    char text[18];
    std::snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", unsigned(address >> 40 & 0xFF),
                  unsigned(address >> 32 & 0xFF), unsigned(address >> 24 & 0xFF), unsigned(address >> 16 & 0xFF),
                  unsigned(address >> 8 & 0xFF), unsigned(address & 0xFF));
    return text;
}

Result PairOne(const std::vector<uint64_t>& skip, uint32_t timeoutMs, const std::atomic<bool>& cancel,
               StatusFn status, void* user, Remote& paired) {
    BLUETOOTH_RADIO_INFO info;
    HANDLE radio = OpenRadio(&info);
    if (!radio) {
        Say(status, user, "No Bluetooth radio found. Is Bluetooth turned on?");
        return Result::NoRadio;
    }
    Say(status, user, "Press the red SYNC button under the Wii Remote's battery cover.");
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    Result result = Result::TimedOut;
    while (result == Result::TimedOut && GetTickCount64() < deadline) {
        if (cancel.load()) {
            result = Result::Cancelled;
            break;
        }
        for (auto d : WiiRemotes(radio, true)) {
            bool known = false;
            for (uint64_t a : skip) {
                known = known || a == d.Address.ullLong;
            }
            if (known || d.fConnected || cancel.load()) {
                continue;
            }
            if (d.fRemembered) {  // a leftover record from a failed try: clear it, the next search finds it fresh
                BluetoothRemoveDevice(&d.Address);
                continue;
            }
            const Remote r = ToRemote(d);
            Say(status, user, "Found %s %s, pairing...", r.name.c_str(), FormatAddress(r.address).c_str());
            // SYNC pairing: the PIN is the host radio's address, its 6 bytes as-is, one per WCHAR.
            WCHAR pin[6];
            for (int i = 0; i < 6; ++i) {
                pin[i] = info.address.rgBytes[i];
            }
            DWORD err = BluetoothAuthenticateDevice(nullptr, radio, &d, pin, 6);
            if (err != ERROR_SUCCESS) {
                Say(status, user, "Pairing failed (error %lu); press SYNC again.", err);
                continue;
            }
            err = BluetoothSetServiceState(radio, &d, &HumanInterfaceDeviceServiceClass_UUID, BLUETOOTH_SERVICE_ENABLE);
            if (err != ERROR_SUCCESS) {
                Say(status, user, "Paired, but its controller service didn't start (error %lu).", err);
                continue;
            }
            for (int i = 0; i < 20 && !d.fConnected; ++i) {  // Windows loads the HID device in a few seconds
                Sleep(500);
                BluetoothGetDeviceInfo(radio, &d);
            }
            paired = ToRemote(d);
            Say(status, user, paired.connected ? "Paired and connected: %s %s" : "Paired %s %s; press a button on it if it doesn't connect.",
                paired.name.c_str(), FormatAddress(paired.address).c_str());
            result = Result::Paired;
            break;
        }
    }
    if (result == Result::TimedOut) {
        Say(status, user, "No Wii Remote in sync mode found. Close WiitarThing, WiinUPro and Dolphin, then try again.");
    }
    CloseHandle(radio);
    return result;
}

}  // namespace WiimoteSyncPair

#else

namespace WiimoteSyncPair {
bool Supported() { return false; }
bool RadioAddress(uint64_t&) { return false; }
std::vector<Remote> Paired() { return {}; }
bool Forget(uint64_t) { return false; }
std::string FormatAddress(uint64_t) { return {}; }
Result PairOne(const std::vector<uint64_t>&, uint32_t, const std::atomic<bool>&, StatusFn, void*, Remote&) {
    return Result::NoRadio;
}
}  // namespace WiimoteSyncPair

#endif
