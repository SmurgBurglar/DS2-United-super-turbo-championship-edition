// Dead Space 2 United by Richard Hafer.
// Effect colours ([Visuals] StasisColor, KinesisColor, LaserColor, WeaponColor and one key per
// gun, BloodColor; analysis/DS2_FX_COLORS_2026-10-15.md). Every effect buffer passes
// TFXSequencer::PatchInit 0x006DA2C0 (cdecl(data), AL, only caller VFXManager::LoadInit
// 0x006A0B66) once when its stream loads, and the engine keeps using that buffer in place.
// Before the original runs the records still carry their tags and relative offsets: the
// first 16 bytes are the packed effect name (generated_fx_colors.h, tools/build_fx_colors.py),
// the record count is the byte at +0x1C, the record table starts at +0x40 (0x24 per entry,
// entry+0 = offset from the buffer), a record is tag(4) version(4) and its params at +0x0C.
// Each chromatic colour of a listed effect is turned about the grey axis onto the chosen hue,
// so a particle's start, minimum, maximum and delta stay consistent. Blood records (red band)
// take BloodColor, the blood textures go through rigcolor's texture hook.
namespace overlay { void ShowNote(const char* text, DWORD ms); }   // runtime_coop_overlay.inc: the step's colour name
namespace fxcolor {
constexpr uint32_t kPatchInitRva = 0x2DA2C0;
// sub esp,0x10 / push ebx / push ebp / xor ebx,ebx / push esi / push edi / mov edi,[esp+0x24] / and [edi+0x38],...
const unsigned char kPatchInitBytes[] = {0x83, 0xEC, 0x10, 0x53, 0x55, 0x33, 0xDB, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x24, 0x81, 0x67, 0x38};
using ds2fx::kGroupCount;

struct Choice { const char* name; float hue, saturation, value; };   // hue < 0: grey with value as gain
const Choice kChoices[] = {
    {"red", 2.0f, 1.0f, 1.0f},     {"orange", 26.0f, 1.0f, 1.0f}, {"yellow", 50.0f, 1.0f, 0.85f}, {"lime", 95.0f, 1.0f, 0.9f},
    {"green", 130.0f, 1.0f, 1.0f}, {"blue", 215.0f, 1.0f, 1.0f},  {"purple", 275.0f, 1.0f, 1.0f}, {"pink", 320.0f, 1.0f, 1.0f},
    {"white", -1.0f, 0.0f, 1.4f},  {"gray", -1.0f, 0.0f, 0.75f},
};
struct Xform { const Choice* choice = nullptr; float angle = 0.0f; };
Xform xforms[kGroupCount];
bool installed = false, throwTrail = false;
safetyhook::InlineHook patchHook;

volatile LONG loads = 0, matched[kGroupCount]{}, records[kGroupCount]{}, keys[kGroupCount]{}, bloodRecords = 0;
volatile LONG skippedGrey = 0, skippedBand = 0, versionMismatch = 0, badTables = 0, faults = 0;
constexpr unsigned kNamesPerGroup = 4;
volatile LONG namedSlots[kGroupCount]{};
const char* firstNames[kGroupCount][kNamesPerGroup]{};

// Hue as an angle in the chroma plane, 0 red, 120 green, 240 blue.
float HueAngle(float r, float g, float b) {
    float a = std::atan2(1.7320508f * (g - b), 2.0f * r - g - b) * 57.29578f;
    return a < 0.0f ? a + 360.0f : a;
}
bool Grey(float r, float g, float b) {
    const float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
    return mx <= 0.0f || mx - mn < 0.05f * mx;
}
bool RedBand(float angle) { return angle >= 330.0f || angle <= 35.0f; }

// The matrix that turns `from` degrees onto the choice's hue, with its saturation and value.
struct Matrix { float m[9]; float saturation, value; bool grey; };
Matrix Build(const Xform& x, float from) {
    Matrix out{};
    out.value = x.choice->value;
    out.saturation = x.choice->saturation;
    out.grey = x.choice->hue < 0.0f;
    if (out.grey) return out;
    const float t = (x.angle - from) / 57.29578f, c = std::cos(t), s = std::sin(t), k = (1.0f - c) / 3.0f, q = s / 1.7320508f;
    const float m[9] = {c + k, k - q, k + q, k + q, c + k, k - q, k - q, k + q, c + k};
    std::memcpy(out.m, m, sizeof(m));
    return out;
}
void Apply(const Matrix& m, float* v, float lo, float hi) {
    const float mean = (v[0] + v[1] + v[2]) / 3.0f;
    float n[3];
    if (m.grey) {
        n[0] = n[1] = n[2] = mean;
    } else {
        for (int r = 0; r < 3; ++r) n[r] = m.m[r * 3] * v[0] + m.m[r * 3 + 1] * v[1] + m.m[r * 3 + 2] * v[2];
        for (int r = 0; r < 3; ++r) n[r] = mean + (n[r] - mean) * m.saturation;
    }
    for (int r = 0; r < 3; ++r) v[r] = std::min(hi, std::max(lo, n[r] * m.value));
}

const ds2fx::Effect* Find(const uint8_t* key) {
    unsigned lo = 0, hi = ds2fx::kEffectCount;
    while (lo < hi) {
        const unsigned mid = lo + (hi - lo) / 2;
        const int c = std::memcmp(ds2fx::kEffects[mid].key, key, 16);
        if (c == 0) return &ds2fx::kEffects[mid];
        if (c < 0) lo = mid + 1; else hi = mid;
    }
    return nullptr;
}

// One record type: its tag, version, the colour fields in its params and whether they are 0..255.
struct Field { uint32_t offset; bool signedDelta; };
struct Kind { uint32_t tag, version; Field fields[2]; unsigned count; };
constexpr uint32_t Tag(char a, char b, char c) { return static_cast<uint32_t>(a) | static_cast<uint32_t>(b) << 8 | static_cast<uint32_t>(c) << 16 | 0x2E000000u; }
const Kind kKinds[] = {
    {Tag('m', 'e', 'b'), 9, {{0x50, false}}, 1},                  // beam color (4th float: intensity)
    {Tag('g', 't', 'l'), 1, {{0x78, false}}, 1},                  // lightning
    {Tag('t', 'i', 'l'), 10, {{0x44, false}, {0x84, false}}, 2},  // light, shadow colour
    {Tag('c', 'l', 'f'), 10, {{0x20, false}}, 1},                 // corona
    {Tag('l', 'r', 't'), 11, {{0x48, false}}, 1},                 // trail
    {Tag('a', 'r', 't'), 0, {{0x14, false}}, 1},                  // tracer
    {Tag('p', 'm', 'i'), 14, {{0x98, false}}, 1},                 // impact, decal
    {Tag('r', 'c', 's'), 6, {{0x20, false}, {0x44, true}}, 2},    // screen colour and its delta
};
constexpr uint32_t kParticleTag = Tag('t', 'r', 'p'), kParticleVersion = 0x24;

// The transform for one record of an effect, or null when it stays.
const Xform* XformFor(const ds2fx::Effect& e, float angle) {
    const Xform& blood = xforms[ds2fx::kBlood];
    if (e.blood && blood.choice && RedBand(angle)) return &blood;
    if (e.group == ds2fx::kBlood) {
        InterlockedIncrement(&skippedBand);
        return nullptr;
    }
    if (e.group == ds2fx::kKinesisThrow && !throwTrail) return nullptr;
    return xforms[e.group].choice ? &xforms[e.group] : nullptr;
}
void Count(const Xform* x, const ds2fx::Effect& e, LONG changed) {
    const unsigned g = x == &xforms[ds2fx::kBlood] ? ds2fx::kBlood : e.group;
    if (g == ds2fx::kBlood) InterlockedIncrement(&bloodRecords);
    InterlockedIncrement(&records[g]);
    InterlockedExchangeAdd(&keys[g], changed);
}

void Particle(const ds2fx::Effect& e, uint8_t* rec, uint32_t length) {
    uint32_t version = 0, paramsAt = 0, colourAt = 0;
    std::memcpy(&version, rec + 4, 4);
    std::memcpy(&paramsAt, rec + 0x10, 4);
    std::memcpy(&colourAt, rec + 0x14, 4);
    if (version != kParticleVersion || (paramsAt != 0x10 && paramsAt != 0x18) || colourAt - paramsAt != 0x1C0) {
        InterlockedIncrement(&versionMismatch);
        return;
    }
    if (length && 0x0C + paramsAt + 0x210 > length) { InterlockedIncrement(&badTables); return; }
    float* f = reinterpret_cast<float*>(rec + 0x0C + paramsAt + 0x1D0);   // delta, min, max, start: 4 floats each
    const float* ref = !Grey(f[12], f[13], f[14]) ? f + 12 : !Grey(f[8], f[9], f[10]) ? f + 8 : !Grey(f[4], f[5], f[6]) ? f + 4 : nullptr;
    if (!ref) { InterlockedIncrement(&skippedGrey); return; }
    const float angle = HueAngle(ref[0], ref[1], ref[2]);
    const Xform* x = XformFor(e, angle);
    if (!x) return;
    const Matrix m = Build(*x, angle);
    Apply(m, f, -255.0f, 255.0f);
    for (int k = 1; k < 4; ++k) Apply(m, f + 4 * k, 0.0f, 255.0f);
    Count(x, e, 4);
}
void Other(const ds2fx::Effect& e, uint8_t* rec, const Kind& kind, uint32_t length) {
    uint32_t version = 0;
    std::memcpy(&version, rec + 4, 4);
    if (version != kind.version) { InterlockedIncrement(&versionMismatch); return; }
    float* main = reinterpret_cast<float*>(rec + 0x0C + kind.fields[0].offset);
    if (length && 0x0C + kind.fields[kind.count - 1].offset + 12 > length) { InterlockedIncrement(&badTables); return; }
    if (Grey(main[0], main[1], main[2])) { InterlockedIncrement(&skippedGrey); return; }
    const float angle = HueAngle(main[0], main[1], main[2]);
    const Xform* x = XformFor(e, angle);
    if (!x) return;
    const Matrix m = Build(*x, angle);
    for (unsigned i = 0; i < kind.count; ++i) {
        float* v = reinterpret_cast<float*>(rec + 0x0C + kind.fields[i].offset);
        Apply(m, v, kind.fields[i].signedDelta ? -64.0f : 0.0f, 64.0f);
    }
    Count(x, e, static_cast<LONG>(kind.count));
}

// --- the RGB cycle ([Visuals] RgbCycle, 26.11.) ---
// Every colour of an effect in the holograms' blue band (hue 160..235: the RIG menu, the tutorial
// boxes, the store message, the ammo counter, the air meter's box, the laser, stasis) and every
// colour of the listed stasis and laser effects is remembered as it loads (its address in the
// buffer the engine keeps using, its original); a tick turns them all around the grey axis by a
// hue that goes once round every RgbCycleSeconds. A colour is only written again where memory
// still holds what was written last (a buffer freed with its stream is never touched again).
struct CycleSlot { float* at; float original[3]; float last[3]; float lo, hi; int effect; float baseHue; };
std::vector<CycleSlot> cycle;
SRWLOCK cycleLock = SRWLOCK_INIT;
bool cycleOn = false, cycleSteps = true;
// RgbCycleMode 2 (identify, 27.11. (5)): every effect not yet written down alternates between a pair of
// named colours of its own (12 hues, 132 pairs, given out in load order), once a second; the pairs
// go to plugins\DS2HologramColours.txt ("name: RED / CYAN"). An effect named in [Visuals]
// RgbDocumented (its name as that file writes it, comma separated) is never touched again.
int cycleMode = 2;
std::string colourFile;
std::vector<std::string> documented;
int nextEffectId = 0, collectingEffect = -1;
float collectingHue = 190.0f;
struct NamedHue { const char* name; float hue; };
const NamedHue kPairHues[12] = {{"RED", 0.0f}, {"ORANGE", 30.0f}, {"YELLOW", 60.0f}, {"LIME", 90.0f}, {"GREEN", 120.0f}, {"TEAL", 160.0f},
                                {"CYAN", 190.0f}, {"SKY", 210.0f}, {"BLUE", 240.0f}, {"PURPLE", 275.0f}, {"MAGENTA", 300.0f}, {"PINK", 330.0f}};
void PairOf(int id, int& a, int& b) {
    const int p = id % 132;
    a = p % 12;
    b = (a + 1 + p / 12) % 12;
}
float cycleSeconds = 6.0f;
volatile LONG cycleSlots = 0, cycleDropped = 0, cycleWrites = 0, cycleEffects = 0, cycleNameLines = 0;
bool HoloBand(float angle) { return angle >= 160.0f && angle <= 235.0f; }
void CycleAdd(float* v, float lo, float hi) {
    if (cycle.size() >= 60000) return;
    CycleSlot c{v, {v[0], v[1], v[2]}, {v[0], v[1], v[2]}, lo, hi, collectingEffect, collectingHue};
    cycle.push_back(c);
    InterlockedIncrement(&cycleSlots);
}
// One effect buffer, before the patch: its coloured records (holograms' band, or a listed stasis /
// laser effect whatever its hue) remembered. `forced`: every chromatic colour of it.
void CycleCollect(uint8_t* data, bool forced) {
    const unsigned n = data[0x1C];
    if (!n || n > 63) return;
    char effectName[17]{};
    for (int i = 0; i < 16; ++i) effectName[i] = data[i] >= 32 && data[i] < 127 && data[i] != ',' ? static_cast<char>(data[i]) : '.';
    for (const std::string& d : documented) if (d == effectName) return;   // written down: left as the game has it
    collectingEffect = nextEffectId;
    collectingHue = 190.0f;
    uint32_t offsets[64];
    for (unsigned i = 0; i < n; ++i) {
        std::memcpy(&offsets[i], data + 0x40 + 0x24 * i, 4);
        if (offsets[i] < 0x40 + 0x24 * n || offsets[i] >= 0x10000 || (i && offsets[i] <= offsets[i - 1])) return;
    }
    bool any = false;
    AcquireSRWLockExclusive(&cycleLock);
    for (unsigned i = 0; i < n; ++i) {
        uint8_t* rec = data + offsets[i];
        uint32_t tag = 0, version = 0;
        std::memcpy(&tag, rec, 4);
        std::memcpy(&version, rec + 4, 4);
        if (tag == kParticleTag) {
            uint32_t paramsAt = 0, colourAt = 0;
            std::memcpy(&paramsAt, rec + 0x10, 4);
            std::memcpy(&colourAt, rec + 0x14, 4);
            if (version != kParticleVersion || (paramsAt != 0x10 && paramsAt != 0x18) || colourAt - paramsAt != 0x1C0) continue;
            float* f = reinterpret_cast<float*>(rec + 0x0C + paramsAt + 0x1D0);
            const float* ref = !Grey(f[12], f[13], f[14]) ? f + 12 : !Grey(f[8], f[9], f[10]) ? f + 8 : !Grey(f[4], f[5], f[6]) ? f + 4 : nullptr;
            if (!ref || !(forced || HoloBand(HueAngle(ref[0], ref[1], ref[2])))) continue;
            collectingHue = HueAngle(ref[0], ref[1], ref[2]);
            CycleAdd(f, -255.0f, 255.0f);
            for (int k = 1; k < 4; ++k) CycleAdd(f + 4 * k, 0.0f, 255.0f);
            any = true;
            continue;
        }
        for (const Kind& k : kKinds) {
            if (k.tag != tag || version != k.version) continue;
            float* main = reinterpret_cast<float*>(rec + 0x0C + k.fields[0].offset);
            if (Grey(main[0], main[1], main[2]) || !(forced || HoloBand(HueAngle(main[0], main[1], main[2])))) break;
            collectingHue = HueAngle(main[0], main[1], main[2]);
            for (unsigned f = 0; f < k.count; ++f) CycleAdd(reinterpret_cast<float*>(rec + 0x0C + k.fields[f].offset), k.fields[f].signedDelta ? -64.0f : 0.0f, 64.0f);
            any = true;
            break;
        }
    }
    ReleaseSRWLockExclusive(&cycleLock);
    if (any) {
        InterlockedIncrement(&cycleEffects);
        const int id = nextEffectId++;
        int a = 0, b = 0;
        PairOf(id, a, b);
        if (InterlockedIncrement(&cycleNameLines) <= 150)
            gate::Event("fxcolor: rgb cycle takes effect %s (%s / %s)", effectName, kPairHues[a].name, kPairHues[b].name);
        if (cycleMode == 2 && !colourFile.empty())
            if (FILE* f = std::fopen(colourFile.c_str(), "a")) { std::fprintf(f, "%s: %s / %s\n", effectName, kPairHues[a].name, kPairHues[b].name); std::fclose(f); }
    }
}
// Game thread: every colour turned by the hue of now.
void CycleTick(DWORD now) {
    if (!cycleOn || cycle.empty()) return;
    static DWORD at = 0;
    if (now - at < 40) return;
    at = now;
    // 27.11. (4) (user: "alternate between colours so we can document them"): by default the colours
    // step through named hues, each held RgbCycleSeconds, the name shown on screen and logged, so what
    // changes colour can be written down; [Visuals] RgbCycleMode=0 goes round smoothly as before
    float t = 0.0f;
    if (cycleMode == 2) {   // identify: each effect its own pair, flipped once a second
        static int lastPhase = -1;
        const int phase = static_cast<int>((now / 1000u) & 1u);
        AcquireSRWLockExclusive(&cycleLock);
        for (size_t i = 0; i < cycle.size();) {
            CycleSlot& s = cycle[i];
            float now3[3]{};
            if (!Read(reinterpret_cast<uintptr_t>(s.at), now3, 12) || std::memcmp(now3, s.last, 12) != 0) {   // freed, reused or changed: let go
                s = cycle.back();
                cycle.pop_back();
                InterlockedIncrement(&cycleDropped);
                continue;
            }
            if (phase != lastPhase || (s.last[0] == s.original[0] && s.last[1] == s.original[1] && s.last[2] == s.original[2])) {
                int a = 0, b = 0;
                PairOf(s.effect < 0 ? 0 : s.effect, a, b);
                const float target = kPairHues[phase ? b : a].hue;
                const float tt = (target - s.baseHue) / 57.29578f;
                const float c = std::cos(tt), sn = std::sin(tt), k = (1.0f - c) / 3.0f, q = sn / 1.7320508f;
                const float m[9] = {c + k, k - q, k + q, k + q, c + k, k - q, k - q, k + q, c + k};
                float nv[3];
                for (int r = 0; r < 3; ++r) nv[r] = std::min(s.hi, std::max(s.lo, m[r * 3] * s.original[0] + m[r * 3 + 1] * s.original[1] + m[r * 3 + 2] * s.original[2]));
                if (WriteBytes(reinterpret_cast<uintptr_t>(s.at), nv, 12)) { std::memcpy(s.last, nv, 12); InterlockedIncrement(&cycleWrites); }
            }
            ++i;
        }
        lastPhase = phase;
        InterlockedExchange(&cycleSlots, static_cast<LONG>(cycle.size()));
        ReleaseSRWLockExclusive(&cycleLock);
        return;
    }
    if (cycleSteps) {
        static const struct { const char* name; float hue; } kSteps[] = {{"RED", 0.0f}, {"ORANGE", 30.0f}, {"YELLOW", 60.0f}, {"GREEN", 120.0f},
                                                                         {"BLUE", 240.0f}, {"PURPLE", 280.0f}, {"PINK", 320.0f}, {"CYAN (the game's own)", -1.0f}};
        const unsigned n = static_cast<unsigned>(sizeof(kSteps) / sizeof(kSteps[0]));
        const unsigned step = static_cast<unsigned>(now / static_cast<DWORD>(cycleSeconds * 1000.0f)) % n;
        // rotate the holograms' cyan (about 190 deg) onto the step's hue; the last step: no turn
        t = kSteps[step].hue < 0.0f ? 0.0f : (kSteps[step].hue - 190.0f) / 57.29578f;
        static unsigned shown = ~0u;
        if (step != shown) {
            shown = step;
            char text[64];
            std::snprintf(text, sizeof(text), "HOLOGRAM COLOUR: %s", kSteps[step].name);
            overlay::ShowNote(text, static_cast<DWORD>(cycleSeconds * 1000.0f));
            gate::Event("fxcolor: holograms now %s", kSteps[step].name);
        }
    } else {
        const float period = cycleSeconds * 1000.0f;
        t = static_cast<float>(now % static_cast<DWORD>(period)) / period * 6.2831853f;
    }
    const float c = std::cos(t), sn = std::sin(t), k = (1.0f - c) / 3.0f, q = sn / 1.7320508f;
    const float m[9] = {c + k, k - q, k + q, k + q, c + k, k - q, k - q, k + q, c + k};
    AcquireSRWLockExclusive(&cycleLock);
    for (size_t i = 0; i < cycle.size();) {
        CycleSlot& s = cycle[i];
        float now3[3]{};
        if (!Read(reinterpret_cast<uintptr_t>(s.at), now3, 12) || std::memcmp(now3, s.last, 12) != 0) {   // freed, reused or changed: let go
            s = cycle.back();
            cycle.pop_back();
            InterlockedIncrement(&cycleDropped);
            continue;
        }
        float n[3];
        for (int r = 0; r < 3; ++r) n[r] = std::min(s.hi, std::max(s.lo, m[r * 3] * s.original[0] + m[r * 3 + 1] * s.original[1] + m[r * 3 + 2] * s.original[2]));
        if (WriteBytes(reinterpret_cast<uintptr_t>(s.at), n, 12)) { std::memcpy(s.last, n, 12); InterlockedIncrement(&cycleWrites); }
        ++i;
    }
    InterlockedExchange(&cycleSlots, static_cast<LONG>(cycle.size()));
    ReleaseSRWLockExclusive(&cycleLock);
}

// --- 0.210: the effect test's colour (the user: "I want the effects test ones to change") ---
// The +0x8C tint only exists on some spawned effects; most take their colour from their own
// records. Every effect buffer's colour fields are written down here as it loads (after the
// configured colours went in); the effect test finds a test effect's buffer by its GUID in the
// VFX manager's table ([0x02032C70]: buckets at +0, their count at +4; a node: the buffer, the next;
// a buffer's GUID pointer at +0x10, LoadInit 0x006A0B66) and sets every field to the chosen colour
// at the field's own brightness (a grey one too); the colour row back to OWN, another effect or the
// test off puts the originals back. A field is only written where memory still holds what was
// written last (a buffer freed with its stream is never touched).
struct PalSlot { float* at; float original[3]; float last[3]; bool delta; float lo, hi; };
struct Palette { uint8_t* data; std::vector<PalSlot> slots; };
std::vector<Palette> palettes;
SRWLOCK palLock = SRWLOCK_INIT;
bool palOn = true;
volatile LONG palBuffers = 0, palFields = 0, palPainted = 0, palStale = 0, palNotFound = 0;
constexpr uint32_t kVfxManagerRva = 0x1C32C70;
void PalAdd(Palette& p, float* v, bool delta, float lo, float hi) {
    if (p.slots.size() >= 512) return;
    PalSlot s{v, {v[0], v[1], v[2]}, {v[0], v[1], v[2]}, delta, lo, hi};
    p.slots.push_back(s);
}
void PaletteCollect(uint8_t* data) {
    if (!palOn) return;
    const unsigned n = data[0x1C];
    if (!n || n > 63) return;
    uint32_t offsets[64];
    for (unsigned i = 0; i < n; ++i) {
        std::memcpy(&offsets[i], data + 0x40 + 0x24 * i, 4);
        if (offsets[i] < 0x40 + 0x24 * n || offsets[i] >= 0x10000 || (i && offsets[i] <= offsets[i - 1])) return;
    }
    Palette p{data, {}};
    for (unsigned i = 0; i < n; ++i) {
        uint8_t* rec = data + offsets[i];
        uint32_t tag = 0, version = 0;
        std::memcpy(&tag, rec, 4);
        std::memcpy(&version, rec + 4, 4);
        if (tag == kParticleTag) {
            uint32_t paramsAt = 0, colourAt = 0;
            std::memcpy(&paramsAt, rec + 0x10, 4);
            std::memcpy(&colourAt, rec + 0x14, 4);
            if (version != kParticleVersion || (paramsAt != 0x10 && paramsAt != 0x18) || colourAt - paramsAt != 0x1C0) continue;
            float* f = reinterpret_cast<float*>(rec + 0x0C + paramsAt + 0x1D0);
            PalAdd(p, f, true, -255.0f, 255.0f);
            for (int k = 1; k < 4; ++k) PalAdd(p, f + 4 * k, false, 0.0f, 255.0f);
            continue;
        }
        for (const Kind& k : kKinds) {
            if (k.tag != tag || version != k.version) continue;
            for (unsigned f = 0; f < k.count; ++f)
                PalAdd(p, reinterpret_cast<float*>(rec + 0x0C + k.fields[f].offset), k.fields[f].signedDelta, k.fields[f].signedDelta ? -64.0f : 0.0f, 64.0f);
            break;
        }
    }
    if (p.slots.empty()) return;
    const LONG fields = static_cast<LONG>(p.slots.size());
    AcquireSRWLockExclusive(&palLock);
    bool replaced = false;
    for (Palette& q : palettes)
        if (q.data == data) { q = std::move(p); replaced = true; break; }   // the same buffer loaded again
    if (!replaced && palettes.size() < 20000) {
        palettes.push_back(std::move(p));
        InterlockedIncrement(&palBuffers);
    }
    InterlockedExchangeAdd(&palFields, fields);
    ReleaseSRWLockExclusive(&palLock);
}
// The loaded buffer of an effect, by its GUID (null when it is not loaded).
__declspec(noinline) uint8_t* BufferOf(const uint32_t* guid) {
    uint32_t mgr = 0, table = 0, n = 0;
    if (!Read(base + kVfxManagerRva, &mgr, 4) || !mgr || !Read(mgr, &table, 4) || !table || !Read(mgr + 4, &n, 4) || !n || n > (1u << 20)) return nullptr;
    for (uint32_t b = 0; b < n; ++b) {
        uint32_t node = 0;
        if (!Read(table + b * 4, &node, 4)) return nullptr;
        for (unsigned guard = 0; node && guard < 256; ++guard) {
            uint32_t data = 0, gp = 0, g[4]{};
            if (Read(node, &data, 4) && data && Read(data + 0x10, &gp, 4) && gp && Read(gp, g, 16) && std::memcmp(g, guid, 16) == 0)
                return reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(data));
            if (!Read(node + 4, &node, 4)) break;
        }
    }
    return nullptr;
}
// Paints (rgb) or restores (null) one buffer's fields; the count written.
unsigned PaintBuffer(uint8_t* data, const float* rgb) {
    unsigned wrote = 0;
    AcquireSRWLockExclusive(&palLock);
    for (Palette& p : palettes) {
        if (p.data != data) continue;
        for (PalSlot& s : p.slots) {
            float now[3]{};
            if (!Read(reinterpret_cast<uintptr_t>(s.at), now, 12) || std::memcmp(now, s.last, 12) != 0) { InterlockedIncrement(&palStale); continue; }
            float v[3];
            if (rgb) {
                const float level = s.delta ? (s.original[0] + s.original[1] + s.original[2]) / 3.0f : std::max(s.original[0], std::max(s.original[1], s.original[2]));
                for (int r = 0; r < 3; ++r) v[r] = std::min(s.hi, std::max(s.lo, level * rgb[r]));
            } else {
                std::memcpy(v, s.original, 12);
            }
            if (WriteBytes(reinterpret_cast<uintptr_t>(s.at), v, 12)) { std::memcpy(s.last, v, 12); ++wrote; }
        }
        break;
    }
    ReleaseSRWLockExclusive(&palLock);
    return wrote;
}
// The effect test: `guid` in `rgb` (null: its own colours; a null guid: whatever was painted back).
uint8_t* paintedData = nullptr;
float paintedRgb[3]{};
uint32_t paintedGuid[4]{};
unsigned TestPaint(const uint32_t* guid, const float* rgb) {
    if (paintedData && (!guid || !rgb || std::memcmp(guid, paintedGuid, 16) != 0 || std::memcmp(rgb, paintedRgb, 12) != 0)) {
        PaintBuffer(paintedData, nullptr);
        paintedData = nullptr;
    }
    if (!guid || !rgb || paintedData) return 0;
    uint8_t* data = BufferOf(guid);
    if (!data) { InterlockedIncrement(&palNotFound); return 0; }
    const unsigned n = PaintBuffer(data, rgb);
    paintedData = data;
    std::memcpy(paintedRgb, rgb, 12);
    std::memcpy(paintedGuid, guid, 16);
    InterlockedExchangeAdd(&palPainted, static_cast<LONG>(n));
    return n;
}

__declspec(noinline) void Recolour(uint8_t* data) {
    __try {
        const ds2fx::Effect* e = Find(data);
        if (cycleOn) CycleCollect(data, e && (e->group == ds2fx::kStasis || e->group == ds2fx::kLaser));
        if (!e) { PaletteCollect(data); return; }
        InterlockedIncrement(&matched[e->group]);
        const LONG slot = InterlockedIncrement(&namedSlots[e->group]) - 1;
        if (slot >= 0 && slot < static_cast<LONG>(kNamesPerGroup)) firstNames[e->group][slot] = e->name;
        const unsigned n = data[0x1C];
        if (!n || n > 63) { InterlockedIncrement(&badTables); return; }
        uint32_t offsets[64];
        for (unsigned i = 0; i < n; ++i) {
            std::memcpy(&offsets[i], data + 0x40 + 0x24 * i, 4);
            if (offsets[i] < 0x40 + 0x24 * n || offsets[i] >= 0x10000 || (i && offsets[i] <= offsets[i - 1])) { InterlockedIncrement(&badTables); return; }
        }
        for (unsigned i = 0; i < n; ++i) {
            uint8_t* rec = data + offsets[i];
            const uint32_t length = i + 1 < n ? offsets[i + 1] - offsets[i] : 0;   // the last record's end is unknown
            uint32_t tag = 0;
            std::memcpy(&tag, rec, 4);
            if (tag == kParticleTag) {
                Particle(*e, rec, length);
                continue;
            }
            for (const Kind& k : kKinds)
                if (k.tag == tag) { Other(*e, rec, k, length); break; }
        }
        PaletteCollect(data);   // 0.210: after the configured colours
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
    }
}

bool __cdecl OnPatchInit(uint8_t* data) {
    InterlockedIncrement(&loads);
    if (data) Recolour(data);
    return patchHook.call<bool>(data);
}

const Choice* Pick(const char* text) {
    for (const Choice& c : kChoices)
        if (_stricmp(text, c.name) == 0) return &c;
    return nullptr;
}
float AngleOf(const Choice& c) {
    if (c.hue < 0.0f) return 0.0f;
    // the hue's full colour, measured the way records are
    const float h = c.hue / 60.0f, f = h - std::floor(h);
    float r = 0, g = 0, b = 0;
    switch (static_cast<int>(std::floor(h)) % 6) {
        case 0: r = 1; g = f; break;
        case 1: r = 1 - f; g = 1; break;
        case 2: g = 1; b = f; break;
        case 3: g = 1 - f; b = 1; break;
        case 4: r = f; b = 1; break;
        default: r = 1; b = 1 - f; break;
    }
    return HueAngle(r, g, b);
}
void EarlyInstall(FILE* log, const std::string& ini) {
    struct Key { const char* key; unsigned group; };
    const Key kKeys[] = {{"StasisColor", ds2fx::kStasis},       {"KinesisColor", ds2fx::kKinesis},      {"LaserColor", ds2fx::kLaser},
                         {"BloodColor", ds2fx::kBlood},         {"PlasmaCutterColor", ds2fx::kPlasmaCutter}, {"PulseRifleColor", ds2fx::kPulseRifle},
                         {"LineGunColor", ds2fx::kLineGun},     {"ContactBeamColor", ds2fx::kContactBeam}, {"RipperColor", ds2fx::kRipper},
                         {"FlamethrowerColor", ds2fx::kFlamethrower}, {"ForceGunColor", ds2fx::kForceGun}, {"JavelinColor", ds2fx::kJavelin},
                         {"DetonatorColor", ds2fx::kDetonator}, {"SeekerRifleColor", ds2fx::kSeekerRifle}, {"RivetGunColor", ds2fx::kRivetGun}};
    char weapon[32]{};
    GetPrivateProfileStringA("Visuals", "WeaponColor", "stock", weapon, sizeof(weapon), ini.c_str());
    const Choice* weaponChoice = Pick(weapon);
    if (weapon[0] && _stricmp(weapon, "stock") && !weaponChoice) std::fprintf(log, "fx colours: WeaponColor=%s is no colour; stock\n", weapon);
    throwTrail = GetPrivateProfileIntA("Visuals", "KinesisThrowTrail", 0, ini.c_str()) != 0;
    std::string summary;
    for (const Key& k : kKeys) {
        char text[32]{};
        GetPrivateProfileStringA("Visuals", k.key, "", text, sizeof(text), ini.c_str());
        const Choice* c = text[0] ? Pick(text) : nullptr;
        if (text[0] && _stricmp(text, "stock") && !c) std::fprintf(log, "fx colours: %s=%s is no colour; stock\n", k.key, text);
        // a gun without its own key follows WeaponColor; an own "stock" keeps it stock
        if (!text[0] && k.group >= ds2fx::kPlasmaCutter) c = weaponChoice;
        xforms[k.group].choice = c;
        xforms[k.group].angle = c ? AngleOf(*c) : 0.0f;
        if (c) summary += std::string(" ") + ds2fx::kGroupNames[k.group] + "=" + c->name;
    }
    xforms[ds2fx::kKinesisThrow] = xforms[ds2fx::kKinesis];
    cycleOn = GetPrivateProfileIntA("Visuals", "RgbCycle", 0, ini.c_str()) != 0;   // 0.186: off by default (the user: "disable rgb")
    cycleMode = static_cast<int>(GetPrivateProfileIntA("Visuals", "RgbCycleMode", 2, ini.c_str()));
    cycleSteps = cycleMode == 1;
    {
        const size_t slash = ini.find_last_of("\\/");
        colourFile = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2HologramColours.txt";
        if (cycleOn && cycleMode == 2)
            if (FILE* f = std::fopen(colourFile.c_str(), "w")) {
                std::fprintf(f, "DS2 United: each hologram effect not yet documented blinks between these two colours (once a second).\n"
                                "Write down what each one is; then put its name (left of the colon) into [Visuals] RgbDocumented in DS2United.ini,\n"
                                "comma separated, and it keeps the game's colour from the next start.\n\n");
                std::fclose(f);
            }
        char text[4096]{};
        GetPrivateProfileStringA("Visuals", "RgbDocumented", "", text, sizeof(text), ini.c_str());
        std::string cur;
        for (const char* c = text;; ++c) {
            if (*c == ',' || !*c) {
                while (!cur.empty() && cur.back() == ' ') cur.pop_back();
                size_t st = 0;
                while (st < cur.size() && cur[st] == ' ') ++st;
                if (st < cur.size()) documented.push_back(cur.substr(st, 16));
                cur.clear();
                if (!*c) break;
            } else {
                cur += *c;
            }
        }
    }
    {
        const int sec = static_cast<int>(GetPrivateProfileIntA("Visuals", "RgbCycleSeconds", 6, ini.c_str()));
        cycleSeconds = static_cast<float>(sec < 1 ? 1 : sec > 120 ? 120 : sec);
    }
    if (cycleOn) summary += " rgb_cycle(" + std::to_string(static_cast<int>(cycleSeconds)) + " s)";
    palOn = GetPrivateProfileIntA("Debug", "EffectTestColours", 1, ini.c_str()) != 0;   // 0.210: the effect test's colour row
    if (palOn) summary += " effect_test_colours";
    if (summary.empty()) {
        std::fprintf(log, "fx colours: all stock ([Visuals] StasisColor, KinesisColor, LaserColor, WeaponColor, BloodColor)\n");
        return;
    }
    installed = hook_site::Install(log, "fx colours TFXSequencer::PatchInit", base + kPatchInitRva, kPatchInitBytes, sizeof(kPatchInitBytes),
                                   reinterpret_cast<void*>(OnPatchInit), patchHook);
    std::fprintf(log, "fx colours %s:%s; kinesis throw trail %s; %u effects listed\n", installed ? "on" : "NOT installed", summary.c_str(),
                 throwTrail ? "too" : "stock ([Visuals] KinesisThrowTrail=0)", ds2fx::kEffectCount);
}
void WriteDiagnostics(FILE* log) {
    if (palOn) {
        static LONG last = -1;
        if (palBuffers + palPainted + palNotFound != last) {
            last = palBuffers + palPainted + palNotFound;
            std::fprintf(log, "fx colours effect test palette: buffers=%ld fields=%ld painted=%ld stale=%ld not_loaded=%ld\n", palBuffers, palFields, palPainted, palStale,
                         palNotFound);
        }
    }
    if (cycleOn) {
        static LONG last = -1;
        const LONG sum = cycleEffects + cycleDropped * 3;
        if (sum != last) {
            last = sum;
            std::fprintf(log, "fx colours rgb cycle: effects=%ld colours=%ld dropped=%ld writes=%ld\n", cycleEffects, cycleSlots, cycleDropped, cycleWrites);
        }
    }
    if (!installed) return;
    static LONG last = -1;
    LONG sum = InterlockedCompareExchange(&faults, 0, 0) * 7 + InterlockedCompareExchange(&badTables, 0, 0) * 5 +
               InterlockedCompareExchange(&versionMismatch, 0, 0) * 3 + InterlockedCompareExchange(&bloodRecords, 0, 0);
    for (unsigned g = 0; g < kGroupCount; ++g) sum += InterlockedCompareExchange(&records[g], 0, 0) * static_cast<LONG>(g + 11);
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "fx colours loads=%ld version_mismatch=%ld bad_tables=%ld skipped_grey=%ld skipped_band=%ld faults=%ld:", loads, versionMismatch, badTables,
                 skippedGrey, skippedBand, faults);
    for (unsigned g = 0; g < kGroupCount; ++g) {
        if (!matched[g] && !records[g]) continue;
        std::fprintf(log, " %s effects=%ld records=%ld keys=%ld (", ds2fx::kGroupNames[g], matched[g], records[g], keys[g]);
        for (unsigned i = 0; i < kNamesPerGroup && firstNames[g][i]; ++i) std::fprintf(log, "%s%s", i ? " " : "", firstNames[g][i]);
        std::fprintf(log, ")");
    }
    std::fprintf(log, "\n");
}
}  // namespace fxcolor
