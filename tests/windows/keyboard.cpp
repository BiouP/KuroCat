// Feed deterministic AZERTY/QWERTY events without installing a hook or changing the desktop.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cassert>
#include <cstring>

static const HKL us = reinterpret_cast<HKL>(0x0409);
static const HKL fr = reinterpret_cast<HKL>(0x040c);
static HKL layout = us;
static bool down[256]{};

static UINT mapKey(UINT vk, UINT mode, HKL lang) {
    if (mode == MAPVK_VK_TO_CHAR) {
        if (vk == '2') return lang == fr ? 0xE9 : '2';
        if (vk == VK_OEM_102) return '<';
        return 0;
    }
    assert(mode == MAPVK_VK_TO_VSC_EX);
    switch (vk) {
        case 'Q': return lang == fr ? 0x1E : 0x10;
        case 'A': return lang == fr ? 0x10 : 0x1E;
        case '2': return 0x03;
        case VK_OEM_102: return 0x56;
        case VK_RCONTROL: return 0xE01D;
        case VK_LEFT: return 0xE04B;
        case VK_F12: return 0x58;
        default: return 0;
    }
}

static UINT readRaw(HRAWINPUT input, UINT, void* data, UINT* size, UINT) {
    *size = sizeof(RAWINPUT);
    if (!data) return 0;
    std::memcpy(data, input, *size);
    return *size;
}

#define GetKeyboardLayout(thread) layoutForTest()
#define GetAsyncKeyState(vk) (down[vk] ? 0x8000 : 0)
#define GetRawInputData readRaw
#define MapVirtualKeyExW mapKey
static HKL layoutForTest() { return layout; }
#include "../../windows/src/InputEngine.hpp"

int main() {
    InputEngine engine;
    auto poll = [&] { engine.pollMouse(1.0f / 60); };
    auto raw = [&](USHORT scan, USHORT vk, USHORT flags) {
        RAWINPUT input{};
        input.header.dwType = RIM_TYPEKEYBOARD;
        input.data.keyboard.MakeCode = scan;
        input.data.keyboard.VKey = vk;
        input.data.keyboard.Flags = flags;
        engine.handleRawInput(reinterpret_cast<LPARAM>(&input));
    };
    auto legend = [&](PhysicalKey key) { return engine.keyLegends()[static_cast<size_t>(key)]; };
    poll();
    assert(legend(PhysicalKey::Q) == L"Q" && legend(PhysicalKey::K2) == L"2");
    layout = fr;
    down['A'] = true;
    poll();
    assert(legend(PhysicalKey::Q) == L"A" && legend(PhysicalKey::K2) == L"\u00E9");
    assert(engine.activeKeys.count(PhysicalKey::Q));
    raw(0x10, 'A', 0);
    raw(0x10, 'A', 0);
    layout = us;
    poll();
    assert(engine.totalKeystrokesToday == 1 && engine.activeKeys.size() == 1);
    assert(engine.activeKeys.count(PhysicalKey::Q) && legend(PhysicalKey::Q) == L"Q");
    down['A'] = false;
    raw(0x10, 'Q', RI_KEY_BREAK);
    poll();
    assert(engine.activeKeys.empty());

    down['A'] = true;
    raw(0, 'A', 0);
    poll();
    assert(engine.activeKeys.count(PhysicalKey::A) && engine.totalKeystrokesToday == 2);
    down['A'] = false;
    raw(0, 'A', RI_KEY_BREAK);
    raw(0x1D, VK_CONTROL, RI_KEY_E1);
    raw(0x10, 0xFF, 0);
    assert(engine.activeKeys.empty());
    down[VK_OEM_102] = down[VK_LEFT] = down[VK_RCONTROL] = down[VK_F12] = true;
    poll();
    assert(engine.activeKeys.count(PhysicalKey::IsoBackslash));
    assert(engine.activeKeys.count(PhysicalKey::ArrowLeft));
    assert(engine.activeKeys.count(PhysicalKey::RightControl));
    assert(engine.activeKeys.count(PhysicalKey::F12));
    assert(engine.totalKeystrokesToday == 6);
    down[VK_OEM_102] = down[VK_LEFT] = down[VK_RCONTROL] = down[VK_F12] = false;
    poll();
    assert(engine.activeKeys.empty() && engine.pressedOrder.empty());
}
