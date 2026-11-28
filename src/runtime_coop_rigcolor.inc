// Dead Space 2 United by Richard Hafer.
// RIG and visor colours ([Visuals] RigColor, VisorColor). The textures the TexMod RIG and
// visor colour packs replace are found the way TexMod finds them, by the CRC32 of the top
// level without the final inversion, when TX_ReplaceTextureContents (0x013C9030,
// cdecl(texture, size, data, flag), every mip level in data) uploads them, and recoloured on
// the way: every DXT1 colour endpoint takes the hue of the choice (none for white and gray),
// the lightness stays. RIG: healthbargradient_c (32x32, in every suit's stream). Visor:
// player*helmetscreen_c (16x16) and the lens flares lf01, lf_burst_01 (global_assets) and
// lf_glow_01 (level streams); the flares are shared with other lights, as in TexMod's pack.
// Installed right after the unpack: global_assets uploads its flares before InstallDelayMs.
namespace rigcolor {
constexpr uint32_t kUploadRva = 0xFC9030;
// push ebp / mov ebp,[esp+8] / mov eax,ebp / cmp ebp,-1 / jne / mov eax,0xFFF
const unsigned char kUploadBytes[] = {0x55, 0x8B, 0x6C, 0x24, 0x08, 0x8B, 0xC5, 0x83, 0xFD, 0xFF, 0x75, 0x07, 0xB8, 0xFF, 0x0F, 0x00};
struct Target { uint32_t hash, level0, total0, total1; bool rig; const char* name; };
const Target kTargets[] = {
    {0xA21816D4, 512, 696, 0, true, "healthbargradient_c"},
    {0x877ADE19, 128, 184, 192, false, "player*helmetscreen_c"},
    {0x76131AA6, 512, 672, 0, false, "lf01"},
    {0x7A4C3E1C, 32768, 43008, 0, false, "lf_burst_01"},
    {0xBC95D28B, 32768, 43008, 0, false, "lf_glow_01"},
};
constexpr size_t kTargetCount = sizeof(kTargets) / sizeof(kTargets[0]);
struct Choice { const char* name; float hue, saturation, value; };   // hue < 0: grey
const Choice kChoices[] = {
    {"red", 2.0f, 1.1f, 1.0f},    {"orange", 26.0f, 1.1f, 1.0f}, {"yellow", 50.0f, 1.0f, 1.0f}, {"lime", 95.0f, 1.0f, 1.0f},
    {"green", 130.0f, 1.0f, 1.0f}, {"blue", 215.0f, 1.0f, 1.0f},  {"purple", 275.0f, 1.0f, 1.0f}, {"pink", 320.0f, 1.0f, 1.0f},
    {"white", -1.0f, 0.0f, 1.2f},  {"gray", -1.0f, 0.0f, 0.8f},
};
safetyhook::InlineHook uploadHook;
bool installed = false;
const Choice* rigChoice = nullptr;
const Choice* visorChoice = nullptr;
const Choice* bloodChoice = nullptr;
std::vector<uint16_t> rigLut, visorLut, bloodLut;
uint32_t crcTable[256];
volatile LONG uploads = 0, candidates = 0, faults = 0, recoloured[kTargetCount]{};
// [Visuals] BloodColor: the blood textures of the effects (generated_fx_colors.h), DXT1 and DXT5
volatile LONG bloodCandidates = 0, bloodHashes = 0, bloodRecoloured[ds2fx::kBloodTextureCount]{};

void BuildCrc() {
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crcTable[i] = c;
    }
}
// TexMod's hash: CRC32 without the final inversion
__declspec(noinline) bool TexModHash(const uint8_t* data, uint32_t size, uint32_t& out) {
    __try {
        uint32_t c = 0xFFFFFFFFu;
        for (uint32_t i = 0; i < size; ++i) c = crcTable[(c ^ data[i]) & 0xFF] ^ (c >> 8);
        out = c;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}
__declspec(noinline) bool CopyIn(uint8_t* to, const uint8_t* from, uint32_t size) {
    __try {
        std::memcpy(to, from, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}

void Rgb565(uint16_t v, float& r, float& g, float& b) {
    const uint32_t r5 = v >> 11 & 31, g6 = v >> 5 & 63, b5 = v & 31;
    r = static_cast<float>(r5 << 3 | r5 >> 2) / 255.0f;
    g = static_cast<float>(g6 << 2 | g6 >> 4) / 255.0f;
    b = static_cast<float>(b5 << 3 | b5 >> 2) / 255.0f;
}
uint16_t To565(float r, float g, float b) {
    const auto q = [](float c, int max) { return static_cast<uint32_t>(std::lround(std::min(1.0f, std::max(0.0f, c)) * max)); };
    return static_cast<uint16_t>(q(r, 31) << 11 | q(g, 63) << 5 | q(b, 31));
}
std::vector<uint16_t> BuildLut(const Choice& c) {
    std::vector<uint16_t> lut(65536);
    for (uint32_t v = 0; v < 65536; ++v) {
        float r, g, b;
        Rgb565(static_cast<uint16_t>(v), r, g, b);
        const float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
        const float s = mx > 0.0f ? d / mx : 0.0f;
        if (s < 0.05f || mx <= 0.0f) { lut[v] = static_cast<uint16_t>(v); continue; }   // greys stay
        float nh = c.hue, ns = std::min(1.0f, s * c.saturation), nv = std::min(1.0f, mx * c.value);
        if (c.hue < 0.0f) { nh = 0.0f; ns = 0.0f; }
        const float hh = nh / 60.0f, f = hh - std::floor(hh);
        const float p = nv * (1 - ns), qv = nv * (1 - ns * f), t = nv * (1 - ns * (1 - f));
        float nr, ng, nb;
        switch (static_cast<int>(std::floor(hh)) % 6) {
            case 0: nr = nv; ng = t; nb = p; break;
            case 1: nr = qv; ng = nv; nb = p; break;
            case 2: nr = p; ng = nv; nb = t; break;
            case 3: nr = p; ng = qv; nb = nv; break;
            case 4: nr = t; ng = p; nb = nv; break;
            default: nr = nv; ng = p; nb = qv; break;
        }
        lut[v] = To565(nr, ng, nb);
    }
    return lut;
}
// [Visuals] RigHealthDarken (26.11.): the RIG's health bar keeps one colour (RigColor, or the stock
// teal) and grows darker as the health goes, instead of the game's teal, yellow below 50 % and red
// below 25 %. The bar is drawn from healthbargradient_c, which the game reads by the health: each
// of its colours says where on the gradient it sits (teal full, yellow half, red low), so its hue
// gives the brightness: 100 % at teal, about 55 % at yellow, 20 % at red, smoothly between.
bool healthDarken = false;
const Choice kStockTeal = {"teal", 185.0f, 1.0f, 1.0f};
float HealthLevelOfHue(float h) {   // 0..360 -> how much health that colour stands for
    if (h >= 300.0f) h -= 360.0f;   // magenta-red counts as red
    if (h <= 0.0f) return 0.2f;
    if (h <= 60.0f) return 0.2f + h / 60.0f * 0.35f;
    if (h <= 180.0f) return 0.55f + (h - 60.0f) / 120.0f * 0.45f;
    return 1.0f;
}
std::vector<uint16_t> BuildHealthLut(const Choice& c) {
    std::vector<uint16_t> lut(65536);
    for (uint32_t v = 0; v < 65536; ++v) {
        float r, g, b;
        Rgb565(static_cast<uint16_t>(v), r, g, b);
        const float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
        const float s = mx > 0.0f ? d / mx : 0.0f;
        if (s < 0.05f || mx <= 0.0f) { lut[v] = static_cast<uint16_t>(v); continue; }   // greys stay
        float h = 0.0f;
        if (mx == r) h = 60.0f * std::fmod((g - b) / d, 6.0f);
        else if (mx == g) h = 60.0f * ((b - r) / d + 2.0f);
        else h = 60.0f * ((r - g) / d + 4.0f);
        if (h < 0.0f) h += 360.0f;
        const float level = HealthLevelOfHue(h);
        float nh = c.hue, ns = std::min(1.0f, s * c.saturation), nv = std::min(1.0f, mx * c.value * level);
        if (c.hue < 0.0f) { nh = 0.0f; ns = 0.0f; }
        const float hh = nh / 60.0f, f = hh - std::floor(hh);
        const float p = nv * (1 - ns), qv = nv * (1 - ns * f), t = nv * (1 - ns * (1 - f));
        float nr, ng, nb;
        switch (static_cast<int>(std::floor(hh)) % 6) {
            case 0: nr = nv; ng = t; nb = p; break;
            case 1: nr = qv; ng = nv; nb = p; break;
            case 2: nr = p; ng = nv; nb = t; break;
            case 3: nr = p; ng = qv; nb = nv; break;
            case 4: nr = t; ng = p; nb = nv; break;
            default: nr = nv; ng = p; nb = qv; break;
        }
        lut[v] = To565(nr, ng, nb);
    }
    return lut;
}
// DXT1 blocks through the endpoint table; the block keeps its mode (tools/recolor_frontend_scene.py shift_blocks)
void ShiftBlocks(uint8_t* data, uint32_t size, const std::vector<uint16_t>& lut) {
    for (uint32_t o = 0; o + 8 <= size; o += 8) {
        uint16_t c0, c1;
        uint32_t idx;
        std::memcpy(&c0, data + o, 2);
        std::memcpy(&c1, data + o + 2, 2);
        std::memcpy(&idx, data + o + 4, 4);
        uint16_t n0 = lut[c0], n1 = lut[c1];
        const bool greater = c0 > c1;
        const bool swap = (greater && n0 < n1) || (!greater && n0 > n1);
        if (swap) {
            const uint32_t hi = (idx >> 1) & 0x55555555u;
            idx = greater ? idx ^ 0x55555555u : idx ^ (~hi & 0x55555555u);
            std::swap(n0, n1);
        }
        if (greater && n0 == n1) {   // four colours collapsed to three: index 3 would turn transparent
            const uint32_t m3 = idx & (idx >> 1) & 0x55555555u;
            idx &= ~(m3 | (m3 << 1));
        }
        std::memcpy(data + o, &n0, 2);
        std::memcpy(data + o + 2, &n1, 2);
        std::memcpy(data + o + 4, &idx, 4);
    }
}
// DXT5: the colour half of each 16-byte block always decodes four colours, so only the endpoints move.
void ShiftBlocks5(uint8_t* data, uint32_t size, const std::vector<uint16_t>& lut) {
    for (uint32_t o = 0; o + 16 <= size; o += 16) {
        uint16_t c[2];
        std::memcpy(c, data + o + 8, 4);
        c[0] = lut[c[0]];
        c[1] = lut[c[1]];
        std::memcpy(data + o + 8, c, 4);
    }
}

// The texture probe ([Visuals] TextureProbe, 27.11.: the start of an animated texture on Isaac):
// every upload of 128 KB or more goes to plugins\DS2TextureProbe.log with the time, the texture
// object, its size (with what that size fits: DXT1/DXT5, square, with mips) and the CRC of its first
// 4 KB, so Isaac's suit textures can be told apart (they arrive together when his suit's stream
// loads: change suits once in a run). 3000 lines at most.
bool textureProbe = false;
std::string probePath;
volatile LONG probeLines = 0;
const char* SizeGuess(int size) {
    struct Fit { int bytes; const char* what; };
    static const Fit kFits[] = {{174776, "256 DXT5 or 512 DXT1 (mips)"}, {699064, "1024 DXT1 / 512 DXT5 (mips)"}, {1398128, "1024 DXT5 (mips)"},
                                {2796200, "2048 DXT1 (mips)"}, {5592400, "2048 DXT5 (mips)"}, {524288, "1024 DXT1 or 512 DXT5, no mips"},
                                {1048576, "1024 DXT5 / 2048x1024 DXT1, no mips"}, {349528, "512 DXT5 / 1024x512 DXT1 (mips)"}};
    for (const Fit& f : kFits) if (f.bytes == size) return f.what;
    return "";
}
void ProbeUpload(int texture, int size, const uint8_t* data) {
    if (!textureProbe || size < 131072 || probePath.empty() || InterlockedIncrement(&probeLines) > 3000) return;
    uint32_t crc = 0;
    if (!TexModHash(data, 4096, crc)) return;
    if (FILE* f = std::fopen(probePath.c_str(), "a")) {
        std::fprintf(f, "%10lu texture %08X size %d crc4k %08X %s\n", static_cast<unsigned long>(GetTickCount()), static_cast<unsigned>(texture), size, crc, SizeGuess(size));
        std::fclose(f);
    }
}
// 0.204: the texture dump (the debug menu's TEST tab): while on, every small texture the game uploads
// (64 bytes to 350 KB: icons, up to 256x256 with mips) is saved once to plugins\texdump\ as
// <TexMod hash of the whole upload>_<size>.bin, the bytes as uploaded (every mip level), so the
// icons the game draws (the RIG store's, opened while it is on) can be found and repainted.
volatile bool dumpOn = false;
std::string dumpDir;
uint32_t dumped[4096]{};
volatile LONG dumpCount = 0;
void DumpUpload(int size, const uint8_t* data) {
    if (!dumpOn || size < 64 || size > 360000 || dumpDir.empty() || InterlockedCompareExchange(&dumpCount, 0, 0) >= 4000) return;
    uint32_t crc = 0;
    if (!TexModHash(data, static_cast<uint32_t>(size), crc)) return;
    const unsigned n = static_cast<unsigned>(InterlockedCompareExchange(&dumpCount, 0, 0));
    for (unsigned i = 0; i < n && i < 4096; ++i) if (dumped[i] == crc) return;
    const LONG at = InterlockedIncrement(&dumpCount) - 1;
    if (at < 4096) dumped[at] = crc;
    char path[600];
    std::snprintf(path, sizeof(path), "%s\\%08X_%d.bin", dumpDir.c_str(), crc, size);
    if (FILE* f = std::fopen(path, "wb")) {
        std::vector<uint8_t> copy(static_cast<size_t>(size));
        if (CopyIn(copy.data(), data, static_cast<uint32_t>(size))) std::fwrite(copy.data(), 1, copy.size(), f);
        std::fclose(f);
    }
}
const char* DumpToggle(char* out, size_t size) {
    dumpOn = !dumpOn;
    if (dumpOn) CreateDirectoryA(dumpDir.c_str(), nullptr);
    std::snprintf(out, size, dumpOn ? "Texture dump ON: plugins\\texdump (open the RIG store now)" : "Texture dump OFF: %ld textures saved", InterlockedCompareExchange(&dumpCount, 0, 0));
    gate::Event("texture dump: %s (%ld saved)", dumpOn ? "on" : "off", InterlockedCompareExchange(&dumpCount, 0, 0));
    return out;
}
// A line of its own in the probe file (a suit change from runtime_coop_uniform.inc).
void ProbeNote(const char* text, uint32_t player) {
    if (!textureProbe || probePath.empty()) return;
    if (FILE* f = std::fopen(probePath.c_str(), "a")) {
        std::fprintf(f, "%10lu ---- %s (player %08X) ----\n", static_cast<unsigned long>(GetTickCount()), text, player);
        std::fclose(f);
    }
}
int __cdecl OnUpload(int texture, int size, const uint8_t* data, int flag) {
    InterlockedIncrement(&uploads);
    if (data && size > 0) ProbeUpload(texture, size, data);
    if (data && size > 0 && dumpOn) DumpUpload(size, data);
    if (data && size > 0) {
        uint32_t hashed[2] = {0, 0}, hashes[2] = {0, 0};
        for (size_t i = 0; i < kTargetCount; ++i) {
            const Target& t = kTargets[i];
            const std::vector<uint16_t>& lut = t.rig ? rigLut : visorLut;
            if (lut.empty() || (static_cast<uint32_t>(size) != t.total0 && static_cast<uint32_t>(size) != t.total1)) continue;
            const int slot = t.level0 == 32768 ? 1 : 0;
            if (hashed[slot] != t.level0) {
                InterlockedIncrement(&candidates);
                if (!TexModHash(data, t.level0, hashes[slot])) break;
                hashed[slot] = t.level0;
            }
            if (hashes[slot] != t.hash) continue;
            std::vector<uint8_t> copy(static_cast<size_t>(size));
            if (!CopyIn(copy.data(), data, static_cast<uint32_t>(size))) break;
            ShiftBlocks(copy.data(), static_cast<uint32_t>(size), lut);
            InterlockedIncrement(&recoloured[i]);
            return uploadHook.call<int>(texture, size, copy.data(), flag);
        }
        // blood: the CRC32 of the first 256 bytes first, the level 0 hash only when that fits
        uint32_t prefix = 0, level0 = 0, hash = 0;
        bool prefixDone = false;
        for (unsigned i = 0; !bloodLut.empty() && i < ds2fx::kBloodTextureCount; ++i) {
            const ds2fx::BloodTexture& t = ds2fx::kBloodTextures[i];
            if (static_cast<uint32_t>(size) != t.total) continue;
            if (!prefixDone) {
                prefixDone = true;
                InterlockedIncrement(&bloodCandidates);
                if (!TexModHash(data, 256, prefix)) break;
                prefix = ~prefix;
            }
            if (prefix != t.prefix) continue;
            if (level0 != t.level0) {
                if (!TexModHash(data, t.level0, hash)) break;
                level0 = t.level0;
                InterlockedIncrement(&bloodHashes);
            }
            if (hash != t.hash) continue;
            std::vector<uint8_t> copy(static_cast<size_t>(size));
            if (!CopyIn(copy.data(), data, static_cast<uint32_t>(size))) break;
            if (t.dxt5) ShiftBlocks5(copy.data(), static_cast<uint32_t>(size), bloodLut);
            else ShiftBlocks(copy.data(), static_cast<uint32_t>(size), bloodLut);
            InterlockedIncrement(&bloodRecoloured[i]);
            return uploadHook.call<int>(texture, size, copy.data(), flag);
        }
    }
    return uploadHook.call<int>(texture, size, data, flag);
}

const Choice* Pick(const char* text) {
    for (const Choice& c : kChoices)
        if (_stricmp(text, c.name) == 0) return &c;
    return nullptr;
}
void EarlyInstall(FILE* log, const std::string& ini) {
    char rig[32]{}, visor[32]{};
    GetPrivateProfileStringA("Visuals", "RigColor", "stock", rig, sizeof(rig), ini.c_str());
    GetPrivateProfileStringA("Visuals", "VisorColor", "stock", visor, sizeof(visor), ini.c_str());
    char blood[32]{};
    GetPrivateProfileStringA("Visuals", "BloodColor", "stock", blood, sizeof(blood), ini.c_str());
    rigChoice = Pick(rig);
    visorChoice = Pick(visor);
    bloodChoice = Pick(blood);
    healthDarken = GetPrivateProfileIntA("Visuals", "RigHealthDarken", 1, ini.c_str()) != 0;
    textureProbe = GetPrivateProfileIntA("Visuals", "TextureProbe", 1, ini.c_str()) != 0;
    {
        const size_t slash = ini.find_last_of("\\/");
        dumpDir = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "texdump";   // 0.204: the texture dump
    }
    if (textureProbe) {
        const size_t slash = ini.find_last_of("\\/");
        probePath = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2TextureProbe.log";
        if (FILE* f = std::fopen(probePath.c_str(), "w")) {
            std::fprintf(f, "DS2 United texture probe: every texture upload of 128 KB or more (tick, texture object, bytes, CRC of the first 4 KB).\n"
                            "To find Isaac's suit: change suits once in a run (the store or a bench) and note roughly when.\n\n");
            std::fclose(f);
        }
    }
    if (!rigChoice && !visorChoice && !bloodChoice && !healthDarken && !textureProbe) {
        std::fprintf(log, "rig/visor colours: stock (RigColor=%s VisorColor=%s BloodColor=%s)\n", rig, visor, blood);
        return;
    }
    BuildCrc();
    if (healthDarken) rigLut = BuildHealthLut(rigChoice ? *rigChoice : kStockTeal);
    else if (rigChoice) rigLut = BuildLut(*rigChoice);
    if (visorChoice) visorLut = BuildLut(*visorChoice);
    if (bloodChoice) bloodLut = BuildLut(*bloodChoice);
    installed = hook_site::Install(log, "rig/visor colours TX_ReplaceTextureContents", base + kUploadRva, kUploadBytes, sizeof(kUploadBytes),
                                   reinterpret_cast<void*>(OnUpload), uploadHook);
    std::fprintf(log, "rig/visor colours %s: RIG %s%s, visor %s, blood textures %s (%u listed)\n", installed ? "on" : "NOT installed",
                 rigChoice ? rigChoice->name : "stock", healthDarken ? " (darker with less health, no yellow or red)" : "", visorChoice ? visorChoice->name : "stock", bloodChoice ? bloodChoice->name : "stock",
                 ds2fx::kBloodTextureCount);
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    static LONG last = -1;
    LONG sum = faults * 7 + bloodHashes * 3;
    for (size_t i = 0; i < kTargetCount; ++i) sum += recoloured[i] * static_cast<LONG>(i + 1);
    for (unsigned i = 0; i < ds2fx::kBloodTextureCount; ++i) sum += bloodRecoloured[i] * static_cast<LONG>(i + 11);
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "rig/visor colours uploads=%ld candidates=%ld faults=%ld recoloured:", uploads, candidates, faults);
    for (size_t i = 0; i < kTargetCount; ++i) std::fprintf(log, " %s=%ld", kTargets[i].name, recoloured[i]);
    if (!bloodLut.empty()) {
        std::fprintf(log, " | blood candidates=%ld hashed=%ld recoloured:", bloodCandidates, bloodHashes);
        for (unsigned i = 0; i < ds2fx::kBloodTextureCount; ++i)
            if (bloodRecoloured[i]) std::fprintf(log, " %s=%ld", ds2fx::kBloodTextures[i].name, bloodRecoloured[i]);
    }
    std::fprintf(log, "\n");
}
}  // namespace rigcolor
