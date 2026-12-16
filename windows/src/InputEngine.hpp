#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unordered_set>
#include <unordered_map>
#include <vector>
#include <deque>
#include <functional>
#include <algorithm>
#include <array>
#include <chrono>
#include <string>
#include <cwctype>
#include "KeyMap.hpp"

/// High-precision monotonic clock in seconds.
inline double nowSeconds() {
    static const auto start = std::chrono::steady_clock::now();
    auto cur = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(cur - start).count();
}

/// Hardware-level full-state keyboard & mouse engine via Windows Raw Input API (RIDEV_INPUTSINK).
/// Captures true N-key rollover make/break scancodes across typing (any IME) and games!
class InputEngine {
public:
    using KeyLegends = std::array<std::wstring, static_cast<size_t>(PhysicalKey::None)>;

    std::unordered_set<PhysicalKey> activeKeys;
    std::vector<PhysicalKey> pressedOrder;

    bool leftMouseDown = false;
    bool rightMouseDown = false;
    bool otherMouseDown = false;
    double lastMouseMoveTime = 0.0;
    double lastMouseClickTime = 0.0;
    double lastKeyActivityTime = 0.0;

    POINT lastCursorPos = { 0, 0 };
    Pt mouseVelocity = { 0.0f, 0.0f };
    float rawDeltaAccumX = 0.0f;
    float rawDeltaAccumY = 0.0f;

    int totalKeystrokesToday = 0;
    bool isRawInputRegistered = false;
    HHOOK kbHook_ = nullptr;

    std::function<void(PhysicalKey, UINT, HKL)> onKeyDown;
    std::function<void(PhysicalKey)> onKeyUp;
    std::function<void(int, bool)> onMouseClick;

    static inline InputEngine* s_hookInstance = nullptr;

    static LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
        if (nCode == HC_ACTION && s_hookInstance && lParam) {
            const KBDLLHOOKSTRUCT* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
            bool isDown = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
            bool isUp = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
            if (isDown || isUp) {
                USHORT flags = (kb->flags & LLKHF_EXTENDED) ? RI_KEY_E0 : 0;
                s_hookInstance->handleKey((USHORT)kb->scanCode, flags, (USHORT)kb->vkCode, isDown);
            }
        }
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    void installKeyboardHook() {
        if (kbHook_) return;
        s_hookInstance = this;
        kbHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    }

    void uninstallKeyboardHook() {
        if (kbHook_) {
            UnhookWindowsHookEx(kbHook_);
            kbHook_ = nullptr;
        }
        if (s_hookInstance == this) s_hookInstance = nullptr;
    }

    bool registerRawInput(HWND hwnd) {
        RAWINPUTDEVICE rid[3] = {};
        // Keyboard (Generic Desktop 0x01, Usage 0x06)
        rid[0].usUsagePage = 0x01;
        rid[0].usUsage = 0x06;
        rid[0].dwFlags = RIDEV_INPUTSINK;
        rid[0].hwndTarget = hwnd;
        // Mouse (Generic Desktop 0x01, Usage 0x02)
        rid[1].usUsagePage = 0x01;
        rid[1].usUsage = 0x02;
        rid[1].dwFlags = RIDEV_INPUTSINK;
        rid[1].hwndTarget = hwnd;
        // Graphics Tablet / Pen Digitizer (Digitizer 0x0D, Usage 0x02 Pen)
        rid[2].usUsagePage = 0x0D;
        rid[2].usUsage = 0x02;
        rid[2].dwFlags = RIDEV_INPUTSINK;
        rid[2].hwndTarget = hwnd;

        isRawInputRegistered = (RegisterRawInputDevices(rid, 3, sizeof(RAWINPUTDEVICE)) != FALSE);
        if (!isRawInputRegistered) {
            isRawInputRegistered = (RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE)) != FALSE);
        }
        refreshTabletPresence(nowSeconds());
        GetCursorPos(&lastCursorPos);
        return isRawInputRegistered;
    }

    bool isTabletConnected() const {
        if (tabletHardwareFound_) return true;
        if (lastTabletEventTime_ <= 0.0) return false;
        double now = nowSeconds();
        if (now - lastTabletEventTime_ >= 20.0) return false;
        // If no external physical tablet is connected and regular mouse input resumed, return cleanly to mouse
        if (lastRegularMouseEventTime_ > lastTabletEventTime_ + 1.2) return false;
        return true;
    }

    static bool isKnownTabletVid(DWORD vid) {
        switch (vid) {
            case 0x056A: // Wacom
            case 0x256C: // Huion / Gaomon
            case 0x28BD: // XP-Pen / UGEE
            case 0x5543: // UC-Logic / UGEE
            case 0x2FEB: // Veikk
            case 0x2179: // Hanvon
            case 0x33F8: // Xencelabs
            case 0x2FBB: // Parblo
                return true;
            default: return false;
        }
    }

    static bool isExcludedNonTabletVid(DWORD vid) {
        switch (vid) {
            case 0x05AC: // Apple USB
            case 0x004C: // Apple Bluetooth (Magic Trackpad)
            case 0x1B96: // N-Trig built-in laptop touchscreen
            case 0x045E: // Microsoft Surface built-in digitizer
            case 0x06CB: // Synaptics Precision Touchpad
            case 0x04F3: // ELAN laptop touchpad/touchscreen
            case 0x0488: // Cirque touchpad
            case 0x27C6: // Goodix touchscreen
            case 0x222A: // ILI Technology touchscreen
                return true;
            default: return false;
        }
    }

    static bool isExternalPhysicalDevicePath(HANDLE hDevice) {
        UINT nameLen = 0;
        if (GetRawInputDeviceInfoW(hDevice, RIDI_DEVICENAME, nullptr, &nameLen) != 0 || nameLen == 0) {
            return false;
        }
        std::wstring path(nameLen, L'\0');
        if (GetRawInputDeviceInfoW(hDevice, RIDI_DEVICENAME, path.data(), &nameLen) == (UINT)-1) {
            return false;
        }
        for (wchar_t& ch : path) ch = (wchar_t)towupper(ch);
        // Reject virtual / root-enumerated / ACPI / I2C built-in laptop digitizers & remote-desktop virtual HIDs
        if (path.find(L"ROOT#") != std::wstring::npos ||
            path.find(L"ACPI#") != std::wstring::npos ||
            path.find(L"SWD#") != std::wstring::npos ||
            path.find(L"VIRTUAL") != std::wstring::npos ||
            path.find(L"VHID") != std::wstring::npos ||
            path.find(L"RDP_") != std::wstring::npos ||
            path.find(L"I2C") != std::wstring::npos) {
            return false;
        }
        if (path.find(L"VEN_") != std::wstring::npos && path.find(L"USB#") == std::wstring::npos) {
            return false;
        }
        return (path.find(L"USB#") != std::wstring::npos ||
                path.find(L"VID_") != std::wstring::npos ||
                path.find(L"BTH") != std::wstring::npos);
    }

    static bool isExternalTabletDevice(HANDLE hDevice) {
        RID_DEVICE_INFO info = {};
        info.cbSize = sizeof(info);
        UINT cb = sizeof(info);
        if (GetRawInputDeviceInfoW(hDevice, RIDI_DEVICEINFO, &info, &cb) == (UINT)-1) return false;
        if (info.dwType != RIM_TYPEHID) return false;
        if (isExcludedNonTabletVid(info.hid.dwVendorId)) return false;
        if (!isExternalPhysicalDevicePath(hDevice)) return false;
        // Known dedicated graphics tablet vendor: require Digitizer (0x0D) or vendor-specific (>= 0xFF00) interface
        if (isKnownTabletVid(info.hid.dwVendorId)) {
            return info.hid.usUsagePage == 0x0D || info.hid.usUsagePage >= 0xFF00;
        }
        // Unknown external USB/BT vendor: require EXPLICIT Pen usage (0x02) — NEVER generic Digitizer (0x01) / TouchScreen (0x04) / TouchPad (0x05)
        return info.hid.usUsagePage == 0x0D && info.hid.usUsage == 0x02;
    }

    static bool isVerifiedPenEventDevice(HANDLE hDevice) {
        RID_DEVICE_INFO info = {};
        info.cbSize = sizeof(info);
        UINT cb = sizeof(info);
        if (GetRawInputDeviceInfoW(hDevice, RIDI_DEVICEINFO, &info, &cb) == (UINT)-1) return false;
        if (info.dwType != RIM_TYPEHID) return false;
        if (info.hid.usUsagePage != 0x0D || info.hid.usUsage != 0x02) return false;
        UINT nameLen = 0;
        if (GetRawInputDeviceInfoW(hDevice, RIDI_DEVICENAME, nullptr, &nameLen) == 0 && nameLen > 0) {
            std::wstring path(nameLen, L'\0');
            if (GetRawInputDeviceInfoW(hDevice, RIDI_DEVICENAME, path.data(), &nameLen) != (UINT)-1) {
                for (wchar_t& ch : path) ch = (wchar_t)towupper(ch);
                if (path.find(L"ROOT#") != std::wstring::npos ||
                    path.find(L"VIRTUAL") != std::wstring::npos ||
                    path.find(L"VHID") != std::wstring::npos ||
                    path.find(L"RDP_") != std::wstring::npos) {
                    return false;
                }
            }
        }
        return true;
    }

    void refreshTabletPresence(double now) {
        lastTabletScanTime_ = now;
        UINT numDevices = 0;
        if (GetRawInputDeviceList(nullptr, &numDevices, sizeof(RAWINPUTDEVICELIST)) != 0 || numDevices == 0) {
            tabletHardwareFound_ = false;
            return;
        }
        std::vector<RAWINPUTDEVICELIST> list(numDevices);
        if (GetRawInputDeviceList(list.data(), &numDevices, sizeof(RAWINPUTDEVICELIST)) == (UINT)-1) {
            tabletHardwareFound_ = false;
            return;
        }
        bool found = false;
        for (UINT i = 0; i < numDevices; ++i) {
            if (list[i].dwType != RIM_TYPEHID) continue;
            if (isExternalTabletDevice(list[i].hDevice)) {
                found = true;
                break;
            }
        }
        tabletHardwareFound_ = found;
    }

    /// Drops every held key / mouse button and re-syncs the cursor. Called after Win+L unlock,
    /// sleep/resume and display changes: the key-up events for Win+L (and anything held while the
    /// secure desktop was up) never reach us, so stale state would otherwise pin the cat's paws.
    void resetAllState() {
        std::vector<PhysicalKey> held(activeKeys.begin(), activeKeys.end());
        rawKeys_.clear();
        rawKeyDownTime_.clear();
        asyncKeys_.clear();
        for (PhysicalKey k : held) recomputeUnifiedKeys(k);
        activeKeys.clear();
        pressedOrder.clear();
        if (leftMouseDown) updateMouseButton(0, false);
        if (rightMouseDown) updateMouseButton(1, false);
        if (otherMouseDown) updateMouseButton(2, false);
        rawDeltaAccumX = 0.0f;
        rawDeltaAccumY = 0.0f;
        mouseVelocity = { 0.0f, 0.0f };
        GetCursorPos(&lastCursorPos);
        lastRawKbTime_ = 0.0;
        lastRawMouseTime_ = 0.0;
    }

    /// Seconds since the last keyboard WM_INPUT arrived (used to spot UIPI-blocked games).
    double secondsSinceRawKeyboard(double now) const {
        return lastRawKbTime_ > 0.0 ? now - lastRawKbTime_ : 1e9;
    }

    void handleRawInput(LPARAM lParam) {
        UINT size = 0;
        if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0 || size == 0) {
            return;
        }
        // Gaming mice can post 1000–8000 WM_INPUT/s: avoid a heap allocation per message.
        alignas(8) BYTE stackBuf[256];
        std::vector<BYTE> heapBuf;
        BYTE* data = stackBuf;
        if (size > sizeof(stackBuf)) {
            heapBuf.resize(size);
            data = heapBuf.data();
        }
        if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, data, &size, sizeof(RAWINPUTHEADER)) != size) {
            return;
        }

        const RAWINPUT* raw = reinterpret_cast<const RAWINPUT*>(data);
        if (raw->header.dwType == RIM_TYPEKEYBOARD) {
            const RAWKEYBOARD& kb = raw->data.keyboard;
            bool isBreak = (kb.Flags & RI_KEY_BREAK) != 0;
            if (handleKey(kb.MakeCode, kb.Flags, kb.VKey, !isBreak)) lastRawKbTime_ = nowSeconds();
        } else if (raw->header.dwType == RIM_TYPEMOUSE) {
            const RAWMOUSE& m = raw->data.mouse;
            double now = nowSeconds();
            lastRawMouseTime_ = now;
            if ((m.usFlags & MOUSE_MOVE_ABSOLUTE) == 0 && (m.lLastX != 0 || m.lLastY != 0)) {
                rawDeltaAccumX += (float)m.lLastX;
                rawDeltaAccumY += (float)m.lLastY;
                lastMouseMoveTime = now;
                lastRegularMouseEventTime_ = now;
            }
            if (m.usButtonFlags != 0) lastRegularMouseEventTime_ = now;
            if (m.usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN)   updateMouseButton(0, true);
            if (m.usButtonFlags & RI_MOUSE_LEFT_BUTTON_UP)     updateMouseButton(0, false);
            if (m.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_DOWN)  updateMouseButton(1, true);
            if (m.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_UP)    updateMouseButton(1, false);
            if (m.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_DOWN) updateMouseButton(2, true);
            if (m.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_UP)   updateMouseButton(2, false);
            if (m.usButtonFlags & RI_MOUSE_WHEEL)              lastMouseMoveTime = now;
        } else if (raw->header.dwType == RIM_TYPEHID) {
            if (raw->data.hid.dwSizeHid > 0 && raw->data.hid.dwCount > 0 &&
                isVerifiedPenEventDevice(raw->header.hDevice)) {
                double now = nowSeconds();
                lastTabletEventTime_ = now;
                lastMouseMoveTime = now;
            }
        }
    }

    /// Called at 60Hz from main loop to compute smooth cursor velocity (works in desktop & locked-cursor games!).
    void pollMouse(float dt) {
        double now = nowSeconds();
        if (now - lastTabletScanTime_ > 2.5) {
            refreshTabletPresence(now);
        }
        POINT cur = lastCursorPos;
        GetCursorPos(&cur);
        float dx = (float)(cur.x - lastCursorPos.x);
        float dy = (float)(cur.y - lastCursorPos.y);
        lastCursorPos = cur;

        // If cursor is locked by a game (dx==0, dy==0), fall back to raw mouse hardware deltas!
        if (std::fabs(dx) < 0.5f && std::fabs(dy) < 0.5f && (std::fabs(rawDeltaAccumX) > 0.5f || std::fabs(rawDeltaAccumY) > 0.5f)) {
            dx = rawDeltaAccumX;
            dy = rawDeltaAccumY;
        }
        rawDeltaAccumX = 0.0f;
        rawDeltaAccumY = 0.0f;

        float dist = std::hypot(dx, dy);
        if (dist > 0.4f && dt > 0.001f) {
            lastMouseMoveTime = nowSeconds();
            mouseVelocity.x = dx / dt;
            mouseVelocity.y = dy / dt;
        } else {
            mouseVelocity.x *= 0.82f;
            mouseVelocity.y *= 0.82f;
        }

        now = nowSeconds();
        pollAsyncFallback(now);
        while (!recentKeyTimes_.empty() && now - recentKeyTimes_.front() > 10.0) {
            recentKeyTimes_.pop_front();
        }
    }

    int currentKPM() const {
        return (int)recentKeyTimes_.size() * 6;
    }

    const KeyLegends& keyLegends() const { return keyLegends_; }

private:
    std::deque<double> recentKeyTimes_;
    std::unordered_set<PhysicalKey> rawKeys_;
    std::unordered_set<PhysicalKey> asyncKeys_;
    std::unordered_map<PhysicalKey, double> rawKeyDownTime_;
    HKL asyncLayout_ = nullptr;
    std::array<UINT, static_cast<size_t>(PhysicalKey::None)> asyncVirtualKeys_{};
    std::array<UINT, static_cast<size_t>(PhysicalKey::None)> heldVirtualKeys_{};
    KeyLegends keyLegends_;
    double lastRawKbTime_ = 0.0;
    double lastRawMouseTime_ = 0.0;
    bool tabletHardwareFound_ = false;
    double lastTabletEventTime_ = 0.0;
    double lastRegularMouseEventTime_ = 0.0;
    double lastTabletScanTime_ = 0.0;

    static HKL foregroundLayout() {
        return GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
    }

    static PhysicalKey mapVirtualKeyToPhysical(UINT vk, HKL layout) {
        const UINT scan = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC_EX, layout);
        if (scan == 0) return PhysicalKey::None;
        const USHORT flags = (scan >> 8) == 0xE0 ? RI_KEY_E0 : 0;
        return mapRawInputKey(LOBYTE(scan), flags, static_cast<USHORT>(vk));
    }

    bool handleKey(USHORT scan, USHORT flags, USHORT vk, bool isDown) {
        // Raw Input and the low-level hook can report the same physical key.
        if (vk >= 0xFF || (flags & RI_KEY_E1)) return false;
        const HKL layout = foregroundLayout();
        const auto key = scan ? mapRawInputKey(scan, flags, vk) : mapVirtualKeyToPhysical(vk, layout);
        if (key == PhysicalKey::None) return false;
        if (isDown) {
            rawKeys_.insert(key);
            rawKeyDownTime_[key] = nowSeconds();
        } else {
            rawKeys_.erase(key);
            asyncKeys_.erase(key);
            rawKeyDownTime_.erase(key);
        }
        recomputeUnifiedKeys(key, vk, layout);
        return true;
    }

    void pollAsyncFallback(double now) {
        const HKL layout = foregroundLayout();
        if (layout != asyncLayout_) {
            asyncLayout_ = layout;
            asyncVirtualKeys_.fill(0);
            static constexpr UINT virtualKeys[] = {
                'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M',
                'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
                '0', '1', '2', '3', '4', '5', '6', '7', '8', '9',
                VK_SPACE, VK_RETURN, VK_BACK, VK_TAB, VK_ESCAPE, VK_CAPITAL,
                VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN,
                VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_DELETE,
                VK_F1, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_F12,
                VK_OEM_1, VK_OEM_PLUS, VK_OEM_COMMA, VK_OEM_MINUS, VK_OEM_PERIOD, VK_OEM_2,
                VK_OEM_3, VK_OEM_4, VK_OEM_5, VK_OEM_6, VK_OEM_7, VK_OEM_8, VK_OEM_102
            };
            // Virtual letters move with the layout. Use the same physical identity as Raw Input.
            for (UINT vk : virtualKeys) {
                const auto key = mapVirtualKeyToPhysical(vk, layout);
                if (key != PhysicalKey::None) asyncVirtualKeys_[static_cast<size_t>(key)] = vk;
            }
            for (size_t i = 0; i < asyncVirtualKeys_.size(); ++i) {
                keyLegends_[i] = layoutKeyBadgeLabel(asyncVirtualKeys_[i], layout);
            }
        }

        // A foreground layout change can move a held VK to another physical key.
        // Keep its original binding until release so polling cannot count it twice.
        std::array<bool, 256> held{};
        for (auto key : activeKeys) held[heldVirtualKeys_[static_cast<size_t>(key)]] = true;
        for (size_t index = 0; index < asyncVirtualKeys_.size(); ++index) {
            const UINT bound = heldVirtualKeys_[index];
            const UINT vk = bound ? bound : asyncVirtualKeys_[index];
            if (!bound && held[vk] && vk) continue;
            const auto key = static_cast<PhysicalKey>(index);
            const bool inAsync = asyncKeys_.count(key) > 0;
            if (!vk && !inAsync) continue;
            bool isDown = vk && (GetAsyncKeyState(vk) & 0x8000) != 0;
            bool inRaw = rawKeys_.count(key) > 0;
            bool rawStale = false;
            if (vk && inRaw) {
                auto it = rawKeyDownTime_.find(key);
                rawStale = it == rawKeyDownTime_.end() || now - it->second > 0.25;
            }
            if (isDown && !inRaw && !inAsync) {
                asyncKeys_.insert(key);
                recomputeUnifiedKeys(key, vk, layout);
            } else if (!isDown && (inAsync || rawStale)) {
                asyncKeys_.erase(key);
                if (rawStale) {
                    rawKeys_.erase(key);
                    rawKeyDownTime_.erase(key);
                }
                recomputeUnifiedKeys(key);
            }
        }

        if ((now - lastRawMouseTime_) > 0.25) {
            bool lDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
            bool rDown = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
            bool mDown = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
            if (lDown != leftMouseDown) updateMouseButton(0, lDown);
            if (rDown != rightMouseDown) updateMouseButton(1, rDown);
            if (mDown != otherMouseDown) updateMouseButton(2, mDown);
        }
    }

    void recomputeUnifiedKeys(PhysicalKey key, UINT vk = 0, HKL layout = nullptr) {
        bool wasActive = activeKeys.count(key) > 0;
        bool isNowActive = (rawKeys_.count(key) > 0) || (asyncKeys_.count(key) > 0);
        if (isNowActive && !wasActive) {
            // Raw Input may provide a generic modifier. Poll its left/right mapping instead.
            if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU) {
                heldVirtualKeys_[static_cast<size_t>(key)] = vk;
            }
            activeKeys.insert(key);
            pressedOrder.erase(std::remove(pressedOrder.begin(), pressedOrder.end(), key), pressedOrder.end());
            pressedOrder.push_back(key);
            double now = nowSeconds();
            lastKeyActivityTime = now;
            recentKeyTimes_.push_back(now);
            totalKeystrokesToday++;
            if (onKeyDown) onKeyDown(key, vk, layout);
        } else if (!isNowActive && wasActive) {
            heldVirtualKeys_[static_cast<size_t>(key)] = 0;
            activeKeys.erase(key);
            pressedOrder.erase(std::remove(pressedOrder.begin(), pressedOrder.end(), key), pressedOrder.end());
            if (onKeyUp) onKeyUp(key);
        }
    }

    void updateMouseButton(int button, bool isDown) {
        bool prev = false;
        if (button == 0) { prev = leftMouseDown; leftMouseDown = isDown; }
        else if (button == 1) { prev = rightMouseDown; rightMouseDown = isDown; }
        else { prev = otherMouseDown; otherMouseDown = isDown; }

        if (prev != isDown) {
            double now = nowSeconds();
            lastMouseMoveTime = now;
            if (isDown) lastMouseClickTime = now;
            if (onMouseClick) onMouseClick(button, isDown);
        }
    }
};
