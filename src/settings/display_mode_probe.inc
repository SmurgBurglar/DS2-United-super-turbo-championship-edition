// Dead Space 2 United by Richard Hafer.
// Local display-mode investigation, kept with the native settings work.
#include "../native_settings_displaymode.h"

// One pass over the rows the game builds itself. The display-mode row's value
// text carries the resolution and the refresh rate together, and this log names
// both halves plus the RVA of the game's formatter and handler so that row's
// option table can be read out of deadspace2.exe. Nothing here writes to game
// memory: the split menu rows land once those numbers are known.
bool ProbeText(const void* address, char* out, size_t size) {
    if (size < 2 || !Read(reinterpret_cast<uintptr_t>(address), out, size - 1)) return false;
    out[size - 1] = 0;
    if (!out[0]) return false;
    for (size_t i = 0; out[i]; ++i) {
        const unsigned char byte = static_cast<unsigned char>(out[i]);
        if (byte < 0x20 || byte == 0x7F) return false;
    }
    return true;
}

// The native formatter reads the row's value descriptor at +0x28; it only ever
// runs on a row the game built, so the call is guarded on its own.
const char* ProbeValueText(Row* row) {
    const char* value = nullptr;
    __try { value = row->text(reinterpret_cast<uint8_t*>(row) + 0x28, 0, 0); }
    __except (EXCEPTION_EXECUTE_HANDLER) { value = nullptr; }
    return value;
}

void ProbeVisualRows(void* screen) {
    static bool probed = false;
    if (probed) return;
    probed = true;
    auto& list = *reinterpret_cast<RowList*>(static_cast<uint8_t*>(screen) + kRowListOffset);
    if (!list.rows || list.count < kVisualsRows) {
        gate::Event("native settings: Visuals probe skipped, rows %d", list.rows ? list.count : -1);
        return;
    }
    for (int index = 0; index < kVisualsRows; ++index) {
        auto* row = list.rows + index;
        char label[40]{};
        if (!ProbeText(row->label, label, sizeof label)) continue;
        const uintptr_t actionAddress = reinterpret_cast<uintptr_t>(row->action);
        const uintptr_t textAddress = reinterpret_cast<uintptr_t>(row->text);
        const bool inImage = base && actionAddress > base && textAddress > base &&
                             actionAddress - base < 0x02000000 && textAddress - base < 0x02000000;
        gate::Event("native settings: Visuals row %d \"%s\" value %d cycle %u handler RVA %X formatter RVA %X in image %d",
                    index + 1, label, row->value, static_cast<unsigned int>(row->cycle),
                    actionAddress > base ? static_cast<unsigned int>(actionAddress - base) : 0u,
                    textAddress > base ? static_cast<unsigned int>(textAddress - base) : 0u,
                    inImage ? 1 : 0);
        if (!inImage) continue;
        char shown[40]{};
        if (!ProbeText(ProbeValueText(row), shown, sizeof shown)) continue;
        const auto split = settings_display::Parse(shown);
        gate::Event("native settings: Visuals row %d value \"%s\" resolution \"%s\" refresh \"%s\" combined %d",
                    index + 1, shown,
                    split.resolution.found ? split.resolution.text : "",
                    split.refresh.found ? split.refresh.text : "",
                    split.combined ? 1 : 0);
    }
}

