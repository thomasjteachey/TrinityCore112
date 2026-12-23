// From an x64 MSVC shell: cl /Zs /std:c++17 /I"<Mados source root>" test_dualsense.cpp
// These run in constant evaluation, with no executable or controller required.
#include "Engine/Source/Os/Win64/DualSense.h"

static_assert(DualSense::Supported(0x054c, 0x0ce6));
static_assert(DualSense::Supported(0x054c, 0x0df2));
static_assert(!DualSense::Supported(0x054c, 0x09cc)); // DualShock 4
static_assert(!DualSense::Supported(0x045e, 0x0ce6));

constexpr bool CheckLayouts() {
    // Same input in all four wire layouts. Counters and padding are not controls.
    const BYTE usb[64] = {1, 0, 255, 255, 0, 41, 217, 0xaa, 0x21, 0x90, 0xfc};
    const BYTE simple[10] = {1, 0, 255, 255, 0, 0x21, 0x90, 0xfc, 41, 217};
    const BYTE padded[78] = {1, 0, 255, 255, 0, 0x21, 0x90, 0xfc, 41, 217, 0xff};
    const BYTE enhanced[78] = {0x31, 0xab, 0, 255, 255, 0, 41, 217, 0xaa, 0x21, 0x90, 0xfc};
    const BYTE* reports[] = {usb, simple, padded, enhanced};
    const UINT sizes[] = {64, 10, 78, 78};
    for (int i = 0; i < 4; ++i) {
        XINPUT_GAMEPAD pad{};
        if (!DualSense::Decode(reports[i], sizes[i], pad)
            || pad.wButtons != (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_RIGHT_THUMB
                              | XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT)
            || pad.bLeftTrigger != 41 || pad.bRightTrigger != 217
            || pad.sThumbLX != -32768 || pad.sThumbLY != -32768
            || pad.sThumbRX != 32767 || pad.sThumbRY != 32767) {
            return false;
        }
    }
    return true;
}
static_assert(CheckLayouts());

constexpr bool CheckControls() {
    BYTE report[10] = {1, 128, 128, 128, 128, 8};
    XINPUT_GAMEPAD pad{};
    // North clockwise through north-west, then centred.
    const WORD dpad[] = {1, 9, 8, 10, 2, 6, 4, 5, 0};
    for (BYTE i = 0; i <= 8; ++i) {
        report[5] = i;
        if (!DualSense::Decode(report, 10, pad) || pad.wButtons != dpad[i]) return false;
    }
    const WORD face[] = {XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_Y};
    for (int i = 0; i < 4; ++i) {
        report[5] = static_cast<BYTE>(8 | (0x10 << i));
        if (!DualSense::Decode(report, 10, pad) || pad.wButtons != face[i]) return false;
    }
    report[5] = 8;
    const WORD controls[] = {XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
        0, 0, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB};
    for (int i = 0; i < 8; ++i) {
        report[6] = static_cast<BYTE>(1 << i);
        if (!DualSense::Decode(report, 10, pad) || pad.wButtons != controls[i]
            || pad.bLeftTrigger != (i == 2 ? 255 : 0) || pad.bRightTrigger != (i == 3 ? 255 : 0)) return false;
    }
    report[6] = 0x0c;
    for (int i = 1; i < 255; ++i) {
        report[8] = static_cast<BYTE>(i);
        report[9] = static_cast<BYTE>(255 - i);
        if (!DualSense::Decode(report, 10, pad) || pad.bLeftTrigger != i || pad.bRightTrigger != 255 - i) return false;
    }
    return true;
}
static_assert(CheckControls());

constexpr bool CheckStream() {
    const BYTE pair[] = {1, 128, 128, 128, 128, 8, 0, 0, 0, 0,
                         1, 128, 128, 128, 128, 0x28, 0, 0, 0, 0};
    const BYTE badId[78] = {0x11};
    const BYTE bt[78] = {0x31};
    DualSense::Reader reader{};
    XINPUT_GAMEPAD pad{};
    if (DualSense::Decode(nullptr, 0, pad) || DualSense::Decode(pair, 9, pad)
        || DualSense::Decode(bt, 64, pad) || DualSense::Decode(badId, 78, pad)) return false;
    reader.Receive(1, pair, 19, 10, 2, 0);
    reader.Receive(1, pair, 20, 0, 2, 0);
    reader.Receive(1, pair, 20, 10, 0xffffffff, 0);
    if (reader.Read(0, pad)) return false;

    reader.Receive(1, pair, 20, 10, 2, 10);
    reader.Receive(2, pair, 10, 10, 1, 11);
    reader.Remove(2);
    if (!reader.Read(12, pad) || pad.wButtons != XINPUT_GAMEPAD_A) return false;
    reader.Remove(1);
    reader.Receive(2, pair, 10, 10, 1, 13);
    if (reader.Read(14, pad) || !reader.Read(15, pad) || pad.wButtons
        || pad.sThumbLX < -130 || pad.sThumbLX > 130 || pad.sThumbLY < -130 || pad.sThumbLY > 130) return false;

    // Timeouts must release a held button, even across the millisecond clock wrap.
    reader.Receive(2, pair + 10, 10, 10, 1, 0xfffffff0u);
    reader.Receive(2, badId, 78, 78, 1, 500);
    return reader.Read(983, pad) && pad.wButtons == XINPUT_GAMEPAD_A && !reader.Read(984, pad);
}
static_assert(CheckStream());
