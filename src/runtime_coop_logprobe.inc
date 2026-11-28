// Dead Space 2 United by Richard Hafer.
// [Shop] LogProbe (research, off by default): how the RIG menu's Database (log) page fills its
// rows. Writes plugins\DS2LogProbe.log. The hooks are the store's (runtime_coop_shopdb.inc, which
// installs them for this probe too): every page action but the per-frame ones, every row's entry
// (with one entry and its data dumped), and the store's own rows among them.
namespace logprobe {
bool on = false;
FILE* out = nullptr;
SRWLOCK lock = SRWLOCK_INIT;
volatile LONG actions = 0, rows = 0, lines = 0, faults = 0;
constexpr LONG kMaxLines = 6000;
bool dumped = false;

int Filter(unsigned) { InterlockedIncrement(&faults); return EXCEPTION_EXECUTE_HANDLER; }
bool Line() { return out && InterlockedIncrement(&lines) <= kMaxLines; }
void Text(uint32_t p, char* buf, size_t size) {
    buf[0] = 0;
    char t[96]{};
    if (p < 0x10000 || !Read(p, t, sizeof(t) - 1)) return;
    size_t n = 0;
    while (n < sizeof(t) - 1 && t[n] && static_cast<unsigned char>(t[n]) >= 32 && static_cast<unsigned char>(t[n]) < 127) ++n;
    std::snprintf(buf, size, "\"%.*s\"%s", static_cast<int>(n), t, (n < sizeof(t) - 1 && t[n]) ? "+binary" : "");
}
// The state machine's fields: +0x50 the player, +0x6C the layout, +0x7C the tab's list (a
// reference: the list is 0x10 before it), +0x8C the visible rows, +0x138 the cursor's index,
// +0x13C the chapter, +0x140 the cursor's row, +0x144/+0x14C the tab's position and the tab count.
void ActionInner(uint32_t esp, uint32_t sm) {
    uint32_t action = 0;
    if (!Read(esp + 0x10, &action, 4)) return;
    InterlockedIncrement(&actions);
    if (action == 0x2A || action == 0x20 || action == 0x2B || action == 0x2C) return;   // every frame
    uint32_t ref = 0, visible = 0, cursor = 0, chapter = 0, cursorRow = 0, tabPos = 0, tabCount = 0, list = 0, count[2]{};
    Read(sm + 0x7C, &ref, 4);
    Read(sm + 0x8C, &visible, 4);
    Read(sm + 0x138, &cursor, 4);
    Read(sm + 0x13C, &chapter, 4);
    Read(sm + 0x140, &cursorRow, 4);
    Read(sm + 0x144, &tabPos, 4);
    Read(sm + 0x14C, &tabCount, 4);
    if (ref > 0x10) {
        list = ref - 0x10;
        Read(list + 0x58, &count[0], 4);
        Read(list + 0x70, &count[1], 4);
    }
    if (!Line()) return;
    AcquireSRWLockExclusive(&lock);
    std::fprintf(out, "%8lu action %02X sm %08X: chapter %u tab %u of %u, cursor %u (row %u), visible %u, list %08X (%u/%u entries)\n",
                 static_cast<unsigned long>(GetTickCount()), action, sm, chapter, tabPos, tabCount, cursor, cursorRow, visible, list, count[0], count[1]);
    std::fflush(out);
    ReleaseSRWLockExclusive(&lock);
}
void ActionSeen(uint32_t esp, uint32_t sm) {
    if (!on) return;
    __try {
        ActionInner(esp, sm);
    } __except (Filter(GetExceptionCode())) {
    }
}
void Dump(uint32_t entry) {
    unsigned char b[0x370]{};
    if (!Read(entry, b, sizeof(b))) { std::fprintf(out, "  (%08X not readable)\n", entry); return; }
    std::fprintf(out, "  %08X, 0x370 bytes:\n", entry);
    for (unsigned o = 0; o < sizeof(b); o += 16) {
        std::fprintf(out, "  +%03X", o);
        for (unsigned i = 0; i < 16; i += 4) {
            uint32_t v;
            std::memcpy(&v, b + o + i, 4);
            std::fprintf(out, " %08X", v);
        }
        std::fprintf(out, "\n");
    }
}
void RowInner(uint32_t entry, uint32_t text, uint32_t esp) {
    uint32_t row = 0, vtable = 0, data = 0, flags = 0, icon[4]{};
    Read(esp, &row, 4);   // the row index when 0x00EC2B20 lays out the list (its ebx, saved)
    Read(entry, &vtable, 4);
    Read(entry + 0xC, &data, 4);
    if (data) {
        Read(data + 0x30C, &flags, 4);
        Read(data + 0x28C, icon, 16);
    }
    InterlockedIncrement(&rows);
    if (!Line()) return;
    char shown[128];
    Text(text, shown, sizeof(shown));
    AcquireSRWLockExclusive(&lock);
    std::fprintf(out, "%8lu row %u: entry %08X vtable %08X data %08X flags %08X data+28C %08X-%08X text %s\n", static_cast<unsigned long>(GetTickCount()),
                 row < 100 ? row : 99u, entry, vtable, data, flags, icon[0], icon[1], shown);
    if (!dumped) {
        dumped = true;
        Dump(entry);
        if (data) {
            std::fprintf(out, "  its data:\n");
            Dump(data);
        }
    }
    std::fflush(out);
    ReleaseSRWLockExclusive(&lock);
}
void RowSeen(uint32_t entry, uint32_t text, uint32_t esp) {
    if (!on) return;
    __try {
        RowInner(entry, text, esp);
    } __except (Filter(GetExceptionCode())) {
    }
}
// The 3D elements spawned right after the Database page opened (0x00B94010): who spawned which
// GUID; the RIG menu's Database icon is among them.
void SpawnSeen(uint32_t from, uint32_t parent, const uint32_t* guid) {
    if (!on || !Line()) return;
    AcquireSRWLockExclusive(&lock);
    std::fprintf(out, "%8lu spawn from %08X parent %08X guid %08X-%08X-%08X-%08X\n", static_cast<unsigned long>(GetTickCount()), from, parent, guid[0], guid[1], guid[2],
                 guid[3]);
    std::fflush(out);
    ReleaseSRWLockExclusive(&lock);
}
// The texts the menus copied (0x006F4230) right after the Database page opened, with who copied.
void TextSeen(uint32_t esp, uint32_t text) {
    if (!on || !Line()) return;
    uint32_t from = 0;
    Read(esp, &from, 4);
    char shown[128];
    Text(text, shown, sizeof(shown));
    AcquireSRWLockExclusive(&lock);
    std::fprintf(out, "%8lu text from %08X: %08X %s\n", static_cast<unsigned long>(GetTickCount()), from, text, shown);
    std::fflush(out);
    ReleaseSRWLockExclusive(&lock);
}
bool Wanted(const std::string& ini) { return GetPrivateProfileIntA("Shop", "LogProbe", 0, ini.c_str()) > 0; }
void Install(FILE* log, const std::string& ini) {
    if (!Wanted(ini)) return;
    const size_t slash = ini.find_last_of("\\/");
    const std::string path = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2LogProbe.log";
    out = _fsopen(path.c_str(), "w", _SH_DENYWR);
    if (!out) { std::fprintf(log, "log probe: could not open %s\n", path.c_str()); return; }
    std::fprintf(out, "DS2 United Database page probe ([Shop] LogProbe=1; needs [Shop] Enabled=1, whose hooks it uses). Open the RIG menu's Database page, "
                      "change tabs, scroll, select; visit the game's own store too (every kind of 3D element is logged once); then quit and send this file.\n");
    std::fflush(out);
    on = true;
    std::fprintf(log, "log probe on (%s)\n", path.c_str());
}
void WriteDiagnostics(FILE* log) {
    if (!on) return;
    static LONG last = -1;
    const LONG sum = actions + rows * 7 + faults * 13;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "log probe actions=%ld rows=%ld lines=%ld faults=%ld\n", actions, rows, lines, faults);
}
}  // namespace logprobe
