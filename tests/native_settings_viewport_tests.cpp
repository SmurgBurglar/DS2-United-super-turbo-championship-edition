// Dead Space 2 United by Richard Hafer.
#include "settings/viewport.h"
#include "settings/quick_turn.h"
#include "settings/ini_watch.h"
#include <cassert>

void CheckIniWatch() {
    char dir[MAX_PATH]{}, file[MAX_PATH]{};
    const DWORD dirLength = GetTempPathA(MAX_PATH, dir);
    assert(dirLength && dirLength < MAX_PATH);
    assert(GetTempFileNameA(dir, "ds2", 0, file));
    assert(DeleteFileA(file));
    settings_ini::Watch watch;
    watch.Start(file);
    assert(!watch.Changed(file, 1000));

    HANDLE handle = CreateFileA(file, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(handle != INVALID_HANDLE_VALUE);
    assert(CloseHandle(handle));
    assert(!watch.Changed(file, 1500)); // The scan is throttled.
    assert(watch.Changed(file, 2000));
    assert(!watch.Changed(file, 3000));

    handle = CreateFileA(file, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(handle != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    assert(WriteFile(handle, "x", 1, &written, nullptr) && written == 1);
    assert(CloseHandle(handle));
    assert(watch.Changed(file, 4000));

    // 0.1.3.399: a writer that applies its own change takes its write as seen.
    assert(watch.Same(file));
    handle = CreateFileA(file, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(handle != INVALID_HANDLE_VALUE);
    SetFilePointer(handle, 0, nullptr, FILE_END);
    assert(WriteFile(handle, "y", 1, &written, nullptr) && written == 1);
    assert(CloseHandle(handle));
    assert(!watch.Same(file));
    watch.Start(file);
    assert(watch.Same(file));
    assert(!watch.Changed(file, 6000));
    assert(DeleteFileA(file));
    assert(!watch.Same(file));
    assert(!watch.Changed(file, 7000));
}

void CheckQuickTurn() {
    using namespace settings_quick_turn;
    assert(ReadMode(0) == Mode::Off);
    assert(ReadMode(1) == Mode::Directional && ReadMode(360) == Mode::Directional);
    assert(ReadMode(180) == Mode::HalfTurn && ReadMode(90) == Mode::Snap90 && ReadMode(45) == Mode::Snap45);
    assert(ReadMode(22) == Mode::Off);
    const float yaw = kPi * 27.0f / 180.0f;
    const float right = std::sin(yaw), forward = std::cos(yaw);
    assert(std::fabs(Yaw(Mode::Directional, right, forward) - yaw) < 0.001f);
    assert(Yaw(Mode::HalfTurn, right, forward) == kPi);
    assert(Yaw(Mode::HalfTurn, 0.0f, 0.0f) == 0.0f);
    assert(Yaw(Mode::Snap90, right, forward) == 0.0f);
    assert(Yaw(Mode::Snap90, -1.0f, 0.1f) == -kPi / 2.0f);
    assert(Yaw(Mode::Snap45, right, forward) == kPi / 4.0f);

    constexpr uint16_t run = 0x800, use = 0x20;
    assert(ReadTrigger(0) == Trigger::Run);
    assert(ReadTrigger(1) == Trigger::Use);
    assert(ReadTrigger(2) == Trigger::Click);   // legacy "both" now selects Click.
    assert(ReadTrigger(3) == Trigger::Locator);
    assert(ReadTrigger(9) == Trigger::Run);
    assert(ButtonMask(ReadTrigger(0), run, use) == run);
    assert(ButtonMask(ReadTrigger(1), run, use) == use);
    assert(ButtonMask(ReadTrigger(2), run, use) == 0);   // Click and Locator watch a physical press.
    assert(ButtonMask(ReadTrigger(3), run, use) == 0);
    assert(Pressed(run | use, run));
    assert(Pressed(run | use, use));
    assert(Pressed(kStickClick, 0));
    assert(!Pressed(run | use, run | use));
    assert(!Pressed(use, run | use));
    assert(Pressed(use, 0));

    InputEdge edge;
    constexpr Selection run90{Mode::Snap90, Trigger::Run};
    constexpr Selection click90{Mode::Snap90, Trigger::Click};
    constexpr Selection locator45{Mode::Snap45, Trigger::Locator};
    assert(!edge.Update(run90, 1, 15, 0));
    assert(edge.Update(run90, 1, 15, run));
    assert(!edge.Update(click90, 1, 15, run | use));
    assert(!edge.Update(click90, 1, 15, run | use));
    assert(!edge.Update(click90, 1, 15, run));
    assert(edge.Update(click90, 1, 15, kStickClick));
    assert(!edge.Update(locator45, 1, 15, kStickClick));
    assert(!edge.Update(locator45, 1, 0, kStickClick));
    edge = {}; // Disabled or unavailable input, then re-enabled with the locator held.
    assert(!edge.Update(locator45, 1, 0, kStickClick));
    assert(!edge.Update(locator45, 1, 0, 0));
    assert(edge.Update(locator45, 1, 0, kStickClick));
}

int main() {
    using settings_viewport::AtSelection;
    assert(AtSelection(0, 7, 0).size == 0);
    assert(AtSelection(4, 7, 2).size == 4);

    const auto visuals = AtSelection(9, 7, 8);
    assert(visuals.first == 2 && visuals.Slot(0) == -1);
    assert(visuals.Slot(7) == 5 && visuals.Slot(8) == 6);
    assert(visuals.Row(6) == 8 && visuals.Row(7) == -1);
    assert(AtSelection(9, 7, 0).Row(0) == 0);

    // 0.1.3.399: an Extra page filled with blank rows to whole windows starts each window
    // with its own first row (14 rows showed rows 7-14 as the second window).
    assert(AtSelection(14, 8, 8).first == 6);
    assert(AtSelection(16, 8, 8).first == 8 && AtSelection(16, 8, 8).Slot(8) == 0);
    assert(AtSelection(22, 11, 11).first == 11 && AtSelection(22, 11, 21).first == 11);
    assert(AtSelection(8, 8, 3).first == 0 && AtSelection(8, 8, 3).size == 8);

    const auto controls = AtSelection(10, 8, 9);
    assert(controls.first == 2 && controls.Row(7) == 9);
    assert(AtSelection(10, 8, -1).first == 0);
    const auto extendedControls = AtSelection(11, 11, 10);
    assert(extendedControls.first == 0 && extendedControls.Row(7) == 7);
    assert(extendedControls.Slot(8) == 8 && extendedControls.Slot(9) == 9 && extendedControls.Slot(10) == 10);
    const auto extendedVisuals = AtSelection(9, 9, 8);
    assert(extendedVisuals.first == 0 && extendedVisuals.Slot(8) == 8);

    for (int total = 1; total < 50; ++total) {
        for (int selected = 0; selected < total; ++selected) {
            const auto window = AtSelection(total, 7, selected);
            assert(window.Slot(selected) >= 0);
            for (int slot = 0; slot < window.size; ++slot) {
                assert(window.Row(slot) < total);
                assert(window.Slot(window.Row(slot)) == slot);
            }
        }
    }
    CheckQuickTurn();
    CheckIniWatch();
}
