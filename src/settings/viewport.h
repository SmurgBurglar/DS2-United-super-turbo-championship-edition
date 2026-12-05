// Dead Space 2 United by Richard Hafer.
#pragma once

namespace settings_viewport {
// Keep the final window full, even when the last page has only a few rows.
struct Window {
    int first;
    int size;

    constexpr int Slot(int logical) const {
        return logical >= first && logical - first < size ? logical - first : -1;
    }
    constexpr int Row(int slot) const {
        return slot >= 0 && slot < size ? first + slot : -1;
    }
};

constexpr Window AtSelection(int total, int slots, int selected) {
    if (total <= 0 || slots <= 0) return {0, 0};
    if (total <= slots) return {0, total};
    if (selected < 0 || selected >= total) return {0, slots};
    const int page = (selected / slots) * slots;
    return {page < total - slots ? page : total - slots, slots};
}
}  // namespace settings_viewport
