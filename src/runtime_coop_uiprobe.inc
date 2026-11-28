// Dead Space 2 United by Richard Hafer.
// [Shop] UiProbe (research, off by default): every ActionScript function the game calls in a
// movie, to plugins\DS2UiProbe.log, so the RIG menu's Database page can be fed the store.
// The calls go through one function (0x005C9FC0, cdecl: name, ?, the target movie or path, the
// count of values, then the values; RefreshObjectives is called so, 0x00A665EA). A hook on its
// first instruction reads the stack and writes nothing: the name, the target, the count, the first
// values (as text where one points to text) and who called it. Each name at most kPerName times.
namespace uiprobe {
bool on = false;
FILE* out = nullptr;
safetyhook::MidHook callHook;
constexpr uint32_t kAsCallRva = 0x1C9FC0;
// sub esp,98h / cmp dword ptr [0202F7C8h],0
const unsigned char kAsCallHead[] = {0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x83, 0x3D, 0xC8, 0xF7, 0x02, 0x02, 0x00};
constexpr unsigned kPerName = 40, kMaxLines = 8000, kNames = 512;
SRWLOCK lock = SRWLOCK_INIT;
struct Seen { uint32_t hash; unsigned count; };
Seen seen[kNames]{};
volatile LONG lines = 0, calls = 0;
uint32_t Hash(const char* s) {
    uint32_t h = 2166136261u;
    for (; *s; ++s) h = (h ^ static_cast<unsigned char>(*s)) * 16777619u;
    return h ? h : 1;
}
// Text at p when it looks like text (printable, ended), else "".
void TextAt(uint32_t p, char* buf, size_t size) {
    buf[0] = 0;
    if (p < 0x10000) return;
    char t[64]{};
    if (!Read(p, t, sizeof(t) - 1)) return;
    size_t n = 0;
    while (n < sizeof(t) - 1 && t[n] && static_cast<unsigned char>(t[n]) >= 32 && static_cast<unsigned char>(t[n]) < 127) ++n;
    if (n >= 2 && (n == sizeof(t) - 1 || t[n] == 0)) std::snprintf(buf, size, "\"%.*s\"", static_cast<int>(n), t);
}
int Filter(unsigned) { return EXCEPTION_EXECUTE_HANDLER; }
void OnCallInner(uint32_t esp) {
    uint32_t a[12]{};   // return address, name, ?, target, count, values...
    if (!Read(esp, a, sizeof(a))) return;
    char name[64] = "";
    TextAt(a[1], name, sizeof(name));
    if (!name[0]) return;
    const uint32_t h = Hash(name);
    AcquireSRWLockExclusive(&lock);
    Seen* s = nullptr;
    for (auto& e : seen) if (e.hash == h || !e.hash) { s = &e; break; }
    bool write = false;
    if (s) {
        if (!s->hash) s->hash = h;
        write = s->count++ < kPerName;
    }
    ReleaseSRWLockExclusive(&lock);
    InterlockedIncrement(&calls);
    if (!write || InterlockedIncrement(&lines) > static_cast<LONG>(kMaxLines)) return;
    char target[72] = "", values[400] = "";
    TextAt(a[3], target, sizeof(target));
    const unsigned count = a[4] < 32 ? a[4] : 0;
    int used = 0;
    for (unsigned i = 0; i < count && i < 7 && used >= 0 && used < static_cast<int>(sizeof(values)) - 80; ++i) {
        char text[72];
        TextAt(a[5 + i], text, sizeof(text));
        used += std::snprintf(values + used, sizeof(values) - used, " [%u] %08X%s%s", i, a[5 + i], text[0] ? " " : "", text);
    }
    AcquireSRWLockExclusive(&lock);
    std::fprintf(out, "%8lu %s(%u values) target %08X%s%s, arg2 %08X, from %08X:%s\n", static_cast<unsigned long>(GetTickCount()), name, count, a[3],
                 target[0] ? " " : "", target, a[2], a[0], values);
    std::fflush(out);
    ReleaseSRWLockExclusive(&lock);
}
void OnCall(safetyhook::Context& ctx) {
    if (!on) return;
    __try {
        OnCallInner(static_cast<uint32_t>(ctx.esp));
    } __except (Filter(GetExceptionCode())) {
    }
}
void Install(FILE* log, const std::string& ini) {
    if (GetPrivateProfileIntA("Shop", "UiProbe", 0, ini.c_str()) == 0) return;
    const size_t slash = ini.find_last_of("\\/");
    const std::string path = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2UiProbe.log";
    out = _fsopen(path.c_str(), "w", _SH_DENYWR);
    if (!out) { std::fprintf(log, "ui probe: could not open %s\n", path.c_str()); return; }
    std::fprintf(out, "DS2 United UI probe ([Shop] UiProbe=1): the movie calls. Open the RIG menu's Database page, browse its tabs and entries, then quit and send this file.\n");
    on = hook_site::InstallMid(log, "ui probe ActionScript call", base + kAsCallRva, kAsCallHead, sizeof(kAsCallHead), OnCall, callHook);
    std::fprintf(log, "ui probe %s (%s)\n", on ? "ON" : "OFF (the call site did not verify)", path.c_str());
}
void WriteDiagnostics(FILE* log) {
    if (!on) return;
    static LONG last = -1;
    if (calls / 100 == last) return;
    last = calls / 100;
    std::fprintf(log, "ui probe calls=%ld lines=%ld\n", calls, lines);
}
}  // namespace uiprobe
