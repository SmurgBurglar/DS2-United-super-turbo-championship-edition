// Dead Space 2 United by Richard Hafer.
// The supply terminal's panel, drawn with Direct3D 9 inside the game's own
// frame (runtime_coop_shop.inc fills the View, coop_shop.h has the layout).
//
// Where: the renderer's EndFrame (PC 0x013CAF60, cdecl, plain ret, called only
// by the render command 0x00770A80) returns at once unless the in-scene flag
// [0x0211CDC3] is up, which its BeginScene wrapper (0x013C9C00) sets after
// IDirect3DDevice9::BeginScene. It then unbinds both shaders, 16 textures, the
// indices and 16 streams, puts the default vertex declaration back and calls
// EndScene through [[esi]+0xA8], esi = [0x0211CDCC], the device that
// IDirect3D9::CreateDevice (0x013CBE89, ppDevice = 0x0211CDCC) returned. The
// mid hook sits on that call (0x013CB0F1): the scene is open, the game is done
// with it and nothing of its own is bound. The two Present calls (0x013C9F55,
// 0x013CAD60) are spliced by the exe's packer; Discord, RivaTuner and Steam hook
// Present and Reset inside d3d9.dll, so neither they nor the device vtable are
// touched here.
//
// The device is a pure device (BehaviorFlags [0x01F639F0] = 0x54): no Get* for
// state. A D3DSBT_ALL state block is created right before drawing, applied and
// released right after; the game's own render state cache (applied values at
// 0x0211E1A0) therefore stays true, and nothing of ours outlives the frame,
// which a Reset would refuse. The font is a managed texture, which a Reset
// keeps. Nothing is drawn while TestCooperativeLevel fails or the renderer's
// lost flag [0x0211CDEA] is set. Drawing may happen on the render thread: the
// View is handed over under a lock.
#pragma comment(lib, "gdi32.lib")
namespace overlay {
constexpr uint32_t kEndFrameRva = 0xFCAF60, kEndSceneCallRva = 0xFCB0F1, kDeviceLoad = 0x1E, kEndFrameCallerRva = 0x370A80;
constexpr uint32_t kDeviceGlobalRva = 0x1D1CDCC, kInSceneRva = 0x1D1CDC3, kLostFlagRva = 0x1D1CDEA, kPresentParamsRva = 0x1D1C754;

// COM slots (IDirect3DDevice9 and friends), each checked against the game's own calls.
enum : unsigned {
    kRelease = 2,
    kDevTestCooperativeLevel = 3, kDevGetBackBuffer = 18, kDevCreateTexture = 23, kDevSetRenderTarget = 37, kDevGetRenderTarget = 38,
    kDevSetDepthStencil = 39, kDevGetDepthStencil = 40, kDevSetViewport = 47, kDevSetRenderState = 57,
    kDevCreateStateBlock = 59, kDevSetTexture = 65, kDevSetTextureStageState = 67, kDevSetSamplerState = 69, kDevDrawPrimitiveUP = 83,
    kDevSetFVF = 89, kDevSetVertexShader = 92, kDevSetPixelShader = 107,
    kSurfaceGetDesc = 12, kTextureLockRect = 19, kTextureUnlockRect = 20, kBlockApply = 5,
};
template <typename R, typename... A>
R VCall(void* object, unsigned slot, A... args) {
    using Fn = R(__stdcall*)(void*, A...);
    return (*reinterpret_cast<Fn**>(object))[slot](object, args...);
}
struct SurfaceDesc { uint32_t format, type, usage, pool, multiSample, multiSampleQuality, width, height; };
struct LockedRect { int pitch; void* bits; };
struct Viewport { uint32_t x, y, width, height; float minZ, maxZ; };
struct Vertex { float x, y, z, rhw; uint32_t color; float u, v; };
constexpr uint32_t kFvf = 0x004 | 0x040 | 0x100;   // XYZRHW | DIFFUSE | TEX1

// --- configuration, state, counters ---
bool wanted = false, ready = false;
int scalePercent = 100;
char fontFaces[4][48] = {"Bahnschrift SemiBold", "Bahnschrift", "Segoe UI Semibold", "Arial"};
char customFontFile[260] = {};   // [Shop] CustomFontFile: path to a .ttf/.otf file
char customFontFaceName[48] = {};
char configuredFace[48] = "Bahnschrift SemiBold";   // [Shop] Font, kept so the cycle can go back to it
DWORD fontCycleMs = 0;                              // [Shop] FontCycleSeconds * 1000; 0 = no cycling
DWORD lastFontCycleTime = 0;
bool useCustomFontNow = false;
safetyhook::MidHook endSceneHook;
volatile LONG visible = 0, disabled = 0;
// Players saw the overlay vanish for the rest of a session (reported 02.11.): three draw
// faults or three failed font builds anywhere in a session switched it off for good.
// Now only three within 10 s pause it, and it tries again 30 s later.
constexpr DWORD kTroubleWindowMs = 10000, kRetryAfterMs = 30000;
DWORD disabledAt = 0, faultWindowStart = 0, fontWindowStart = 0;
LONG faultsInWindow = 0, fontFailuresInWindow = 0;
volatile LONG pauses = 0, retries = 0;
const char* disabledWhy = "";
void PauseDrawing(const char* why) {
    disabledAt = GetTickCount();
    if (!disabledAt) disabledAt = 1;
    disabledWhy = why;
    InterlockedIncrement(&pauses);
    InterlockedExchange(&disabled, 1);
}
volatile LONG cameraHidden = 0;   // the trailer camera hides the status line and the marks (runtime_coop_camtools.inc)
SRWLOCK viewLock = SRWLOCK_INIT;
coop_shop::View shared{};
volatile LONG sharedSerial = 0;
volatile LONG hookCalls = 0, framesDrawn = 0, hiddenFrames = 0, lostSkips = 0, resets = 0, deviceMismatch = 0, noTarget = 0, smallTarget = 0, blockFailures = 0,
              fontBuilds = 0, fontFailures = 0, drawFaults = 0, deviceChanges = 0, drawCalls = 0, drawMicrosTotal = 0, drawMicrosMax = 0, eventLines = 0;
volatile LONG targetW = 0, targetH = 0, targetFormat = 0;
// Frames the panel itself was drawn, frames that ended on a target other than the back buffer,
// and how many of those were drawn into the back buffer instead ([Shop] OverlayBackBuffer).
volatile LONG panelFrames = 0, offscreenFrames = 0, backBufferDraws = 0, backBufferFailures = 0, offscreenNotes = 0;
bool backBufferFix = false;
void Line(const char* format, ...) {
    if (InterlockedIncrement(&eventLines) > 40) return;
    char buffer[300];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    gate::Event("shop overlay: %s", buffer);
}

// The game thread hands a View over; the drawing side copies it when the serial moves.
void Publish(const coop_shop::View& view) {
    AcquireSRWLockExclusive(&viewLock);
    shared = view;
    ReleaseSRWLockExclusive(&viewLock);
    InterlockedIncrement(&sharedSerial);
    InterlockedExchange(&visible, 1);
}
void Hide() { InterlockedExchange(&visible, 0); }

// --- render thread ---
coop_shop::View view{};
LONG viewSerial = -1;
bool wasLost = false, loggedTarget = false;
void* lastDevice = nullptr;

// The font: printable ASCII from a GDI font into one managed A8R8G8B8 texture,
// one cell per glyph, and a white cell for the panel's solid parts.
struct Font {
    void* texture = nullptr;
    void* device = nullptr;
    int px = 0, texW = 0, texH = 0, cellW = 0, cellH = 0, cols = 0, pad = 0, iconsY = 0;
    float whiteU = 0.0f, whiteV = 0.0f;
    coop_shop::Metrics metrics;
    char face[48] = "";
};
Font font;
void ReleaseFont() {
    if (font.texture) VCall<ULONG>(font.texture, kRelease);
    font = Font{};
}
// The first face of the list that GDI really has (it substitutes silently otherwise).
bool PickFace(HDC dc, int px, HFONT& out, HGDIOBJ& previous, char* face, size_t faceSize) {
    for (const char* want : fontFaces) {
        if (!want[0]) continue;
        HFONT f = CreateFontA(-px, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                              DEFAULT_PITCH | FF_SWISS, want);
        if (!f) continue;
        HGDIOBJ old = SelectObject(dc, f);
        char got[64]{};
        GetTextFaceA(dc, sizeof(got), got);
        if (_stricmp(got, want) == 0) {
            out = f;
            previous = old;
            std::snprintf(face, faceSize, "%s", got);
            return true;
        }
        SelectObject(dc, old);
        DeleteObject(f);
    }
    return false;
}
bool BuildFont(void* device, int px) {
    ReleaseFont();
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    HFONT gdiFont = nullptr;
    HGDIOBJ oldFont = nullptr;
    char face[48] = "";
    if (!PickFace(dc, px, gdiFont, oldFont, face, sizeof(face))) {
        DeleteDC(dc);
        Line("no font face of the list is installed");
        return false;
    }
    TEXTMETRICA tm{};
    GetTextMetricsA(dc, &tm);
    Font f;
    f.px = px;
    f.metrics.lineHeight = tm.tmHeight;
    int widest = 1;
    for (int i = 0; i < 95; ++i) {
        const char c = static_cast<char>(32 + i);
        SIZE s{};
        GetTextExtentPoint32A(dc, &c, 1, &s);
        f.metrics.advance[i] = s.cx;
        if (s.cx > widest) widest = s.cx;
    }
    f.pad = px / 5 < 2 ? 2 : px / 5;
    f.cellW = widest + 2 * f.pad;
    f.cellH = tm.tmHeight + 2;
    static_assert(curse_icon_atlas::kCount == survival_curses::kCurseEnd - 1);
    static_assert(sizeof(curse_icon_atlas::kPixels) == 1 + curse_icon_atlas::kCount * curse_icon_atlas::kSize * curse_icon_atlas::kSize);
    constexpr int iconRows = (curse_icon_atlas::kCount + curse_icon_atlas::kColumns - 1) / curse_icon_atlas::kColumns;
    // Reserve room below the glyphs and white cell for the full-color icons.
    for (f.texW = 256; f.texW <= 4096; f.texW *= 2) {
        f.cols = f.texW / f.cellW;
        if (f.cols < 1) continue;
        const int rows = (96 + f.cols - 1) / f.cols;
        f.iconsY = rows * f.cellH;
        f.texH = 64;
        while (f.texH < f.iconsY + iconRows * curse_icon_atlas::kSize) f.texH *= 2;
        if (f.texH <= f.texW) break;
    }
    if (f.texW > 4096 || f.cols < 1) {
        SelectObject(dc, oldFont);
        DeleteObject(gdiFont);
        DeleteDC(dc);
        return false;
    }
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = f.texW;
    bi.bmiHeader.biHeight = -f.texH;   // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = bitmap && bits;
    if (ok) {
        HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
        std::memset(bits, 0, static_cast<size_t>(f.texW) * f.texH * 4);
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        SetTextAlign(dc, TA_TOP | TA_LEFT);
        for (int i = 0; i < 95; ++i) {
            const char c = static_cast<char>(32 + i);
            TextOutA(dc, (i % f.cols) * f.cellW + f.pad, (i / f.cols) * f.cellH + 1, &c, 1);
        }
        GdiFlush();
        uint32_t* pixels = static_cast<uint32_t*>(bits);
        const int wx = (95 % f.cols) * f.cellW + 2, wy = (95 / f.cols) * f.cellH + 2;
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) pixels[(wy + y) * f.texW + wx + x] = 0xFFFFFFFFu;
        f.whiteU = (wx + 2.0f) / f.texW;
        f.whiteV = (wy + 2.0f) / f.texH;
        void* texture = nullptr;
        // CreateTexture(w, h, levels 1, usage 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr)
        const HRESULT created = VCall<HRESULT>(device, kDevCreateTexture, static_cast<UINT>(f.texW), static_cast<UINT>(f.texH), 1u, 0ul, 21u, 1u, &texture,
                                               static_cast<HANDLE*>(nullptr));
        LockedRect locked{};
        ok = created == 0 && texture && VCall<HRESULT>(texture, kTextureLockRect, 0u, &locked, static_cast<const RECT*>(nullptr), 0ul) == 0 && locked.bits;
        if (ok) {
            for (int y = 0; y < f.texH; ++y) {
                const uint32_t* src = pixels + static_cast<size_t>(y) * f.texW;
                uint32_t* dst = reinterpret_cast<uint32_t*>(static_cast<unsigned char*>(locked.bits) + static_cast<size_t>(y) * locked.pitch);
                for (int x = 0; x < f.texW; ++x) {
                    const uint32_t p = src[x];
                    uint32_t a = p & 0xFF;
                    if (((p >> 8) & 0xFF) > a) a = (p >> 8) & 0xFF;
                    if (((p >> 16) & 0xFF) > a) a = (p >> 16) & 0xFF;
                    dst[x] = (a << 24) | 0x00FFFFFFu;
                }
            }
            for (int i = 0; i < curse_icon_atlas::kCount; ++i) {
                const int startX = i % curse_icon_atlas::kColumns * curse_icon_atlas::kSize;
                const int startY = f.iconsY + i / curse_icon_atlas::kColumns * curse_icon_atlas::kSize;
                for (int y = 0; y < curse_icon_atlas::kSize; ++y) {
                    auto* dst = reinterpret_cast<uint32_t*>(static_cast<unsigned char*>(locked.bits) + static_cast<size_t>(startY + y) * locked.pitch);
                    for (int x = 0; x < curse_icon_atlas::kSize; ++x) {
                        const char code = curse_icon_atlas::kPixels[(i * curse_icon_atlas::kSize + y) * curse_icon_atlas::kSize + x];
                        dst[startX + x] = curse_icon_atlas::kPalette[code <= '9' ? code - '0' : code - 'a' + 10];
                    }
                }
            }
            VCall<HRESULT>(texture, kTextureUnlockRect, 0u);
            f.texture = texture;
            f.device = device;
        } else {
            Line("font texture %dx%d failed: CreateTexture %08X", f.texW, f.texH, static_cast<unsigned>(created));
            if (texture) VCall<ULONG>(texture, kRelease);
        }
        SelectObject(dc, oldBitmap);
    }
    SelectObject(dc, oldFont);
    if (bitmap) DeleteObject(bitmap);
    DeleteObject(gdiFont);
    DeleteDC(dc);
    if (!ok) return false;
    std::snprintf(f.face, sizeof(f.face), "%s", face);
    font = f;
    InterlockedIncrement(&fontBuilds);
    Line("font '%s' %d px: atlas %dx%d, cell %dx%d, line %d (managed texture, kept across a Reset)", font.face, px, font.texW, font.texH, font.cellW, font.cellH,
         font.metrics.lineHeight);
    return true;
}

// --- quads ---
constexpr int kMaxVertices = 6 * 600;
Vertex vertices[kMaxVertices];
int vertexCount = 0;
void* drawDevice = nullptr;
void Flush() {
    if (!vertexCount || !drawDevice) return;
    // DrawPrimitiveUP(D3DPT_TRIANGLELIST, primitives, data, stride)
    VCall<HRESULT>(drawDevice, kDevDrawPrimitiveUP, 4u, static_cast<UINT>(vertexCount / 3), static_cast<const void*>(vertices), static_cast<UINT>(sizeof(Vertex)));
    InterlockedIncrement(&drawCalls);
    vertexCount = 0;
}
void Quad(float x0, float y0, float x1, float y1, uint32_t color, float u0, float v0, float u1, float v1) {
    if (vertexCount + 6 > kMaxVertices) Flush();
    // Half a pixel back: texel centres land on pixel centres.
    x0 -= 0.5f; y0 -= 0.5f; x1 -= 0.5f; y1 -= 0.5f;
    const Vertex a{x0, y0, 0.0f, 1.0f, color, u0, v0}, b{x1, y0, 0.0f, 1.0f, color, u1, v0}, c{x0, y1, 0.0f, 1.0f, color, u0, v1}, d{x1, y1, 0.0f, 1.0f, color, u1, v1};
    Vertex* v = vertices + vertexCount;
    v[0] = a; v[1] = b; v[2] = c; v[3] = c; v[4] = b; v[5] = d;
    vertexCount += 6;
}
void Tri(float ax, float ay, float bx, float by, float cx, float cy, uint32_t color) {
    if (vertexCount + 3 > kMaxVertices) Flush();
    const float u = font.whiteU, v = font.whiteV;
    Vertex* p = vertices + vertexCount;
    p[0] = Vertex{ax - 0.5f, ay - 0.5f, 0.0f, 1.0f, color, u, v};
    p[1] = Vertex{bx - 0.5f, by - 0.5f, 0.0f, 1.0f, color, u, v};
    p[2] = Vertex{cx - 0.5f, cy - 0.5f, 0.0f, 1.0f, color, u, v};
    vertexCount += 3;
}
// A triangle with a colour per corner (the overlay draws Gouraud shaded).
void TriColors(const float* xs, const float* ys, const uint32_t* colors) {
    if (vertexCount + 3 > kMaxVertices) Flush();
    const float u = font.whiteU, v = font.whiteV;
    Vertex* p = vertices + vertexCount;
    for (int k = 0; k < 3; ++k) p[k] = Vertex{xs[k] - 0.5f, ys[k] - 0.5f, 0.0f, 1.0f, colors[k], u, v};
    vertexCount += 3;
}
void Rect(int x, int y, int w, int h, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    Quad(static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + w), static_cast<float>(y + h), color, font.whiteU, font.whiteV, font.whiteU, font.whiteV);
}
int TextWidth(const char* text) { return coop_shop::Measure(font.metrics, text); }
// Colour marks inside a text: 1 starts a key, 3 a topic, 2 goes back to the line's colour.
constexpr char kMarkKey = 1, kMarkEnd = 2, kMarkTopic = 3;
constexpr uint32_t kKeyColor = 0xFFFFD27A, kTopicColor = 0xFF8FEAFF;
void Text(int x, int y, const char* text, uint32_t color) {
    const float tw = static_cast<float>(font.texW), th = static_cast<float>(font.texH);
    const uint32_t lineColor = color;
    for (; *text; ++text) {
        unsigned char c = static_cast<unsigned char>(*text);
        if (c == kMarkKey || c == kMarkTopic || c == kMarkEnd) {
            color = c == kMarkKey ? kKeyColor : c == kMarkTopic ? kTopicColor : lineColor;
            continue;
        }
        if (c < 32 || c > 126) c = '?';
        const int i = c - 32;
        if (c != ' ') {
            const int cx = (i % font.cols) * font.cellW, cy = (i / font.cols) * font.cellH;
            const float x0 = static_cast<float>(x - font.pad), y0 = static_cast<float>(y - 1);
            Quad(x0, y0, x0 + font.cellW, y0 + font.cellH, color, cx / tw, cy / th, (cx + font.cellW) / tw, (cy + font.cellH) / th);
        }
        x += font.metrics.advance[i];
    }
}
// The same glyphs, scale times as large (the banner's title).
void TextScaled(int x, int y, const char* text, uint32_t color, int scale) {
    const float tw = static_cast<float>(font.texW), th = static_cast<float>(font.texH);
    for (; *text; ++text) {
        unsigned char c = static_cast<unsigned char>(*text);
        if (c < 32 || c > 126) c = '?';
        const int i = c - 32;
        if (c != ' ') {
            const int cx = (i % font.cols) * font.cellW, cy = (i / font.cols) * font.cellH;
            const float x0 = static_cast<float>(x - font.pad * scale), y0 = static_cast<float>(y - scale);
            Quad(x0, y0, x0 + font.cellW * scale, y0 + font.cellH * scale, color, cx / tw, cy / th, (cx + font.cellW) / tw, (cy + font.cellH) / th);
        }
        x += font.metrics.advance[i] * scale;
    }
}
void TextFit(int x, int y, const char* text, int maxWidth, uint32_t color) {
    char cut[128];
    coop_shop::FitText(font.metrics, text, maxWidth, cut, sizeof(cut));
    Text(x, y, cut, color);
}

// RIG colours: teal glass, cyan frame and text.
constexpr uint32_t kPanel = 0xC8040D11, kHeaderBand = 0x2A1FA8C8, kScan = 0x0D8FE8FF, kFrame = 0xFF39C8E0, kFrameDim = 0x7039C8E0;
constexpr uint32_t kTitle = 0xFFA8F4FF, kText = 0xFFD6F7FF, kTextDim = 0xFF86BCCB, kPrice = 0xFF8FEAFF;
constexpr uint32_t kPoorLabel = 0x9AA9C7CF, kPoorPrice = 0xD8FF7466, kUnavailable = 0x787F98A0;
constexpr uint32_t kSelectBar = 0x4438C8E0, kSelectMark = 0xFF6FF2FF, kTabActive = 0x4C38C8E0, kTabText = 0xB88FD8E8;
constexpr uint32_t kGood = 0xFF8CFFB4, kBad = 0xFFFF7A68, kHint = 0xA87FD0E0;

// Where the last drawn panel put its tabs, rows and scroll arrows, in render
// target pixels, for the mouse (the game thread maps the pointer through it).
struct HitMap {
    int valid = 0, w = 0, h = 0;
    int panelX0 = 0, panelY0 = 0, panelX1 = 0, panelY1 = 0;
    int tabCount = 0, tabX0[8]{}, tabX1[8]{}, tabY0 = 0, tabY1 = 0;
    int rowsX0 = 0, rowsX1 = 0, rowsY0 = 0, rowLine = 1, rowsShown = 0, rowFirst = 0, arrowX0 = 0;
};
SRWLOCK hitLock = SRWLOCK_INIT;
HitMap hitShared{};
void PublishHits(const HitMap& m) {
    AcquireSRWLockExclusive(&hitLock);
    hitShared = m;
    ReleaseSRWLockExclusive(&hitLock);
}
HitMap Hits() {
    AcquireSRWLockShared(&hitLock);
    const HitMap m = hitShared;
    ReleaseSRWLockShared(&hitLock);
    return m;
}
// The panel's mouse pointer, set by the game thread in render target pixels.
volatile LONG pointerOn = 0, pointerX = 0, pointerY = 0;
void SetPointer(bool on, int x, int y) {
    InterlockedExchange(&pointerX, x);
    InterlockedExchange(&pointerY, y);
    InterlockedExchange(&pointerOn, on ? 1 : 0);
}

void DrawView(int W, int H) {
    const int px = font.px;
    const coop_shop::Layout l = coop_shop::PanelLayout(W, H, px, font.metrics.lineHeight, view.rowCapacity);
    HitMap hits;
    hits.valid = 1;
    hits.w = W;
    hits.h = H;
    hits.panelX0 = l.x;
    hits.panelY0 = l.y;
    hits.panelX1 = l.x + l.w;
    hits.panelY1 = l.y + l.h;
    const int t = px / 16 < 1 ? 1 : px / 16;
    const int left = l.x + l.pad, right = l.x + l.w - l.pad;
    // glass, scan lines, header band
    Rect(l.x, l.y, l.w, l.h, kPanel);
    const int step = px / 8 < 3 ? 3 : px / 8;
    for (int y = l.y + step; y < l.y + l.h; y += step) Rect(l.x, y, l.w, 1, kScan);
    Rect(l.x, l.y, l.w, l.tabsY - l.y - l.pad / 4, kHeaderBand);
    // frame and corner brackets
    Rect(l.x, l.y, l.w, t, kFrameDim);
    Rect(l.x, l.y + l.h - t, l.w, t, kFrameDim);
    Rect(l.x, l.y, t, l.h, kFrameDim);
    Rect(l.x + l.w - t, l.y, t, l.h, kFrameDim);
    const int arm = px, thick = 2 * t;
    Rect(l.x - t, l.y - t, arm, thick, kFrame); Rect(l.x - t, l.y - t, thick, arm, kFrame);
    Rect(l.x + l.w - arm + t, l.y - t, arm, thick, kFrame); Rect(l.x + l.w - thick + t, l.y - t, thick, arm, kFrame);
    Rect(l.x - t, l.y + l.h - thick + t, arm, thick, kFrame); Rect(l.x - t, l.y + l.h - arm + t, thick, arm, kFrame);
    Rect(l.x + l.w - arm + t, l.y + l.h - thick + t, arm, thick, kFrame); Rect(l.x + l.w - thick + t, l.y + l.h - arm + t, thick, arm, kFrame);
    // title and credits
    const int creditsW = TextWidth(view.credits);
    Text(right - creditsW, l.titleY, view.credits, kPrice);
    TextFit(left, l.titleY, view.title, right - creditsW - px - left, kTitle);
    TextFit(left, l.waveY, view.wave, right - left, kTextDim);
    Rect(left, l.tabsY - l.pad / 4 - t, right - left, t, kFrameDim);
    // tabs, spread over the width
    const bool ownTabs = view.tabCount > 0 && view.tabCount <= 8;
    const int tabs = ownTabs ? view.tabCount : coop_shop::kTabs;
    auto tabName = [&](int i) { return ownTabs ? static_cast<const char*>(view.tabNames[i]) : coop_shop::TabName(i); };
    int names = 0;
    for (int i = 0; i < tabs; ++i) names += TextWidth(tabName(i));
    int gap = (right - left - names) / tabs;
    if (gap > px) gap = px;
    if (gap < px / 4) gap = px / 4;
    int x = left + gap / 2;
    hits.tabCount = tabs < 8 ? tabs : 8;
    hits.tabY0 = l.tabsY - px / 8;
    hits.tabY1 = l.tabsY - px / 8 + l.line;
    for (int i = 0; i < tabs; ++i) {
        const char* name = tabName(i);
        const int w = TextWidth(name);
        if (i < 8) { hits.tabX0[i] = x - gap / 2; hits.tabX1[i] = x + w + gap / 2; }
        if (i == view.tab) {
            Rect(x - gap / 2, l.tabsY - px / 8, w + gap, l.line, kTabActive);
            Rect(x - gap / 2, l.tabsY - px / 8 + l.line - thick, w + gap, thick, kFrame);
        }
        Text(x, l.tabsY, name, i == view.tab ? kTitle : kTabText);
        x += w + gap;
    }
    Rect(left, l.rowsY - l.pad / 4 - t, right - left, t, kFrameDim);
    // rows: the overlay may hold fewer than the shop sent; the selection stays in view
    int first = 0;
    const int shown = view.rowCount < l.rows ? view.rowCount : l.rows;
    for (int i = 0; i < view.rowCount; ++i)
        if ((view.rows[i].style & coop_shop::kRowSelected) && i >= shown) first = i - shown + 1;
    for (int k = 0; k < shown; ++k) {
        const coop_shop::Row& r = view.rows[first + k];
        const int y = l.rowsY + k * l.line;
        const bool selected = (r.style & coop_shop::kRowSelected) != 0;
        const int style = r.style & 0x7F;
        if (selected) {
            Rect(left - l.pad / 2, y - px / 8, right - left + l.pad, l.line, kSelectBar);
            Rect(left - l.pad / 2, y - px / 8, thick, l.line, kSelectMark);
        }
        const uint32_t labelColor = style == coop_shop::kRowUnavailable ? kUnavailable : style == coop_shop::kRowTooPoor ? kPoorLabel : selected ? kTitle : kText;
        const uint32_t priceColor = style == coop_shop::kRowUnavailable ? kUnavailable : style == coop_shop::kRowTooPoor ? kPoorPrice : kPrice;
        int priceW = TextWidth(r.right);
        Text(right - priceW, y, r.right, priceColor);
        if (r.struck[0]) {   // paid by a power node: the price it would have cost, faded and struck through
            const int gapW = TextWidth(" ");
            const int struckW = TextWidth(r.struck);
            const int sx = right - priceW - gapW - struckW;
            const uint32_t faded = (priceColor & 0x00FFFFFFu) | 0x70000000u;
            Text(sx, y, r.struck, faded);
            Rect(sx - px / 16, y + (l.line - px / 4) / 2, struckW + px / 8, thick > 1 ? thick : 1, faded);
            priceW += gapW + struckW;
        }
        TextFit(left + px / 2, y, r.label, right - priceW - px - (left + px / 2), labelColor);
    }
    if (view.rowCount == 0) Text(left + px / 2, l.rowsY, "Nothing on offer here", kUnavailable);
    if (view.above || first > 0) Text(l.x + l.w - l.pad / 2 - TextWidth("^") / 2, l.rowsY, "^", kTextDim);
    if (view.below || first + shown < view.rowCount) Text(l.x + l.w - l.pad / 2 - TextWidth("v") / 2, l.rowsY + (shown - 1) * l.line, "v", kTextDim);
    hits.rowsX0 = left - l.pad / 2;
    hits.rowsX1 = right + l.pad / 2;
    hits.rowsY0 = l.rowsY - px / 8;
    hits.rowLine = l.line > 0 ? l.line : 1;
    hits.rowsShown = shown;
    hits.rowFirst = first;
    hits.arrowX0 = l.x + l.w - l.pad;
    PublishHits(hits);
    Rect(left, l.detailY - l.pad / 4 - t, right - left, t, kFrameDim);
    TextFit(left, l.detailY, view.detail, right - left, kTextDim);
    const uint32_t statusColor = view.statusKind == coop_shop::kStatusGood ? kGood : view.statusKind == coop_shop::kStatusBad ? kBad : kText;
    TextFit(left, l.statusY, view.status, right - left, statusColor);
    TextFit(left, l.hintY, view.hint, right - left, kHint);
}

// 0.1.3.404 (the user: "disable the rig special and other similar messages in loading screens"):
// while the game's own loading screen is up, the mod's messages stay off it: the power-up and
// RIG Special notices (top right), the band across the middle, the top left note, the hint and
// info cards, the pages, the curse icons and the power-up timers. A message raised under the
// loading screen waits and comes up for its full time once the loading screen is gone; one that
// was already up when the loading screen came just runs out unseen. The panels (debug menu, server
// browser), the chat and the curtain are not messages and keep drawing.
// The loading screen is up while the level manager loads or waits at OkToStart (state 1 to 15),
// and while the Flash loading screen SP99 is open: with the level manager RUNNING (it closes when the
// camera is back on Isaac) for at most kLoadingTailMs after RUNNING or after SP99 last showed, and
// with no level (0.1.3.452: between two levels, or the level manager not readable) for at most
// kLoadingNoLevelMs after it last showed. A missed CloseScreen keeps nothing away for good.
// 0.1.3.452 (the user: "remove the overlay messages in the loading screen", still seen on 0.1.3.404):
// while it is up the overlay draws nothing but an open panel, the chat being typed and the curtain:
// no HUD line, power-up marks, subtitles, gadget menu, veil, timers or messages.
constexpr DWORD kLoadingTailMs = 10000, kLoadingNoLevelMs = 60000;
volatile LONG loadingNow = 0;      // render thread, each frame: the loading screen is up
volatile LONG loadingGen = 0;      // +1 when a loading screen comes (0: none seen yet)
volatile LONG loadingEndAt = 0;    // when the last one went (GetTickCount | 1)
volatile LONG loadingScreens = 0, loadingHeld = 0, loadingHidden = 0, loadingLines = 0;
DWORD loadingRunningSince = 0;   // render thread: when the level manager reached RUNNING
bool loadingRunning = false;
bool LoadingScreenUp() { return InterlockedCompareExchange(&loadingNow, 0, 0) != 0; }
// Render thread, once a frame before the messages are taken.
void NoteLoadingScreen(DWORD now) {
    const uint32_t state = mpmap::LmState(nullptr);
    const bool open = focusrate::padhold::LoadingOpen();
    const DWORD shownAt = focusrate::padhold::LoadingShownAt();
    const bool shownLately = shownAt && now - shownAt < kLoadingTailMs;
    bool up = false;
    if (state >= 1 && state < coop_mpmap::kRunning) {
        up = true;
        loadingRunning = false;
    } else if (state == coop_mpmap::kRunning) {
        if (!loadingRunning) { loadingRunning = true; loadingRunningSince = now; }
        up = open && (now - loadingRunningSince < kLoadingTailMs || shownLately);
    } else {
        loadingRunning = false;
        up = open && shownAt && now - shownAt < kLoadingNoLevelMs;
    }
    const bool was = InterlockedCompareExchange(&loadingNow, 0, 0) != 0;
    if (up && !was) {
        InterlockedIncrement(&loadingGen);
        InterlockedIncrement(&loadingScreens);
    } else if (!up && was) {
        InterlockedExchange(&loadingEndAt, static_cast<LONG>(now | 1));
    }
    if (up != was && InterlockedIncrement(&loadingLines) <= 60)
        Line("loading screen %s: level manager state %u (%s), SP99 %s", up ? "up, overlay messages held" : "gone, overlay messages back", state,
             state <= coop_mpmap::kRunning ? coop_mpmap::StateName(state) : "no level manager", open ? "open" : "closed");
    InterlockedExchange(&loadingNow, up ? 1 : 0);
}
// Any thread, as a message is raised: the loading screen it waits for (0: it shows at once).
LONG HoldForLoading() {
    if (!LoadingScreenUp()) return 0;
    InterlockedIncrement(&loadingHeld);
    const LONG gen = InterlockedCompareExchange(&loadingGen, 0, 0);
    return gen ? gen : 1;
}
// Render thread, as a message is taken: its time on screen. Under the loading screen nothing; a
// message that waited for it from the loading screen's end; one that waited for an older loading
// screen is over.
DWORD UntilAfterLoading(LONG held, DWORD ms, DWORD until) {
    if (LoadingScreenUp()) {
        if (until) InterlockedIncrement(&loadingHidden);
        return 0;
    }
    if (!held || !until) return until;
    if (held != InterlockedCompareExchange(&loadingGen, 0, 0)) return 0;
    const DWORD at = static_cast<DWORD>(InterlockedCompareExchange(&loadingEndAt, 0, 0)) + (ms ? ms : 1);
    return at ? at : 1;
}

// A band across the middle of the screen (the respawn countdown). It is drawn
// over everything the game draws, death camera and blood screen included, where
// the RIG notices do not show.
struct Banner { char title[48]; char line[96]; DWORD until, ms; LONG held; };
SRWLOCK bannerLock = SRWLOCK_INIT;
Banner bannerShared{}, bannerView{};
volatile LONG bannerFrames = 0, bannerShows = 0;
void ShowBanner(const char* title, const char* line, DWORD ms) {
    AcquireSRWLockExclusive(&bannerLock);
    std::snprintf(bannerShared.title, sizeof(bannerShared.title), "%s", title ? title : "");
    std::snprintf(bannerShared.line, sizeof(bannerShared.line), "%s", line ? line : "");
    bannerShared.until = GetTickCount() + ms;
    if (!bannerShared.until) bannerShared.until = 1;
    bannerShared.ms = ms;
    bannerShared.held = HoldForLoading();   // 0.1.3.404
    ReleaseSRWLockExclusive(&bannerLock);
    InterlockedIncrement(&bannerShows);
}
void HideBanner() {
    AcquireSRWLockExclusive(&bannerLock);
    bannerShared.until = 0;
    ReleaseSRWLockExclusive(&bannerLock);
}
// Render thread: takes the current banner; true while it is up.
bool TakeBanner() {
    AcquireSRWLockShared(&bannerLock);
    bannerView = bannerShared;
    ReleaseSRWLockShared(&bannerLock);
    bannerView.until = UntilAfterLoading(bannerView.held, bannerView.ms, bannerView.until);
    return bannerView.until && static_cast<LONG>(bannerView.until - GetTickCount()) > 0;
}
constexpr uint32_t kBannerBand = 0xB4000000, kBannerTitle = 0xFFFF5A48;
// A power-up's notice in the top right corner, above its timer ([Buffs] Notice=1): the band
// across the middle (ShowBanner) was in the way of the fight (user, 25.11.).
struct CornerNotice { char title[48]; char line[96]; uint32_t color; DWORD until, ms; LONG held; };
SRWLOCK cornerLock = SRWLOCK_INIT;
CornerNotice cornerShared{}, cornerView{};
volatile LONG cornerShows = 0;
void ShowCornerNotice(const char* title, const char* line, uint32_t color, DWORD ms) {
    AcquireSRWLockExclusive(&cornerLock);
    std::snprintf(cornerShared.title, sizeof(cornerShared.title), "%s", title ? title : "");
    std::snprintf(cornerShared.line, sizeof(cornerShared.line), "%s", line ? line : "");
    cornerShared.color = color;
    cornerShared.ms = ms ? ms : 1;
    cornerShared.until = GetTickCount() + cornerShared.ms;
    if (!cornerShared.until) cornerShared.until = 1;
    cornerShared.held = HoldForLoading();   // 0.1.3.404
    ReleaseSRWLockExclusive(&cornerLock);
    InterlockedIncrement(&cornerShows);
}
bool TakeCornerNotice() {
    AcquireSRWLockShared(&cornerLock);
    cornerView = cornerShared;
    ReleaseSRWLockShared(&cornerLock);
    cornerView.until = UntilAfterLoading(cornerView.held, cornerView.ms, cornerView.until);
    return cornerView.until && static_cast<LONG>(cornerView.until - GetTickCount()) > 0;
}
// A one-line note in the top left corner for the trailer camera's speed and state changes:
// a new note replaces the last one at once, so stepping through values never stacks up.
struct CornerNote { char text[64]; DWORD until, ms; LONG held; };
SRWLOCK noteLock = SRWLOCK_INIT;
CornerNote noteShared{}, noteView{};
volatile LONG noteShows = 0;
void ShowNote(const char* text, DWORD ms) {
    AcquireSRWLockExclusive(&noteLock);
    std::snprintf(noteShared.text, sizeof(noteShared.text), "%s", text ? text : "");
    noteShared.until = GetTickCount() + ms;
    if (!noteShared.until) noteShared.until = 1;
    noteShared.ms = ms;
    noteShared.held = HoldForLoading();   // 0.1.3.404
    ReleaseSRWLockExclusive(&noteLock);
    InterlockedIncrement(&noteShows);
}
bool TakeNote() {
    AcquireSRWLockShared(&noteLock);
    noteView = noteShared;
    ReleaseSRWLockShared(&noteLock);
    noteView.until = UntilAfterLoading(noteView.held, noteView.ms, noteView.until);
    return noteView.until && static_cast<LONG>(noteView.until - GetTickCount()) > 0;
}
void DrawNote() {
    const int px = font.px, lh = font.metrics.lineHeight;
    const int w = TextWidth(noteView.text) + px, h = lh + px / 2;
    Rect(px, px, w, h, kBannerBand);
    Text(px + px / 2, px + px / 4, noteView.text, kText);
}
void DrawBanner(int W, int H) {
    const int px = font.px, lh = font.metrics.lineHeight, t = px / 16 < 1 ? 1 : px / 16;
    const int titleW = TextWidth(bannerView.title) * 2, lineW = TextWidth(bannerView.line);
    const int bandH = lh * 2 + lh + px, y = H * 3 / 8;
    Rect(0, y, W, bandH, kBannerBand);
    Rect(0, y, W, t, kFrameDim);
    Rect(0, y + bandH - t, W, t, kFrameDim);
    TextScaled((W - titleW) / 2, y + px / 3, bannerView.title, kBannerTitle, 2);
    Text((W - lineW) / 2, y + px / 3 + lh * 2, bannerView.line, kText);
    InterlockedIncrement(&bannerFrames);
}

// A hint card low in the middle of the screen, menus included: what happened (the
// button's or the notice's own words), why, and the fix. A refused join or launch says
// more than its button label can hold ([Notice] OverlayHints).
struct HintCard { char what[96]; char why[240]; char fix[200]; DWORD until, ms; LONG held; bool info; };
SRWLOCK hintLock = SRWLOCK_INIT;
HintCard hintShared{}, hintView{};
bool hintsOn = true;
DWORD hintMaxMs = 5000;   // [Notice] OverlayHintSeconds: a hint card stays at most this long (02.11.: 15 s was too long)
volatile LONG hintShows = 0, hintFrames = 0, hintLines = 0;
void ShowHint(const char* what, const char* why, const char* fix, DWORD ms) {
    if (InterlockedIncrement(&hintLines) <= 120) Line("hint: %s | why: %s | fix: %s", what ? what : "", why ? why : "", fix ? fix : "");
    if (!hintsOn) return;
    AcquireSRWLockExclusive(&hintLock);
    std::snprintf(hintShared.what, sizeof(hintShared.what), "%s", what ? what : "");
    std::snprintf(hintShared.why, sizeof(hintShared.why), "%s", why ? why : "");
    std::snprintf(hintShared.fix, sizeof(hintShared.fix), "%s", fix ? fix : "");
    hintShared.ms = hintMaxMs && ms > hintMaxMs ? hintMaxMs : ms;
    hintShared.until = GetTickCount() + hintShared.ms;
    if (!hintShared.until) hintShared.until = 1;
    hintShared.held = HoldForLoading();   // 0.1.3.404
    hintShared.info = false;
    ReleaseSRWLockExclusive(&hintLock);
    InterlockedIncrement(&hintShows);
}
// The same card for a plain tip: a title and two lines, no why and fix.
void ShowInfo(const char* title, const char* line1, const char* line2, DWORD ms) {
    ShowHint(title, line1, line2, ms);
    AcquireSRWLockExclusive(&hintLock);
    hintShared.info = true;
    ReleaseSRWLockExclusive(&hintLock);
}
// The release notice: the info card past [Notice] OverlayHints and the hint length cap.
void ShowNotice(const char* title, const char* line1, const char* line2, DWORD ms) {
    if (InterlockedIncrement(&hintLines) <= 120) Line("notice: %s | %s | %s", title, line1, line2);
    AcquireSRWLockExclusive(&hintLock);
    std::snprintf(hintShared.what, sizeof(hintShared.what), "%s", title);
    std::snprintf(hintShared.why, sizeof(hintShared.why), "%s", line1);
    std::snprintf(hintShared.fix, sizeof(hintShared.fix), "%s", line2);
    hintShared.until = GetTickCount() + ms;
    if (!hintShared.until) hintShared.until = 1;
    hintShared.ms = ms;
    hintShared.held = HoldForLoading();   // 0.1.3.404
    hintShared.info = true;
    ReleaseSRWLockExclusive(&hintLock);
    InterlockedIncrement(&hintShows);
}
// Render thread: takes the current card; true while it is up.
bool TakeHint() {
    AcquireSRWLockShared(&hintLock);
    hintView = hintShared;
    ReleaseSRWLockShared(&hintLock);
    hintView.until = UntilAfterLoading(hintView.held, hintView.ms, hintView.until);
    return hintView.until && static_cast<LONG>(hintView.until - GetTickCount()) > 0;
}
// Words onto at most `cap` lines of maxWidth; the last one is cut to fit.
int WrapLines(const char* prefix, const char* text, int maxWidth, char (*out)[128], int cap) {
    if (!text || !text[0] || cap <= 0) return 0;
    char all[360];
    std::snprintf(all, sizeof(all), "%s%s", prefix, text);
    int n = 0;
    const char* p = all;
    while (*p && n < cap) {
        const int length = static_cast<int>(std::strlen(p));
        if (n == cap - 1 || TextWidth(p) <= maxWidth) {
            char cut[128];
            coop_shop::FitText(font.metrics, p, maxWidth, cut, sizeof(cut));
            std::snprintf(out[n++], 128, "%s", cut);
            break;
        }
        int best = 0;
        for (int i = 1; i <= length && i < 127; ++i) {
            if (p[i] != ' ' && p[i] != 0) continue;
            char line[128];
            std::memcpy(line, p, static_cast<size_t>(i));
            line[i] = 0;
            if (TextWidth(line) > maxWidth) break;
            best = i;
        }
        if (!best) best = length < 120 ? length : 120;
        std::memcpy(out[n], p, static_cast<size_t>(best));
        out[n++][best] = 0;
        p += best;
        while (*p == ' ') ++p;
    }
    return n;
}
constexpr uint32_t kHintTitle = 0xFFFFC266;
void DrawHint(int W, int H) {
    const int px = font.px, lh = font.metrics.lineHeight, t = px / 16 < 1 ? 1 : px / 16, pad = px / 2;
    const int width = W * 3 / 5, x = (W - width) / 2, inner = width - pad * 2;
    char lines[7][128];
    uint32_t colors[7];
    int n = 0;
    n += WrapLines("", hintView.what, inner, lines + n, 1);
    colors[0] = kHintTitle;
    const int whyLines = WrapLines(hintView.info ? "" : "Why: ", hintView.why, inner, lines + n, 3);
    for (int i = 0; i < whyLines; ++i) colors[n + i] = kText;
    n += whyLines;
    const int fixLines = WrapLines(hintView.info ? "" : "Fix: ", hintView.fix, inner, lines + n, 3);
    for (int i = 0; i < fixLines; ++i) colors[n + i] = hintView.info ? kText : kGood;
    n += fixLines;
    if (!n) return;
    const int h = pad * 2 + lh * n;
    const int y = H - h - H / 9;
    Rect(x, y, width, h, kPanel);
    Rect(x, y, width, t, kFrame);
    Rect(x, y + h - t, width, t, kFrameDim);
    for (int i = 0; i < n; ++i) Text(x + pad, y + pad + i * lh, lines[i], colors[i]);
    InterlockedIncrement(&hintFrames);
}

// The chat (runtime_coop_chat.inc): the last lines at the lower left, each for ChatSeconds and then
// faded, all of them while typing, with the line being typed under them ("SAY: ...").
struct ChatView {
    char lines[8][148];
    uint32_t colors[8];
    DWORD at[8];
    int count;
    bool typing;
    char input[128];
    DWORD showMs;
    char prompt[16];   // before the line being typed ("SAY:" when empty)
};
SRWLOCK chatLock = SRWLOCK_INIT;
ChatView chatShared{}, chatView{};
volatile LONG chatFrames = 0;
void SetChat(const ChatView& v) {
    AcquireSRWLockExclusive(&chatLock);
    chatShared = v;
    ReleaseSRWLockExclusive(&chatLock);
}
bool TakeChat() {
    AcquireSRWLockShared(&chatLock);
    chatView = chatShared;
    ReleaseSRWLockShared(&chatLock);
    if (chatView.typing) return true;
    const DWORD now = GetTickCount();
    for (int i = 0; i < chatView.count; ++i)
        if (now - chatView.at[i] < chatView.showMs + 1000) return true;
    return false;
}
void DrawChat(int W, int H) {
    const int lh = font.metrics.lineHeight, pad = font.px / 3, x = W / 50;
    const int width = W * 2 / 5;
    const DWORD now = GetTickCount();
    int y = H * 3 / 4;   // the input line's top; the lines go up from it
    if (chatView.typing) {
        char line[160];
        const bool caret = (now / 500) % 2 == 0;
        std::snprintf(line, sizeof(line), "%s %s%s", chatView.prompt[0] ? chatView.prompt : "SAY:", chatView.input, caret ? "_" : "");
        Rect(x - pad, y - pad / 2, width, lh + pad, 0xC8040D11u);
        Rect(x - pad, y - pad / 2, width, 1, 0xFF39C8E0u);
        Text(x, y, line, 0xFFFFC266u);
    }
    for (int i = chatView.count - 1, row = 1; i >= 0; --i, ++row) {
        const DWORD age = now - chatView.at[i];
        float fade = 1.0f;
        if (!chatView.typing) {
            if (age >= chatView.showMs + 1000) continue;
            if (age > chatView.showMs) fade = 1.0f - static_cast<float>(age - chatView.showMs) / 1000.0f;
        }
        const int ly = y - row * lh;
        const uint32_t a = static_cast<uint32_t>(fade * 255.0f) & 0xFF;
        Rect(x - pad, ly, width, lh, (static_cast<uint32_t>(fade * 150.0f) << 24) | 0x040D11u);
        Text(x + 1, ly + 1, chatView.lines[i], (a * 2 / 3) << 24);
        Text(x, ly, chatView.lines[i], (a << 24) | (chatView.colors[i] & 0xFFFFFFu));
    }
    InterlockedIncrement(&chatFrames);
}

// A page card in the middle of the screen: a title and up to 16 lines, each wrapped to
// two at most (the Multiplayer screen's records, how to play and about). The same page
// again closes it, so does its time running out.
struct PageCard { char title[96]; char lines[16][200]; int count; DWORD until, ms; LONG held; };
SRWLOCK pageLock = SRWLOCK_INIT;
PageCard pageShared{}, pageView{};
volatile LONG pageShows = 0, pageFrames = 0;
// True when it opened, false when the same page was up and is closed now.
bool ShowPage(const char* title, const char* const* lines, int count, DWORD ms) {
    AcquireSRWLockExclusive(&pageLock);
    const bool same = pageShared.until && static_cast<LONG>(pageShared.until - GetTickCount()) > 0 && std::strcmp(pageShared.title, title) == 0;
    if (same) {
        pageShared.until = 0;
    } else {
        std::snprintf(pageShared.title, sizeof(pageShared.title), "%s", title);
        pageShared.count = count < 16 ? count : 16;
        for (int i = 0; i < pageShared.count; ++i) std::snprintf(pageShared.lines[i], sizeof(pageShared.lines[i]), "%s", lines[i] ? lines[i] : "");
        pageShared.until = GetTickCount() + ms;
        if (!pageShared.until) pageShared.until = 1;
        pageShared.ms = ms;
        pageShared.held = HoldForLoading();   // 0.1.3.404
    }
    ReleaseSRWLockExclusive(&pageLock);
    if (!same) InterlockedIncrement(&pageShows);
    return !same;
}
bool TakePage() {
    AcquireSRWLockShared(&pageLock);
    pageView = pageShared;
    ReleaseSRWLockShared(&pageLock);
    pageView.until = UntilAfterLoading(pageView.held, pageView.ms, pageView.until);
    return pageView.until && static_cast<LONG>(pageView.until - GetTickCount()) > 0;
}
void DrawPage(int W, int H) {
    const int lh = font.metrics.lineHeight, t = font.px / 16 < 1 ? 1 : font.px / 16, pad = font.px / 2;
    const int width = W * 2 / 3, x = (W - width) / 2, inner = width - pad * 2;
    char lines[34][128];
    uint32_t colors[34];
    int n = WrapLines("", pageView.title, inner, lines, 1);
    colors[0] = kHintTitle;
    for (int i = 0; i < pageView.count && n < 32; ++i) {
        const int got = WrapLines("", pageView.lines[i], inner, lines + n, 2);
        for (int k = 0; k < got; ++k) colors[n + k] = kText;
        n += got;
    }
    if (!n) return;
    const int h = pad * 2 + lh * n;
    const int y = (H - h) / 2;
    Rect(x, y, width, h, kPanel);
    Rect(x, y, width, t, kFrame);
    Rect(x, y + h - t, width, t, kFrameDim);
    for (int i = 0; i < n; ++i) Text(x + pad, y + pad + i * lh, lines[i], colors[i]);
    InterlockedIncrement(&pageFrames);
}

// A black screen over an MP map's first moments ([MpMap] ArrivalCurtain): the
// loading screen is gone a moment before the player's body and camera stand, and
// the camera looks into the void meanwhile. runtime_coop_mpmap.inc raises it at
// the arrival and lifts it once the body (or the necro ghost) stands; it falls by
// itself at the deadline.
volatile LONG curtainUntil = 0, curtainShows = 0, curtainFrames = 0;
void Curtain(DWORD ms) {
    DWORD until = GetTickCount() + ms;
    if (!until) until = 1;
    InterlockedExchange(&curtainUntil, static_cast<LONG>(until));
    InterlockedIncrement(&curtainShows);
}
void LiftCurtain() { InterlockedExchange(&curtainUntil, 0); }
bool CurtainUp() {
    const DWORD until = static_cast<DWORD>(InterlockedCompareExchange(&curtainUntil, 0, 0));
    return until && static_cast<LONG>(until - GetTickCount()) > 0;
}
constexpr uint32_t kCurtain = 0xFF000000, kCurtainText = 0xB0D6F7FF;
void DrawCurtain(int W, int H) {
    Rect(0, 0, W, H, kCurtain);
    const char* text = "LOADING";
    Text((W - TextWidth(text)) / 2, H / 2 - font.metrics.lineHeight / 2, text, kCurtainText);
    InterlockedIncrement(&curtainFrames);
}

// The Dementia mutator's veil (runtime_coop_dementia.inc), this machine only: a lasting
// vignette and tint for the stage, and bursts (flicker, glitch bands, flashes) that are
// worked out per frame from their start, length and seed. Drawn under everything else.
enum VeilBurst : int { kVeilNone = 0, kVeilFlickerMild, kVeilFlicker, kVeilFlickerHeavy, kVeilFreakout, kVeilGlitch, kVeilFlash };
struct Veil {
    DWORD start = 0, until = 0;
    int kind = kVeilNone;
    float strength = 0.0f;
    uint32_t seed = 0;
    float ambient = 0.0f;        // 0..1: vignette and tint of the stage
    uint32_t tint = 0x0020A0A0;  // RGB of the tint
    bool gentle = false;         // [Dementia] Flashes=0: no full blackouts, no white flashes
};
SRWLOCK veilLock = SRWLOCK_INIT;
Veil veilShared, veilView;
bool veilNow = false;   // render thread: this frame draws it
bool vignetteNow = false;   // render thread: the power-ups' vignette this frame
volatile LONG veilBursts = 0, veilFrames = 0;
void VeilBurstStart(int kind, float strength, DWORD ms, uint32_t seed) {
    AcquireSRWLockExclusive(&veilLock);
    veilShared.kind = kind;
    veilShared.strength = strength;
    veilShared.seed = seed;
    veilShared.start = GetTickCount();
    veilShared.until = veilShared.start + ms;
    ReleaseSRWLockExclusive(&veilLock);
    InterlockedIncrement(&veilBursts);
}
void VeilAmbient(float level, uint32_t tint, bool gentle) {
    AcquireSRWLockExclusive(&veilLock);
    veilShared.ambient = level < 0.0f ? 0.0f : level > 1.0f ? 1.0f : level;
    veilShared.tint = tint & 0xFFFFFF;
    veilShared.gentle = gentle;
    ReleaseSRWLockExclusive(&veilLock);
}
bool TakeVeil() {
    AcquireSRWLockShared(&veilLock);
    veilView = veilShared;
    ReleaseSRWLockShared(&veilLock);
    return veilView.ambient > 0.01f || (veilView.until && static_cast<LONG>(veilView.until - GetTickCount()) > 0);
}
uint32_t VeilHash(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
    return h;
}
float VeilUnit(uint32_t a, uint32_t b) { return static_cast<float>(VeilHash(a, b) >> 8) / 16777216.0f; }
uint32_t VeilColor(uint32_t rgb, float alpha) {
    const int a = alpha <= 0.0f ? 0 : alpha >= 1.0f ? 255 : static_cast<int>(alpha * 255.0f);
    return static_cast<uint32_t>(a) << 24 | (rgb & 0xFFFFFF);
}
// How dark a flicker is at t ms: dips of 50..150 ms, `count` of them spread over `length`.
float VeilDips(uint32_t seed, unsigned count, DWORD length, DWORD t) {
    float dark = 0.0f;
    for (unsigned k = 0; k < count; ++k) {
        const float center = VeilUnit(seed, k * 3) * static_cast<float>(length);
        const float half = 25.0f + VeilUnit(seed, k * 3 + 1) * 50.0f;
        const float depth = 0.6f + VeilUnit(seed, k * 3 + 2) * 0.4f;
        const float d = std::fabs(static_cast<float>(t) - center);
        if (d < half) dark = std::max(dark, depth * (1.0f - d / half * 0.3f));
    }
    return dark;
}
void DrawVeil(int W, int H) {
    const Veil& v = veilView;
    const DWORD now = GetTickCount();
    float ambient = v.ambient;
    // the heartbeat of the late stages: two quick swells of the vignette, about 70 a minute
    if (ambient >= 0.6f) {
        const DWORD beat = now % 860;
        const float swell = beat < 120 ? beat / 120.0f : beat < 240 ? 1.0f - (beat - 120) / 120.0f : beat < 300 ? 0.0f : beat < 390 ? (beat - 300) / 90.0f * 0.6f
                          : beat < 480 ? 0.6f - (beat - 390) / 90.0f * 0.6f : 0.0f;
        ambient = std::min(1.0f, ambient + swell * 0.25f);
    }
    float dark = 0.0f, white = 0.0f, red = 0.0f, glitch = 0.0f;
    if (v.until && static_cast<LONG>(v.until - now) > 0) {
        const DWORD length = v.until - v.start, t = now - v.start;
        const float fade = t > length - 200 ? (length - t) / 200.0f : 1.0f;
        switch (v.kind) {
        case kVeilFlickerMild: dark = VeilDips(v.seed, 4, length, t) * 0.45f; break;
        case kVeilFlicker: dark = VeilDips(v.seed, 8, length, t) * 0.8f; break;
        case kVeilFlickerHeavy:
            dark = VeilDips(v.seed, 14, length, t);
            white = VeilDips(v.seed ^ 0x5A5A, 3, length, t) * 0.7f;
            break;
        case kVeilFreakout:
            dark = VeilDips(v.seed, 18, length, t);
            white = VeilDips(v.seed ^ 0x5A5A, 4, length, t) * 0.6f;
            red = (0.5f + 0.5f * std::sin(static_cast<float>(t) * 0.012f)) * 0.35f * fade;
            glitch = 0.6f * fade;
            break;
        case kVeilGlitch: glitch = fade; break;
        case kVeilFlash: white = t < 120 ? 1.0f : std::max(0.0f, 1.0f - (t - 120) / 500.0f); break;
        default: break;
        }
        dark *= v.strength;
        white *= v.strength;
        glitch *= v.strength;
    }
    if (v.gentle) { dark = std::min(dark, 0.5f); white = std::min(white, 0.25f); }
    // the stage's tint, then the vignette in rings, darker towards the edge
    if (ambient > 0.0f) Rect(0, 0, W, H, VeilColor(v.tint, ambient * 0.10f));
    const int rings = 10, depthPx = static_cast<int>(std::min(W, H) * (0.10f + 0.22f * ambient));
    for (int i = 0; i < rings && ambient > 0.0f; ++i) {
        const int inset = depthPx * i / rings, band = depthPx / rings + 1;
        const float o = static_cast<float>(rings - i) / rings;
        const uint32_t c = VeilColor(0x000000, ambient * 0.55f * o * o);
        Rect(inset, inset, W - 2 * inset, band, c);
        Rect(inset, H - inset - band, W - 2 * inset, band, c);
        Rect(inset, inset + band, band, H - 2 * inset - 2 * band, c);
        Rect(W - inset - band, inset + band, band, H - 2 * inset - 2 * band, c);
    }
    if (glitch > 0.0f) {
        const uint32_t slot = now / 50;
        for (uint32_t k = 0; k < 7; ++k) {
            if (VeilUnit(v.seed ^ slot, k * 5) > glitch) continue;
            const int y = static_cast<int>(VeilUnit(v.seed ^ slot, k * 5 + 1) * H), h = 2 + static_cast<int>(VeilUnit(v.seed ^ slot, k * 5 + 2) * 24);
            const int x = static_cast<int>((VeilUnit(v.seed ^ slot, k * 5 + 3) - 0.5f) * 40.0f);
            Rect(x, y, W, h, VeilColor(k % 2 ? 0x30E0E0 : 0xE8F0F0, 0.12f + 0.25f * VeilUnit(v.seed ^ slot, k * 5 + 4)));
        }
    }
    if (red > 0.0f) Rect(0, 0, W, H, VeilColor(0x900000, red));
    if (dark > 0.0f) Rect(0, 0, W, H, VeilColor(0x000000, dark));
    if (white > 0.0f) Rect(0, 0, W, H, VeilColor(0xE8F4FF, white));
    InterlockedIncrement(&veilFrames);
}

// The power-ups' vignette (runtime_coop_buffs.inc VignetteTick): a glow along the screen's edges in
// each running power-up's colour, smooth (each edge a trapezoid, opaque at the edge, clear inside),
// one layer per power-up, a little deeper each, breathing gently.
struct Vignette { uint32_t rgb[8]; float alpha[8]; int count; };
SRWLOCK vignetteLock = SRWLOCK_INIT;
Vignette vignetteShared{}, vignetteView{};
volatile LONG vignetteFrames = 0;
void SetVignette(const uint32_t* rgb, const float* alpha, int count) {
    AcquireSRWLockExclusive(&vignetteLock);
    vignetteShared.count = count < 0 ? 0 : count > 8 ? 8 : count;
    for (int i = 0; i < vignetteShared.count; ++i) { vignetteShared.rgb[i] = rgb[i] & 0xFFFFFF; vignetteShared.alpha[i] = alpha[i]; }
    ReleaseSRWLockExclusive(&vignetteLock);
}
bool TakeVignette() {
    AcquireSRWLockShared(&vignetteLock);
    vignetteView = vignetteShared;
    ReleaseSRWLockShared(&vignetteLock);
    return vignetteView.count > 0;
}
void DrawVignette(int W, int H) {
    const float breathe = 0.85f + 0.15f * std::sin(static_cast<float>(GetTickCount() % 100000) * 0.0035f);
    const float w = static_cast<float>(W), h = static_cast<float>(H);
    for (int i = 0; i < vignetteView.count; ++i) {
        const float a = vignetteView.alpha[i] * breathe;
        if (a <= 0.0f) continue;
        const float d = static_cast<float>(std::min(W, H)) * (0.14f + 0.05f * static_cast<float>(i));
        const uint32_t edge = VeilColor(vignetteView.rgb[i], a), clear = VeilColor(vignetteView.rgb[i], 0.0f);
        auto band = [&](float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3) {
            // x0/y0, x1/y1 on the screen's edge; x2/y2, x3/y3 inside (x3 next to x0)
            const float ax[3] = {x0, x1, x2}, ay[3] = {y0, y1, y2};
            const uint32_t ac[3] = {edge, edge, clear};
            TriColors(ax, ay, ac);
            const float bx[3] = {x0, x2, x3}, by[3] = {y0, y2, y3};
            const uint32_t bc[3] = {edge, clear, clear};
            TriColors(bx, by, bc);
        };
        band(0, 0, w, 0, w - d, d, d, d);          // top
        band(w, h, 0, h, d, h - d, w - d, h - d);  // bottom
        band(0, h, 0, 0, d, d, d, h - d);          // left
        band(w, 0, w, h, w - d, h - d, w - d, d);  // right
    }
    InterlockedIncrement(&vignetteFrames);
}

// An arrow, tip at (x, y), one rect per pixel row, outlined so it shows on any background.
constexpr uint32_t kPointerFill = 0xFFE8FDFF, kPointerEdge = 0xE0000000;
void DrawPointer(int x, int y) {
    const int h = font.px > 12 ? font.px : 12, u = h / 12 < 1 ? 1 : h / 12;
    for (int pass = 0; pass < 2; ++pass) {
        const int grow = pass == 0 ? u : 0;
        const uint32_t color = pass == 0 ? kPointerEdge : kPointerFill;
        for (int r = 0; r < h; ++r) {
            const int w = r < h * 3 / 4 ? r * 2 / 3 + 1 : (h - r) * 2;
            Rect(x - grow, y + r - (r == 0 ? grow : 0), w + 2 * grow, 1 + (r == h - 1 ? grow : 0), color);
        }
    }
}

// The survival status line (runtime_coop_hud.inc): small at the top centre, a
// thin shadow instead of a panel, an event line under it. The glyphs are the
// panel's, drawn smaller with linear filtering.
struct Hud { char line[96]; char flash[96]; int scalePercent; int topPermille; uint32_t textColor, flashColor; };
SRWLOCK hudLock = SRWLOCK_INIT;
Hud hudShared{}, hudView{};
volatile LONG hudVisible = 0, hudFrames = 0, hudShows = 0;
void SetHud(const Hud& h) {
    AcquireSRWLockExclusive(&hudLock);
    hudShared = h;
    ReleaseSRWLockExclusive(&hudLock);
    if (!InterlockedExchange(&hudVisible, h.line[0] ? 1 : 0) && h.line[0]) InterlockedIncrement(&hudShows);
}
void HideHud() { InterlockedExchange(&hudVisible, 0); }
bool TakeHud() {
    if (!InterlockedCompareExchange(&hudVisible, 0, 0)) return false;
    AcquireSRWLockShared(&hudLock);
    hudView = hudShared;
    ReleaseSRWLockShared(&hudLock);
    return hudView.line[0] != 0;
}
void TextAt(float x, float y, const char* text, uint32_t color, float s) {
    const float tw = static_cast<float>(font.texW), th = static_cast<float>(font.texH);
    for (; *text; ++text) {
        unsigned char c = static_cast<unsigned char>(*text);
        if (c < 32 || c > 126) c = '?';
        const int i = c - 32;
        if (c != ' ') {
            const int cx = (i % font.cols) * font.cellW, cy = (i / font.cols) * font.cellH;
            const float x0 = x - font.pad * s, y0 = y - s;
            Quad(x0, y0, x0 + font.cellW * s, y0 + font.cellH * s, color, cx / tw, cy / th, (cx + font.cellW) / tw, (cy + font.cellH) / th);
        }
        x += font.metrics.advance[i] * s;
    }
}
constexpr uint32_t kHudShadow = 0x99000000, kHudText = 0xF0D6F7FF, kHudFlash = 0xE8A8F4FF;
void DrawHud(int W, int H) {
    const float s = hudView.scalePercent / 100.0f, sf = s * 0.85f;
    const float o = s < 1.0f ? 1.0f : s;
    const float y = static_cast<float>(H) * static_cast<float>(hudView.topPermille) / 1000.0f;
    const float w = static_cast<float>(TextWidth(hudView.line)) * s;
    const float x = (static_cast<float>(W) - w) / 2.0f;
    TextAt(x + o, y + o, hudView.line, kHudShadow, s);
    TextAt(x, y, hudView.line, hudView.textColor ? hudView.textColor : kHudText, s);
    if (hudView.flash[0]) {
        const float fw = static_cast<float>(TextWidth(hudView.flash)) * sf, fx = (static_cast<float>(W) - fw) / 2.0f;
        const float fy = y + static_cast<float>(font.metrics.lineHeight) * s * 1.05f;
        TextAt(fx + o, fy + o, hudView.flash, kHudShadow, sf);
        TextAt(fx, fy, hudView.flash, hudView.flashColor ? hudView.flashColor : kHudFlash, sf);
    }
    InterlockedIncrement(&hudFrames);
}

// The gadget menu (runtime_coop_gadgets.inc, held A on a controller): the d-pad's shape right of
// the middle, as the game's weapon hologram stands by Isaac: up the turret, left the stasis mine,
// right the heal field, each with its state; one that can be used now framed in the hologram's
// cyan, one that cannot in grey, the one just pressed filled.
SRWLOCK gadgetMenuLock = SRWLOCK_INIT;
coop_gadgets::Menu gadgetMenuShared{}, gadgetMenuView{};
volatile LONG gadgetMenuVisible = 0, gadgetMenuFrames = 0, gadgetMenuAt = 0;
void SetGadgetMenu(const coop_gadgets::Menu& m) {
    AcquireSRWLockExclusive(&gadgetMenuLock);
    gadgetMenuShared = m;
    ReleaseSRWLockExclusive(&gadgetMenuLock);
    InterlockedExchange(&gadgetMenuAt, static_cast<LONG>(GetTickCount()));
    InterlockedExchange(&gadgetMenuVisible, 1);
}
void HideGadgetMenu() { InterlockedExchange(&gadgetMenuVisible, 0); }
bool TakeGadgetMenu() {
    if (!InterlockedCompareExchange(&gadgetMenuVisible, 0, 0)) return false;
    // not told again within 0.3 s (the gadgets' tick stopped: a menu, a load): gone
    if (GetTickCount() - static_cast<DWORD>(InterlockedCompareExchange(&gadgetMenuAt, 0, 0)) > 300) { InterlockedExchange(&gadgetMenuVisible, 0); return false; }
    AcquireSRWLockShared(&gadgetMenuLock);
    gadgetMenuView = gadgetMenuShared;
    ReleaseSRWLockShared(&gadgetMenuLock);
    return true;
}
constexpr uint32_t kGadgetPanel = 0xB00A1A24, kGadgetLive = 0xFF5FD3FF, kGadgetDim = 0xFF55606A, kGadgetFill = 0xC02E8FB0, kGadgetName = 0xFFE8FBFF;
void DrawGadgetMenu(int W, int H) {
    const int px = font.px, lh = font.metrics.lineHeight, t = px / 12 < 2 ? 2 : px / 12;
    int bw = px * 7;
    for (const auto& sl : gadgetMenuView.slot) {
        const int need = (TextWidth(sl.name) > TextWidth(sl.state) ? TextWidth(sl.name) : TextWidth(sl.state)) + px;
        if (need > bw) bw = need;
    }
    const int bh = lh * 2 + px / 2;
    const int cx = W * 68 / 100, cy = H * 55 / 100, arm = px * 3 / 4;
    // the d-pad between the slots
    Rect(cx - arm / 3, cy - arm, arm * 2 / 3, arm * 2, kGadgetDim);
    Rect(cx - arm, cy - arm / 3, arm * 2, arm * 2 / 3, kGadgetDim);
    const int gap = arm + px / 2;
    const int xs[3] = {cx - bw / 2, cx - gap - bw, cx + gap};
    const int ys[3] = {cy - gap - bh, cy - bh / 2, cy - bh / 2};
    for (int i = 0; i < 3; ++i) {
        const coop_gadgets::MenuSlot& sl = gadgetMenuView.slot[i];
        if (!sl.name[0]) continue;
        const int x = xs[i], y = ys[i];
        const uint32_t frame = sl.usable ? kGadgetLive : kGadgetDim;
        Rect(x, y, bw, bh, sl.picked ? kGadgetFill : kGadgetPanel);
        Rect(x, y, bw, t, frame);
        Rect(x, y + bh - t, bw, t, frame);
        Rect(x, y, t, bh, frame);
        Rect(x + bw - t, y, t, bh, frame);
        Text(x + (bw - TextWidth(sl.name)) / 2, y + px / 4, sl.name, sl.usable ? kGadgetName : kGadgetDim);
        Text(x + (bw - TextWidth(sl.state)) / 2, y + px / 4 + lh, sl.state, frame);
    }
    // which way is which on the d-pad
    const int nub = arm / 3 > 2 ? arm / 3 : 2;
    Rect(cx - nub / 2, cy - arm + 1, nub, nub, kGadgetLive);
    Rect(cx - arm + 1, cy - nub / 2, nub, nub, kGadgetLive);
    Rect(cx + arm - nub - 1, cy - nub / 2, nub, nub, kGadgetLive);
    InterlockedIncrement(&gadgetMenuFrames);
}

// The voice packs' subtitles (runtime_coop_voices.inc): up to three rows at the
// bottom centre, the speaker's pack name in its colour, the line in white.
struct SubtitleRow { char who[24]; char text[100]; uint32_t color; DWORD until; };
struct Subtitles { int count; SubtitleRow rows[3]; };
SRWLOCK subtitleLock = SRWLOCK_INIT;
Subtitles subtitleShared{}, subtitleView{};
volatile LONG subtitlesVisible = 0, subtitleFrames = 0;
void SetSubtitles(const Subtitles& s) {
    AcquireSRWLockExclusive(&subtitleLock);
    subtitleShared = s;
    ReleaseSRWLockExclusive(&subtitleLock);
    InterlockedExchange(&subtitlesVisible, s.count > 0 ? 1 : 0);
}
void HideSubtitles() { InterlockedExchange(&subtitlesVisible, 0); }
bool TakeSubtitles() {
    if (!InterlockedCompareExchange(&subtitlesVisible, 0, 0)) return false;
    AcquireSRWLockShared(&subtitleLock);
    subtitleView = subtitleShared;
    ReleaseSRWLockShared(&subtitleLock);
    const DWORD now = GetTickCount();
    int live = 0;
    for (int i = 0; i < subtitleView.count; ++i)
        if (static_cast<LONG>(subtitleView.rows[i].until - now) > 0) subtitleView.rows[live++] = subtitleView.rows[i];
    subtitleView.count = live;
    return live > 0;
}
void DrawSubtitles(int W, int H) {
    const float s = static_cast<float>(H) / 1080.0f * 0.75f < 0.45f ? 0.45f : static_cast<float>(H) / 1080.0f * 0.75f;
    const float lh = static_cast<float>(font.metrics.lineHeight) * s * 1.15f, o = s < 1.0f ? 1.0f : s;
    float y = static_cast<float>(H) * 0.86f - lh * static_cast<float>(subtitleView.count);
    for (int i = 0; i < subtitleView.count; ++i, y += lh) {
        const SubtitleRow& r = subtitleView.rows[i];
        char who[32];
        std::snprintf(who, sizeof(who), "%s: ", r.who);
        const float ww = static_cast<float>(TextWidth(who)) * s, tw = static_cast<float>(TextWidth(r.text)) * s;
        const float x = (static_cast<float>(W) - ww - tw) / 2.0f;
        TextAt(x + o, y + o, who, kHudShadow, s);
        TextAt(x, y, who, r.color, s);
        TextAt(x + ww + o, y + o, r.text, kHudShadow, s);
        TextAt(x + ww, y, r.text, 0xF0FFFFFFu, s);
    }
    InterlockedIncrement(&subtitleFrames);
}

// Waypoints on the screen for the zone and the Mercenaries capsules
// (runtime_coop_marks.inc hands them over). The camera is the one
// UIMPObjectiveIndicator::CheckObjOnScreen (0x01095A90) projects with: the
// camera-to-world matrix CameraManager::GetActiveCameraToWorldMatrix (0x00792970)
// returns for player 0 (CameraManager [0x0202131C]: blenders +0x10, 0x2A0 each,
// matrix +0x50; viewports +0x164, their player ids +0x168), and the field of view
// (horizontal, radians) and aspect of that viewport's RenderContext (+0x14 per
// viewport; RC_SetPerspective 0x00792110 writes +0x14C and +0x150).
struct Mark { float pos[3]; uint32_t color; uint8_t kind; char text[24]; float radius; char sub[16]; bool pulse; };   // radius, sub, pulse: kMarkSpawnZone
// kMarkName: a partner's or a bot's name over its head where the game's own plate is
// not available (the campaign, the arenas): text only, only while on the screen.
// kMarkDebugEnemy: the debug menu's "show all enemies", only while on the screen.
// kMarkHeart: a human a necro player hears (the heartbeat radar), through walls.
// kMarkBuff: a power-up drop (runtime_coop_buffs.inc), a glowing beacon a person tall standing on the spot.
// kMarkSpawnZone (0.1.3.415): a More Enemies point, a ring on the floor at its radius (runtime_coop_spawnedit.inc).
enum : uint8_t { kMarkZone = 0, kMarkCapsule = 1, kMarkGolden = 2, kMarkName = 3, kMarkEnemy = 4, kMarkDebugEnemy = 5, kMarkHeart = 6, kMarkBuff = 7, kMarkSpawnZone = 8 };
struct Marks { int count; int scalePercent; bool selfValid; float self[3]; DWORD enemyScanAt; Mark m[80]; };
SRWLOCK marksLock = SRWLOCK_INIT;
Marks marksShared{}, marksView{};
volatile LONG marksVisible = 0, marksShows = 0, marksFrames = 0, marksNoCamera = 0, marksOnScreen = 0, marksAtEdge = 0, marksDrawThread = 0;
volatile LONG marksFovMilli = 0, marksAspectMilli = 0, marksHearts = 0;
std::atomic<float> heartRange{40.0f};   // [Necro] RadarRange
void SetMarks(const Marks& m) {
    AcquireSRWLockExclusive(&marksLock);
    marksShared = m;
    ReleaseSRWLockExclusive(&marksLock);
    if (!InterlockedExchange(&marksVisible, m.count > 0 ? 1 : 0) && m.count > 0) InterlockedIncrement(&marksShows);
}
void HideMarks() { InterlockedExchange(&marksVisible, 0); }
bool TakeMarks() {
    if (!InterlockedCompareExchange(&marksVisible, 0, 0)) return false;
    AcquireSRWLockShared(&marksLock);
    marksView = marksShared;
    ReleaseSRWLockShared(&marksLock);
    return marksView.count > 0;
}
constexpr uint32_t kCameraManagerRva = 0x1C2131C, kCmBlenders = 0x10, kCmContexts = 0x14, kCmViewports = 0x164, kCmPlayerIds = 0x168, kBlenderSize = 0x2A0,
                   kBlenderCamera = 0x50, kContextFov = 0x14C;
bool cameraLogged = false;
bool CameraNow(coop_marks::Camera& c, int W, int H) {
    uint32_t cm = 0, count = 0, blenders = 0, context = 0;
    if (!Read(base + kCameraManagerRva, &cm, 4) || !cm || !Read(cm + kCmViewports, &count, 4) || !count || count > 4) return false;
    uint32_t index = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t player = 1;
        if (Read(cm + kCmPlayerIds + i * 4, &player, 4) && player == 0) { index = i; break; }
    }
    float m[16]{}, fa[2]{};
    if (!Read(cm + kCmBlenders, &blenders, 4) || !blenders || !Read(blenders + index * kBlenderSize + kBlenderCamera, m, sizeof(m))) return false;
    if (!Read(cm + kCmContexts + index * 4, &context, 4) || !context || !Read(context + kContextFov, fa, sizeof(fa))) return false;
    if (!(fa[0] > 0.2f && fa[0] < 3.0f) || !(fa[1] > 0.3f && fa[1] < 5.0f)) return false;
    for (int r = 0; r < 3; ++r) {
        for (int k = 0; k < 3; ++k) c.axis[r][k] = m[r * 4 + k];
        c.pos[r] = m[12 + r];
    }
    for (float v : m) if (!std::isfinite(v)) return false;
    c.tanX = std::tan(fa[0] * 0.5f);
    c.tanY = c.tanX / fa[1];
    InterlockedExchange(&marksFovMilli, static_cast<LONG>(fa[0] * 1000.0f));
    InterlockedExchange(&marksAspectMilli, static_cast<LONG>(fa[1] * 1000.0f));
    if (!cameraLogged) {
        cameraLogged = true;
        Line("marks camera: viewport %u of %u, RenderContext %08X, fov %.3f rad (%.1f deg horizontal), aspect %.3f, target %dx%d (%.3f), camera at (%.1f %.1f %.1f)",
             index, count, context, fa[0], fa[0] * 57.29578f, fa[1], W, H, H ? static_cast<float>(W) / static_cast<float>(H) : 0.0f, m[12], m[13], m[14]);
    }
    return true;
}
uint32_t Alpha(uint32_t c, float f) { return (static_cast<uint32_t>(static_cast<float>(c >> 24) * f) << 24) | (c & 0x00FFFFFFu); }
// Marker script over Isaac (runtime_coop_buffs.inc MarkerSkinTick, [Buffs] MarkerSkin, 26.11.):
// while a power-up runs, glyphs crawl along every bone of his skeleton on this screen, two lanes a
// bone, in the power-up's colour; they drift along the bone and change as they go.
struct MarkerSkin { int count; float seg[96][6]; uint32_t colors[8]; int colorCount; };   // several power-ups: each glyph one of their colours
SRWLOCK markerSkinLock = SRWLOCK_INIT;
MarkerSkin markerSkinShared{}, markerSkinView{};
volatile LONG markerSkinAt = 0, markerSkinFrames = 0;
void SetMarkerSkin(const MarkerSkin& m) {
    AcquireSRWLockExclusive(&markerSkinLock);
    markerSkinShared = m;
    ReleaseSRWLockExclusive(&markerSkinLock);
    InterlockedExchange(&markerSkinAt, static_cast<LONG>(GetTickCount()));
}
bool TakeMarkerSkin() {
    const DWORD at = static_cast<DWORD>(InterlockedCompareExchange(&markerSkinAt, 0, 0));
    if (!at || GetTickCount() - at > 200) return false;   // not told lately: the power-up is over
    AcquireSRWLockShared(&markerSkinLock);
    markerSkinView = markerSkinShared;
    ReleaseSRWLockShared(&markerSkinLock);
    return markerSkinView.count > 0;
}
void DrawMarkerSkin(int W, int H) {
    coop_marks::Camera cam{};
    if (!CameraNow(cam, W, H) || !(cam.tanX > 0.0f) || !(cam.tanY > 0.0f)) return;
    static const char kGlyphs[] = "/\\|<>^#=+%KXVYZNMWA";
    const DWORD now = GetTickCount();
    const float hw = W * 0.5f, hh = H * 0.5f;
    for (int i = 0; i < markerSkinView.count; ++i) {
        const float* sg = markerSkinView.seg[i];
        float ax, ay, az, bx, by, bz;
        coop_marks::ToView(cam, sg, ax, ay, az);
        coop_marks::ToView(cam, sg + 3, bx, by, bz);
        if (az < 0.2f || bz < 0.2f) continue;
        const float x0 = hw * (1.0f - ax / az / cam.tanX), y0 = hh * (1.0f - ay / az / cam.tanY);
        const float x1 = hw * (1.0f - bx / bz / cam.tanX), y1 = hh * (1.0f - by / bz / cam.tanY);
        const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
        const float z = (az + bz) * 0.5f;
        const float metre = hh / cam.tanY / z;                 // pixels per metre at this depth
        const float scale = std::max(0.15f, std::min(2.0f, metre * 0.08f / static_cast<float>(font.cellH > 0 ? font.cellH : 16)));   // about 8 cm a glyph
        const float step = std::max(4.0f, static_cast<float>(font.cellW) * scale * 0.7f);
        if (len < 2.0f || len > static_cast<float>(W)) continue;
        const float ux = dx / len, uy = dy / len, px = -uy, py = ux;
        const float lane = metre * 0.045f;
        const float drift = static_cast<float>(now % 100000u) / 1000.0f * step * 1.6f;   // 1.6 glyphs a second
        const int n = static_cast<int>(len / step) + 1;
        for (int side = -1; side <= 1; side += 2) {
            for (int k = 0; k < n; ++k) {
                const float along = std::fmod(k * step + drift + (side > 0 ? step * 0.5f : 0.0f), len + step);
                if (along > len) continue;
                const uint32_t cell = static_cast<uint32_t>((k * step + drift) / step);
                const uint32_t h = (cell * 2654435761u) ^ (static_cast<uint32_t>(i) * 40503u) ^ static_cast<uint32_t>(side + 2) ^ (now / 180u * 97u);
                const char g[2] = {kGlyphs[(h >> 7) % (sizeof(kGlyphs) - 1)], 0};
                const uint32_t alpha = 0x60u + ((h >> 13) & 0x7Fu);
                const int nc = markerSkinView.colorCount > 0 ? markerSkinView.colorCount : 1;
                const uint32_t tint = markerSkinView.colorCount > 0 ? markerSkinView.colors[(h >> 19) % static_cast<uint32_t>(nc)] : 0xFF5FD3FFu;
                const uint32_t color = (alpha << 24) | (tint & 0x00FFFFFFu);
                TextAt(x0 + ux * along + px * lane * static_cast<float>(side), y0 + uy * along + py * lane * static_cast<float>(side), g, color, scale);
            }
        }
    }
    InterlockedIncrement(&markerSkinFrames);
}
void Diamond(float x, float y, float r, uint32_t c) {
    Tri(x, y - r, x + r, y, x, y + r, c);
    Tri(x, y - r, x, y + r, x - r, y, c);
}
void Hourglass(float x, float y, float r, uint32_t c) {
    const float a = r * 0.72f;
    Tri(x - a, y - r, x + a, y - r, x, y, c);
    Tri(x, y, x + a, y + r, x - a, y + r, c);
}
void Arrow(float x, float y, float dx, float dy, float r, float grow, uint32_t c) {
    const float tip = r * 2.35f + grow, back = r * 1.45f - grow * 0.5f, half = r * 0.7f + grow;
    const float bx = x + dx * back, by = y + dy * back;
    Tri(x + dx * tip, y + dy * tip, bx - dy * half, by + dx * half, bx + dy * half, by - dx * half, c);
}
void Heart(float x, float y, float s, uint32_t c) {
    Diamond(x - s * 0.5f, y - s * 0.3f, s * 0.62f, c);
    Diamond(x + s * 0.5f, y - s * 0.3f, s * 0.62f, c);
    Tri(x - s * 1.08f, y - s * 0.12f, x + s * 1.08f, y - s * 0.12f, x, y + s * 1.15f, c);
}
// A double beat (lub dub) once a period; the period shrinks as the human comes closer.
float HeartBeat(float distance) {
    const DWORD period = static_cast<DWORD>(500.0f + 25.0f * std::min(distance, 60.0f));
    const float phase = static_cast<float>(GetTickCount() % period) / static_cast<float>(period);
    const auto pulse = [](float t, float at, float width) { const float d = (t - at) / width; return d < 0.0f || d > 1.0f ? 0.0f : 1.0f - d; };
    return std::max(pulse(phase, 0.0f, 0.14f), 0.7f * pulse(phase, 0.2f, 0.14f));
}
constexpr uint32_t kMarkEdge = 0xC8000000, kMarkShadow = 0xB0000000;
// A line `width` pixels wide.
void Segment(float x0, float y0, float x1, float y1, float width, uint32_t c) {
    float dx = x1 - x0, dy = y1 - y0;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (!(length > 0.01f)) return;
    const float k = width * 0.5f / length;
    const float px = -dy * k, py = dx * k;
    Tri(x0 + px, y0 + py, x1 + px, y1 + py, x1 - px, y1 - py, c);
    Tri(x0 + px, y0 + py, x1 - px, y1 - py, x0 - px, y0 - py, c);
}
void Band(float x0, float y0, float x1, float y1, uint32_t c) {
    Tri(x0, y0, x1, y0, x1, y1, c);
    Tri(x0, y0, x1, y1, x0, y1, c);
}
// A power-up beacon: a glowing pillar from the drop's spot to a person's height (1.9 m),
// projected like the world, so it is as tall as a man standing there and shrinks with the
// distance. Glow, a pulsing core, sparks rising along it, a diamond on top, a glow on the
// floor, the buff's name and distance above, all in the buff's colour (survival_buffs::Color).
// Off the screen: an arrow at the edge.
constexpr float kBeaconHeight = 1.9f;
constexpr float kModelMinPx = 60.0f;   // smaller than this on the screen: the pillar
volatile LONG marksModels = 0, marksModelFaults = 0;
// The Marker model: its triangles in the painter's order, a colour per corner. Render thread
// only (the buffers are its own). False when it could not be drawn (behind the camera, too near).
coop_marker_model::Scratch* modelScratch = nullptr;
coop_marker_model::ScreenTri* modelTris = nullptr;
bool DrawMarkerModel(const coop_marks::Camera& cam, const Mark& m, float w, float h, float alpha, DWORD now) {
    if (!modelScratch) {
        modelScratch = new (std::nothrow) coop_marker_model::Scratch;
        modelTris = new (std::nothrow) coop_marker_model::ScreenTri[coop_marker_model::kMaxTriangles];
        if (!modelScratch || !modelTris) { InterlockedIncrement(&marksModelFaults); return false; }
    }
    const int n = coop_marker_model::Build(cam, m.pos, kBeaconHeight, coop_marker_model::Angle(now, m.pos), m.color, alpha * 0.95f, w, h, *modelScratch,
                                           modelTris, coop_marker_model::kMaxTriangles);
    for (int i = 0; i < n; ++i) TriColors(modelTris[i].x, modelTris[i].y, modelTris[i].color);
    return n > 0;
}
volatile LONG marksBeacons = 0;
void DrawBeacon(const coop_marks::Camera& cam, const Mark& m, int W, int H, float r, float ts, float lh, float margin) {
    const float w = static_cast<float>(W), h = static_cast<float>(H), hw = w * 0.5f, hh = h * 0.5f;
    const float top[3] = {m.pos[0], m.pos[1] + kBeaconHeight, m.pos[2]};
    float fx = 0, fy = 0, fz = 0, tx = 0, ty = 0, tz = 0;
    coop_marks::ToView(cam, m.pos, fx, fy, fz);
    coop_marks::ToView(cam, top, tx, ty, tz);
    float distance = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (marksView.selfValid) {
        const float dx = m.pos[0] - marksView.self[0], dy = m.pos[1] - marksView.self[1], dz = m.pos[2] - marksView.self[2];
        distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    const float fade = distance > 40.0f ? std::max(0.35f, 1.0f - (distance - 40.0f) / 60.0f) : 1.0f;
    const float o = std::max(1.5f, r * 0.18f);
    // behind the camera, too close, or off the screen: the arrow, as for a capsule
    const float mid[3] = {m.pos[0], m.pos[1] + kBeaconHeight * 0.5f, m.pos[2]};
    const coop_marks::Placed at = coop_marks::Place(cam, mid, w, h, margin);
    if (fz < 0.4f || tz < 0.4f || !at.onScreen) {
        if (!at.onScreen) {
            Arrow(at.x, at.y, at.dirX, at.dirY, r, o, Alpha(kMarkEdge, fade));
            Arrow(at.x, at.y, at.dirX, at.dirY, r, 0.0f, Alpha(m.color, fade));
        }
        return;
    }
    const float x = hw * (1.0f - fx / fz / cam.tanX);
    const float footY = hh * (1.0f - fy / fz / cam.tanY), headY = hh * (1.0f - ty / tz / cam.tanY);
    const float height = footY - headY;
    if (!(height > 2.0f) || height > h * 3.0f) return;
    InterlockedIncrement(&marksBeacons);
    const float half = std::max(1.5f, height * 0.055f);
    const DWORD now = GetTickCount();
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(now % 1200u) / 1200.0f * 6.2831853f);
    // out of the crosshair's way: dimmer when it stands right in the middle
    float a = fade;
    if (std::fabs(x - hw) < half * 4.0f && headY < hh && footY > hh) a *= 0.6f;
    // a beam of light: brightest at the floor, fading toward the top, in kSegments slices
    constexpr int kSegments = 8;
    const auto beam = [&](float width, uint32_t color, float alpha) {
        for (int k = 0; k < kSegments; ++k) {
            const float y1 = footY - height * static_cast<float>(k) / kSegments, y0 = footY - height * static_cast<float>(k + 1) / kSegments;
            const float f = 1.0f - 0.75f * (static_cast<float>(k) + 0.5f) / kSegments;
            Band(x - width, y0, x + width, y1, Alpha(color, alpha * f));
        }
    };
    // the floor: a glowing disc (a flat diamond, twice)
    const auto disc = [&](float rx, float ry, uint32_t color) {
        Tri(x - rx, footY, x, footY - ry, x + rx, footY, color);
        Tri(x - rx, footY, x + rx, footY, x, footY + ry, color);
    };
    disc(half * 7.0f, half * 1.6f, Alpha(m.color, a * 0.22f));
    disc(half * 4.0f, half * 0.9f, Alpha(m.color, a * 0.40f));
    // Near enough: the Marker itself (coop_marker_model.h), turning slowly in a faint column of
    // its light. Far off, or when it cannot be drawn: the pillar, which reads better small.
    const bool model = height >= kModelMinPx && DrawMarkerModel(cam, m, w, h, a, now);
    // the glow, wide and faint to narrow and strong
    static const float kGlowWidth[4] = {4.5f, 3.2f, 2.2f, 1.5f}, kGlowAlpha[4] = {0.05f, 0.08f, 0.12f, 0.18f};
    if (model) {
        InterlockedIncrement(&marksModels);
    } else {
        for (int g = 0; g < 4; ++g) beam(half * kGlowWidth[g], m.color, a * kGlowAlpha[g] * (0.8f + 0.4f * pulse));
        // the core and its white heart
        beam(half, m.color, a * (0.75f + 0.2f * pulse));
        beam(half * 0.35f, 0xFFFFFFFFu, a * (0.55f + 0.35f * pulse));
    }
    // sparks rising along it
    for (int k = 0; k < 3; ++k) {
        const float t = static_cast<float>((now + static_cast<DWORD>(k) * 600u) % 1800u) / 1800.0f;
        const float sy = footY - height * t, sx = x + half * 2.6f * std::sin(t * 9.0f + static_cast<float>(k) * 2.1f);
        Diamond(sx, sy, std::max(1.5f, half * 0.7f), Alpha(0xFFFFFFFFu, a * (1.0f - t)));
    }
    // the cap: a diamond in the buff's colour over the beam (the Marker's horns stand there instead)
    const float cap = half * 2.4f, capY = headY - cap * 1.1f;
    if (!model) {
        Diamond(x, capY, cap + o, Alpha(kMarkEdge, a));
        Diamond(x, capY, cap, Alpha(m.color, a));
        Diamond(x, capY, cap * 0.45f, Alpha(0xFFFFFFFFu, a * (0.5f + 0.5f * pulse)));
    }
    // the name and the distance
    const float ns = ts * 1.1f;
    char dist[16] = "";
    if (marksView.selfValid) std::snprintf(dist, sizeof(dist), "%.0f M", distance);
    float textY = capY - cap - lh * (dist[0] ? 2.0f : 1.1f);
    for (const char* line : {static_cast<const char*>(m.text), static_cast<const char*>(dist)}) {
        if (!line[0]) continue;
        const float s = line == m.text ? ns : ts * 0.85f, tw = static_cast<float>(TextWidth(line)) * s, lx = x - tw * 0.5f;
        TextAt(lx + 1.0f, textY + 1.0f, line, Alpha(kMarkShadow, a), s);
        TextAt(lx, textY, line, line == m.text ? Alpha(m.color, a) : Alpha(kHudText, a), s);
        textY += lh * 0.95f;
    }
}
// The power-up timers (runtime_coop_buffs.inc, [Buffs] TimerBars): a row per timed buff that
// runs, top right under the corner: its name and the seconds left in its colour over a bar
// that empties; the last 5 s pulse.
struct BuffTimerRow { char name[24]; uint32_t leftMs, totalMs, color; };
struct BuffTimers { int count; DWORD at; BuffTimerRow rows[6]; };
SRWLOCK buffTimerLock = SRWLOCK_INIT;
BuffTimers buffTimerShared{}, buffTimerView{};
volatile LONG buffTimersVisible = 0, buffTimerFrames = 0;
void SetBuffTimers(const BuffTimers& t) {
    AcquireSRWLockExclusive(&buffTimerLock);
    buffTimerShared = t;
    ReleaseSRWLockExclusive(&buffTimerLock);
    InterlockedExchange(&buffTimersVisible, t.count > 0 ? 1 : 0);
}
void HideBuffTimers() { InterlockedExchange(&buffTimersVisible, 0); }
bool TakeBuffTimers() {
    if (!InterlockedCompareExchange(&buffTimersVisible, 0, 0) || LoadingScreenUp()) return false;   // 0.1.3.404
    AcquireSRWLockShared(&buffTimerLock);
    buffTimerView = buffTimerShared;
    ReleaseSRWLockShared(&buffTimerLock);
    // between two game ticks the time still runs; a list nobody refreshed for 2 s is stale
    const DWORD now = GetTickCount(), since = now - buffTimerView.at;
    if (since > 2000) return false;
    int live = 0;
    for (int i = 0; i < buffTimerView.count && i < 6; ++i) {
        BuffTimerRow r = buffTimerView.rows[i];
        if (r.leftMs <= since) continue;
        r.leftMs -= since;
        buffTimerView.rows[live++] = r;
    }
    buffTimerView.count = live;
    return live > 0;
}
void DrawBuffTimers(int W, int H) {
    const float s = std::max(0.45f, static_cast<float>(H) / 1080.0f * 0.62f), lh = static_cast<float>(font.metrics.lineHeight) * s;
    const float right = static_cast<float>(W) * 0.975f, barW = static_cast<float>(W) * 0.17f, barH = std::max(3.0f, static_cast<float>(H) * 0.006f);
    const float ns = s * 0.85f;   // the names a little smaller than the seconds
    const float o = s < 1.0f ? 1.0f : s;
    float y = static_cast<float>(H) * 0.16f;
    const DWORD now = GetTickCount();
    for (int i = 0; i < buffTimerView.count; ++i) {
        const BuffTimerRow& r = buffTimerView.rows[i];
        const float pulse = r.leftMs < 5000 ? 0.55f + 0.45f * std::sin(static_cast<float>(now % 500u) / 500.0f * 6.2831853f) : 1.0f;
        char secs[16];
        std::snprintf(secs, sizeof(secs), "%u", static_cast<unsigned>((r.leftMs + 999u) / 1000u));
        const float sw = static_cast<float>(TextWidth(secs)) * s;
        const float left = right - barW;
        // the name at the bar's left end, the seconds at its right end
        const float nameY = y + lh * (1.0f - 0.85f) * 0.8f;   // on the seconds' baseline
        TextAt(left + o, nameY + o, r.name, kHudShadow, ns);
        TextAt(left, nameY, r.name, Alpha(r.color, pulse), ns);
        // the seconds always show (the bar is wide enough for the longest name next to them)
        TextAt(right - sw + o, y + o, secs, kHudShadow, s);
        TextAt(right - sw, y, secs, Alpha(0xFFFFFFFFu, pulse), s);
        const float by = y + lh * 1.02f, fill = r.totalMs ? barW * std::min(1.0f, static_cast<float>(r.leftMs) / static_cast<float>(r.totalMs)) : 0.0f;
        Band(left - 1.0f, by - 1.0f, right + 1.0f, by + barH + 1.0f, 0xA0000000u);
        Band(left, by, left + fill, by + barH, Alpha(r.color, 0.9f * pulse));
        y = by + barH + lh * 0.45f;
    }
    InterlockedIncrement(&buffTimerFrames);
}
// The power-up notice: right-aligned with the timers, above them (they start at 16% of the
// height), its name in the power-up's colour over one line; it fades out in its last half second.
void DrawCornerNotice(int W, int H) {
    const DWORD now = GetTickCount();
    const LONG left = static_cast<LONG>(cornerView.until - now);
    const float fade = left < 500 ? std::max(0.0f, static_cast<float>(left) / 500.0f) : 1.0f;
    const float s = std::max(0.45f, static_cast<float>(H) / 1080.0f * 0.62f), lh = static_cast<float>(font.metrics.lineHeight) * s;
    const float ts = s * 1.35f, o = s < 1.0f ? 1.0f : s;
    const float right = static_cast<float>(W) * 0.975f;
    const float tw = static_cast<float>(TextWidth(cornerView.title)) * ts, lw = static_cast<float>(TextWidth(cornerView.line)) * s;
    const float y = static_cast<float>(H) * 0.035f, lineY = y + lh * 1.45f;
    const float width = std::max(tw, lw), pad = lh * 0.35f;
    Band(right - width - pad, y - pad, right + pad, lineY + lh + pad, Alpha(0x8C000000u, fade));
    TextAt(right - tw + o, y + o, cornerView.title, Alpha(kHudShadow, fade), ts);
    TextAt(right - tw, y, cornerView.title, Alpha(cornerView.color ? cornerView.color : kBannerTitle, fade), ts);
    TextAt(right - lw + o, lineY + o, cornerView.line, Alpha(kHudShadow, fade), s);
    TextAt(right - lw, lineY, cornerView.line, Alpha(0xFFFFFFFFu, fade), s);
}
// 0.1.3.415: a More Enemies point: a faint disc and a ring on the floor at its radius, a glow
// rising from the middle, its name and kind, distance and state above. A waiting point pulses.
volatile LONG spawnZonesDrawn = 0;
// Set while the Spawn Editor's panel is open: its zones are drawn under the panel (other marks
// keep out of every panel's way).
volatile LONG spawnZonesUnderPanel = 0;
void DrawSpawnZone(const coop_marks::Camera& cam, const Mark& m, int W, int H, float ts, float lh) {
    const float w = static_cast<float>(W), h = static_cast<float>(H);
    const DWORD now = GetTickCount();
    float pulse = 1.0f;
    if (m.pulse) pulse = 0.55f + 0.45f * (0.5f + 0.5f * std::sin(static_cast<float>(now % 100000u) * 0.005f));
    const uint32_t rgb = m.color & 0x00FFFFFFu;
    const auto tint = [&](float a) { return (static_cast<uint32_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f) << 24) | rgb; };
    const float radius = std::max(0.5f, m.radius);
    constexpr int kSegments = 48;
    float sx[kSegments + 1]{}, sy[kSegments + 1]{};
    bool ok[kSegments + 1]{};
    for (int i = 0; i <= kSegments; ++i) {
        const float a = 6.2831853f * static_cast<float>(i % kSegments) / kSegments;
        const float p[3] = {m.pos[0] + radius * std::cos(a), m.pos[1] + 0.05f, m.pos[2] + radius * std::sin(a)};
        ok[i] = coop_marks::Project(cam, p, w, h, sx[i], sy[i]);
    }
    float cx = 0.0f, cy = 0.0f;
    const float floorMid[3] = {m.pos[0], m.pos[1] + 0.05f, m.pos[2]};
    const bool midOk = coop_marks::Project(cam, floorMid, w, h, cx, cy);
    const float line = std::max(1.5f, h * 0.0022f);
    for (int i = 0; i < kSegments; ++i) {
        if (!ok[i] || !ok[i + 1]) continue;
        if (midOk) Tri(cx, cy, sx[i], sy[i], sx[i + 1], sy[i + 1], tint(0.10f * pulse));   // the disc
        Segment(sx[i], sy[i], sx[i + 1], sy[i + 1], line * 2.6f, tint(0.18f * pulse));      // the ring's glow
        Segment(sx[i], sy[i], sx[i + 1], sy[i + 1], line, tint(0.85f * pulse));            // the ring
    }
    // a glow from the floor to 2 m, and the text over it
    const float top[3] = {m.pos[0], m.pos[1] + 2.0f, m.pos[2]};
    float tx = 0.0f, ty = 0.0f;
    if (!midOk || !coop_marks::Project(cam, top, w, h, tx, ty)) return;
    Segment(cx, cy, tx, ty, line * 3.0f, tint(0.20f * pulse));
    Segment(cx, cy, tx, ty, line, tint(0.70f * pulse));
    Diamond(tx, ty, line * 3.0f, tint(0.9f));
    if (tx < -w || tx > 2.0f * w || ty < -h || ty > 2.0f * h) return;
    const float ns = ts;
    float y = ty - lh * 2.2f;
    for (const char* text : {static_cast<const char*>(m.text), static_cast<const char*>(m.sub)}) {
        if (!text[0]) { y += lh; continue; }
        const float width = static_cast<float>(TextWidth(text)) * ns, x = tx - width * 0.5f;
        TextAt(x + 1.0f, y + 1.0f, text, kMarkShadow, ns);
        TextAt(x, y, text, text == m.text ? tint(1.0f) : kHudText, ns);
        y += lh;
    }
    InterlockedIncrement(&spawnZonesDrawn);
}
void DrawMarks(int W, int H, bool zonesOnly = false) {
    coop_marks::Camera cam{};
    if (!CameraNow(cam, W, H)) { InterlockedIncrement(&marksNoCamera); return; }
    InterlockedExchange(&marksDrawThread, static_cast<LONG>(GetCurrentThreadId()));
    const float scale = (marksView.scalePercent < 25 ? 25 : marksView.scalePercent > 400 ? 400 : marksView.scalePercent) / 100.0f;
    const float r = std::max(7.0f, static_cast<float>(H) * 0.011f * scale), ts = 0.6f * scale, lh = static_cast<float>(font.metrics.lineHeight) * ts;
    const float margin = r * 2.6f + lh * 2.0f;
    const bool staleEnemies = GetTickCount() - marksView.enemyScanAt >= 1000;
    for (int i = 0; i < marksView.count && i < static_cast<int>(std::size(marksView.m)); ++i) {
        const Mark& m = marksView.m[i];
        if (zonesOnly && m.kind != kMarkSpawnZone) continue;
        if (m.kind == kMarkDebugEnemy) {
            if (staleEnemies) continue;
            const float p[3] = {m.pos[0], m.pos[1] + 1.0f, m.pos[2]};
            const coop_marks::Placed at = coop_marks::Place(cam, p, static_cast<float>(W), static_cast<float>(H), lh);
            if (!at.onScreen) continue;
            const float small = std::max(3.0f, r * 0.45f), o = std::max(1.0f, small * 0.25f);
            Diamond(at.x, at.y, small + o, kMarkEdge);
            Diamond(at.x, at.y, small, m.color);
            char distance[16] = "";
            if (marksView.selfValid) {
                const float dx = m.pos[0] - marksView.self[0], dy = m.pos[1] - marksView.self[1], dz = m.pos[2] - marksView.self[2];
                std::snprintf(distance, sizeof(distance), "%.0f M", std::sqrt(dx * dx + dy * dy + dz * dz));
            }
            const float ds = ts * 0.85f;
            float ty = at.y + small * 1.4f;
            for (const char* line : {static_cast<const char*>(m.text), static_cast<const char*>(distance)}) {
                if (!line[0]) continue;
                const float tw = static_cast<float>(TextWidth(line)) * ds, tx = at.x - tw * 0.5f;
                TextAt(tx + 1.0f, ty + 1.0f, line, kMarkShadow, ds);
                TextAt(tx, ty, line, line == m.text ? m.color : kHudText, ds);
                ty += lh * 0.85f;
            }
            continue;
        }
        if (m.kind == kMarkBuff) {
            DrawBeacon(cam, m, W, H, r, ts, lh, margin);
            continue;
        }
        if (m.kind == kMarkSpawnZone) {   // 0.1.3.415
            DrawSpawnZone(cam, m, W, H, ts, lh);
            continue;
        }
        if (m.kind == kMarkName) {
            const coop_marks::Placed at = coop_marks::Place(cam, m.pos, static_cast<float>(W), static_cast<float>(H), lh);
            if (!at.onScreen || !m.text[0]) continue;
            // far away it fades, never below a quarter
            float fade = 1.0f;
            if (marksView.selfValid) {
                const float dx = m.pos[0] - marksView.self[0], dy = m.pos[1] - marksView.self[1], dz = m.pos[2] - marksView.self[2];
                const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (d > 40.0f) fade = std::max(0.25f, 1.0f - (d - 40.0f) / 60.0f);
            }
            const float ns = ts * 1.15f, tw = static_cast<float>(TextWidth(m.text)) * ns, tx = at.x - tw * 0.5f, ty = at.y - lh * 1.15f;
            TextAt(tx + 1.0f, ty + 1.0f, m.text, Alpha(kMarkShadow, fade), ns);
            TextAt(tx, ty, m.text, Alpha(m.color, fade), ns);
            continue;
        }
        if (m.kind == kMarkHeart) {
            if (!marksView.selfValid) continue;
            const float hp[3] = {m.pos[0], m.pos[1] + 1.3f, m.pos[2]};
            const float dx = hp[0] - marksView.self[0], dy = hp[1] - marksView.self[1], dz = hp[2] - marksView.self[2];
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float closeness = std::max(0.0f, 1.0f - d / std::max(5.0f, heartRange.load(std::memory_order_relaxed)));
            const float beat = HeartBeat(d), alpha = (0.3f + 0.7f * closeness) * (0.35f + 0.65f * beat);
            const coop_marks::Placed at = coop_marks::Place(cam, hp, static_cast<float>(W), static_cast<float>(H), margin);
            const float size = r * (0.75f + 0.25f * closeness) * (1.0f + 0.35f * beat), o = std::max(1.5f, r * 0.18f);
            if (at.onScreen) {
                Heart(at.x, at.y, size + o, Alpha(kMarkEdge, alpha));
                Heart(at.x, at.y, size, Alpha(m.color, alpha));
            } else {
                Arrow(at.x, at.y, at.dirX, at.dirY, size, o, Alpha(kMarkEdge, alpha));
                Arrow(at.x, at.y, at.dirX, at.dirY, size, 0.0f, Alpha(m.color, alpha));
            }
            InterlockedIncrement(&marksHearts);
            continue;
        }
        const float lift = m.kind == kMarkZone ? 1.2f : 0.6f;
        const float p[3] = {m.pos[0], m.pos[1] + lift, m.pos[2]};
        const coop_marks::Placed at = coop_marks::Place(cam, p, static_cast<float>(W), static_cast<float>(H), margin);
        float fade = 1.0f;
        if (at.onScreen) {
            InterlockedIncrement(&marksOnScreen);
            const float dx = at.x - W * 0.5f, dy = at.y - H * 0.5f, centre = H * 0.07f;
            if (dx * dx + dy * dy < centre * centre) fade = 0.4f;   // out of the crosshair's way
        } else {
            InterlockedIncrement(&marksAtEdge);
        }
        const float big = m.kind == kMarkGolden ? r * 1.2f : r, o = std::max(1.5f, r * 0.18f);
        if (!at.onScreen) {
            Arrow(at.x, at.y, at.dirX, at.dirY, big, o, Alpha(kMarkEdge, fade));
            Arrow(at.x, at.y, at.dirX, at.dirY, big, 0.0f, Alpha(m.color, fade));
        }
        if (m.kind == kMarkZone) {
            Diamond(at.x, at.y, big + o, Alpha(kMarkEdge, fade));
            Diamond(at.x, at.y, big, Alpha(m.color, fade));
            Diamond(at.x, at.y, big * 0.45f, Alpha(kMarkEdge, fade * 0.8f));
        } else if (m.kind == kMarkEnemy) {
            Diamond(at.x, at.y, big * 0.8f + o, Alpha(kMarkEdge, fade));
            Diamond(at.x, at.y, big * 0.8f, Alpha(m.color, fade));
        } else {
            Hourglass(at.x, at.y, big + o, Alpha(kMarkEdge, fade));
            Hourglass(at.x, at.y, big, Alpha(m.color, fade));
        }
        // the distance (and the zone's state) on the side away from the arrow
        char distance[16] = "";
        if (marksView.selfValid) {
            const float dx = m.pos[0] - marksView.self[0], dy = m.pos[1] - marksView.self[1], dz = m.pos[2] - marksView.self[2];
            std::snprintf(distance, sizeof(distance), "%.0f M", std::sqrt(dx * dx + dy * dy + dz * dz));
        }
        const char* lines[2] = {distance, m.text};
        const bool above = !at.onScreen && at.dirY > 0.35f;
        float ty = above ? at.y - big * 1.35f - lh * ((distance[0] ? 1.0f : 0.0f) + (m.text[0] ? 1.0f : 0.0f)) : at.y + big * 1.35f;
        for (const char* line : lines) {
            if (!line[0]) continue;
            const float tw = static_cast<float>(TextWidth(line)) * ts, tx = at.x - tw * 0.5f;
            TextAt(tx + 1.0f, ty + 1.0f, line, Alpha(kMarkShadow, fade), ts);
            TextAt(tx, ty, line, Alpha(line == m.text ? m.color : kHudText, fade), ts);
            ty += lh;
        }
    }
    InterlockedIncrement(&marksFrames);
}

struct CurseIconView {
    int curses[curse_icon_atlas::kCount]{};
    int count = 0;
    DWORD until = 0, ms = 0;
    LONG held = 0;
    uint32_t serial = 0;
};
SRWLOCK curseIconLock = SRWLOCK_INIT;
CurseIconView curseCard{}, curseGallery{}, curseIconView{};
volatile LONG curseStorePreview = 0;
uint32_t curseIconSerial = 0;
bool curseIconPreview = false, curseIconsNow = false;

void ShowCurseIcons(const int* curses, int count, DWORD ms, bool gallery) {
    CurseIconView next{};
    for (int i = 0; i < count && next.count < curse_icon_atlas::kCount; ++i)
        if (survival_curses::Valid(curses[i])) next.curses[next.count++] = curses[i];
    next.until = GetTickCount() + ms;
    next.ms = ms;
    if (!gallery) next.held = HoldForLoading();   // 0.1.3.404
    AcquireSRWLockExclusive(&curseIconLock);
    next.serial = ++curseIconSerial;
    (gallery ? curseGallery : curseCard) = next;
    ReleaseSRWLockExclusive(&curseIconLock);
}

bool TakeCurseIcons(DWORD now) {
    if (InterlockedCompareExchange(&cameraHidden, 0, 0)) return false;
    AcquireSRWLockShared(&curseIconLock);
    curseIconPreview = curseGallery.count && static_cast<LONG>(curseGallery.until - now) > 0;
    curseIconView = curseIconPreview ? curseGallery : curseCard;
    ReleaseSRWLockShared(&curseIconLock);
    if (!curseIconPreview) curseIconView.until = UntilAfterLoading(curseIconView.held, curseIconView.ms, curseIconView.until);
    if (InterlockedCompareExchange(&curseStorePreview, 0, 0)) {
        curseIconPreview = true;
        curseIconView = {};
        curseIconView.count = curse_icon_atlas::kCount;
        curseIconView.serial = UINT32_MAX;
        for (int i = 0; i < curseIconView.count; ++i) curseIconView.curses[i] = i + 1;
        return true;
    }
    return curseIconView.count && static_cast<LONG>(curseIconView.until - now) > 0;
}

void DrawCurseIcons(int w, int h) {
    const int columns = std::min(curseIconView.count, curseIconPreview ? 7 : 4);
    if (!columns) return;
    const int rows = (curseIconView.count + columns - 1) / columns;
    const int cell = std::min(w / (columns + 1), std::max(96, font.px * 6));
    const int icon = std::min(cell - 8, std::max(24, font.px * 2));
    const int rowHeight = icon + font.metrics.lineHeight + 8;
    const int width = columns * cell, left = (w - width) / 2;
    const int y = std::min(h - rows * rowHeight - 12, h * (curseIconPreview ? 72 : 76) / 100);
    Rect(left, y, width, rows * rowHeight, kPanel);
    Rect(left, y, width, 1, kFrame);
    for (int i = 0; i < curseIconView.count; ++i) {
        const int curse = curseIconView.curses[i], index = curse - 1;
        const int startX = index % curse_icon_atlas::kColumns * curse_icon_atlas::kSize;
        const int startY = font.iconsY + index / curse_icon_atlas::kColumns * curse_icon_atlas::kSize;
        const int remaining = curseIconView.count - (i / columns) * columns;
        const int rowColumns = std::min(columns, remaining);
        const float cx = (w - rowColumns * cell) * 0.5f + cell * (i % columns + 0.5f);
        const float top = static_cast<float>(y + 4 + (i / columns) * rowHeight);
        const float half = icon * 0.5f;
        Quad(cx - half, top, cx + half, top + icon, 0xFFFFFFFFu,
             static_cast<float>(startX) / font.texW, static_cast<float>(startY) / font.texH,
             static_cast<float>(startX + curse_icon_atlas::kSize) / font.texW,
             static_cast<float>(startY + curse_icon_atlas::kSize) / font.texH);
        const char* label = survival_curses::Name(curse);
        const float textWidth = static_cast<float>(TextWidth(label));
        const float scale = std::min(1.0f, (cell - 6.0f) / std::max(textWidth, 1.0f));
        TextAt(cx - textWidth * scale * 0.5f, top + icon, label, kText, scale);
    }
    static uint32_t loggedSerial = 0;
    static unsigned logs = 0;
    if (loggedSerial != curseIconView.serial) {
        loggedSerial = curseIconView.serial;
        if (logs++ < 30) gate::Event("curse icons: overlay drew %d icon(s), preview=%d", curseIconView.count, curseIconPreview);
    }
}

void SetStates(void* d, uint32_t w, uint32_t h) {
    static const uint32_t kStates[][2] = {
        {7, 0}, {14, 0}, {15, 0}, {22, 1}, {8, 3}, {9, 2},               // no z, no alpha test, no culling, solid, gouraud
        {27, 1}, {19, 5}, {20, 6}, {171, 1}, {206, 0},                   // src alpha over inv src alpha
        {28, 0}, {29, 0}, {52, 0}, {137, 0}, {136, 1}, {174, 0},         // no fog, specular, stencil, lighting, scissor
        {168, 0xF}, {194, 0}, {195, 0}, {175, 0}, {185, 0}, {152, 0},    // colour writes, linear writes, no depth bias, no clip planes
        {151, 0}, {167, 0}, {156, 0}, {176, 0}, {141, 1}, {180, 0},      // ... and no NVDB depth bounds (adaptive tess X)
    };
    for (const auto& s : kStates) VCall<HRESULT>(d, kDevSetRenderState, s[0], s[1]);
    static const uint32_t kStage0[][2] = {{1, 4}, {2, 2}, {3, 0}, {4, 4}, {5, 2}, {6, 0}, {11, 0}, {24, 0}};   // modulate texture and diffuse
    for (const auto& s : kStage0) VCall<HRESULT>(d, kDevSetTextureStageState, 0ul, s[0], s[1]);
    VCall<HRESULT>(d, kDevSetTextureStageState, 1ul, 1ul, 1ul);   // stage 1 colour off
    VCall<HRESULT>(d, kDevSetTextureStageState, 1ul, 4ul, 1ul);   // stage 1 alpha off
    static const uint32_t kSampler0[][2] = {{1, 3}, {2, 3}, {5, 1}, {6, 1}, {7, 0}, {11, 0}, {8, 0}, {9, 0}};   // clamp, point, no mips, no sRGB
    for (const auto& s : kSampler0) VCall<HRESULT>(d, kDevSetSamplerState, 0ul, s[0], s[1]);
    VCall<HRESULT>(d, kDevSetVertexShader, static_cast<void*>(nullptr));
    VCall<HRESULT>(d, kDevSetPixelShader, static_cast<void*>(nullptr));
    VCall<HRESULT>(d, kDevSetFVF, kFvf);
    VCall<HRESULT>(d, kDevSetTexture, 0ul, font.texture);
    VCall<HRESULT>(d, kDevSetTexture, 1ul, static_cast<void*>(nullptr));
    const Viewport vp{0, 0, w, h, 0.0f, 1.0f};
    VCall<HRESULT>(d, kDevSetViewport, &vp);
}

void* activeBlock = nullptr;
// 17.10.: the debug menu was drawn every frame and never seen; the guess was that the frame
// ended on an offscreen target. It always does (18.10.: every frame, 1920x1080 render target):
// the game copies that target to the screen after EndScene, so drawing into the back buffer
// hid the whole overlay. Off by default; [Shop] OverlayBackBuffer=1 only for experiments.
// Render thread.
void* savedTarget = nullptr;
void* savedDepth = nullptr;
void* lastOffscreen = nullptr;
void* OffscreenBackBuffer(void* d, void* target, SurfaceDesc& desc, HRESULT& described) {
    if (!backBufferFix) return nullptr;
    void* backBuffer = nullptr;
    if (VCall<HRESULT>(d, kDevGetBackBuffer, 0u, 0u, 0u, &backBuffer) != 0 || !backBuffer) return nullptr;
    if (backBuffer == target) { VCall<ULONG>(backBuffer, kRelease); return nullptr; }
    InterlockedIncrement(&offscreenFrames);
    SurfaceDesc bb{};
    const HRESULT bbDescribed = VCall<HRESULT>(backBuffer, kSurfaceGetDesc, &bb);
    if (target != lastOffscreen && InterlockedIncrement(&offscreenNotes) <= 8)
        Line("the frame ends on %p (%ux%u format %u usage %08X) instead of the back buffer %p (%ux%u format %u): the panel goes to the back buffer", target,
             desc.width, desc.height, desc.format, desc.usage, backBuffer, bb.width, bb.height, bb.format);
    lastOffscreen = target;
    if (bbDescribed != 0 || bb.width < 320 || bb.height < 200) { VCall<ULONG>(backBuffer, kRelease); return nullptr; }
    desc = bb;
    described = 0;
    return backBuffer;
}
// Takes the back buffer's reference. No depth surface: ours may be smaller than the back buffer.
void BindBackBuffer(void* d, void* backBuffer) {
    void* target = nullptr;
    void* depth = nullptr;
    if (VCall<HRESULT>(d, kDevGetRenderTarget, 0ul, &target) != 0 || !target) {
        VCall<ULONG>(backBuffer, kRelease);
        InterlockedIncrement(&backBufferFailures);
        return;
    }
    if (VCall<HRESULT>(d, kDevGetDepthStencil, &depth) != 0) depth = nullptr;
    if (VCall<HRESULT>(d, kDevSetRenderTarget, 0ul, backBuffer) != 0) {
        VCall<ULONG>(backBuffer, kRelease);
        VCall<ULONG>(target, kRelease);
        if (depth) VCall<ULONG>(depth, kRelease);
        if (InterlockedIncrement(&backBufferFailures) <= 3) Line("SetRenderTarget(back buffer) failed: drawn where the frame ends");
        return;
    }
    VCall<HRESULT>(d, kDevSetDepthStencil, static_cast<void*>(nullptr));
    VCall<ULONG>(backBuffer, kRelease);   // bound, the device holds it
    savedTarget = target;
    savedDepth = depth;
    InterlockedIncrement(&backBufferDraws);
}
// Before the state block goes back: SetRenderTarget resets the viewport, the block restores it.
void UnbindBackBuffer(void* d) {
    if (!savedTarget) return;
    void* target = savedTarget;
    void* depth = savedDepth;
    savedTarget = nullptr;
    savedDepth = nullptr;
    VCall<HRESULT>(d, kDevSetRenderTarget, 0ul, target);
    VCall<HRESULT>(d, kDevSetDepthStencil, depth);
    VCall<ULONG>(target, kRelease);
    if (depth) VCall<ULONG>(depth, kRelease);
}
void DrawFrame(uint32_t device) {
    void* d = reinterpret_cast<void*>(static_cast<uintptr_t>(device));
    uint32_t global = 0;
    unsigned char lost = 0;
    if (!device || !Read(base + kDeviceGlobalRva, &global, 4) || global != device) { InterlockedIncrement(&deviceMismatch); return; }
    Read(base + kLostFlagRva, &lost, 1);
    const HRESULT cooperative = VCall<HRESULT>(d, kDevTestCooperativeLevel);
    if (lost || cooperative != 0) {
        InterlockedIncrement(&lostSkips);
        if (!wasLost) Line("device lost (TestCooperativeLevel %08X, renderer flag %u): not drawn until it is back", static_cast<unsigned>(cooperative), lost);
        wasLost = true;
        return;
    }
    if (wasLost) {
        wasLost = false;
        InterlockedIncrement(&resets);
        Line("device back after a loss: drawing again (font texture %s)", font.texture ? "kept, managed" : "not built yet");
    }
    if (lastDevice && d != lastDevice) {
        InterlockedIncrement(&deviceChanges);
        Line("the device changed %p -> %p: the font is built again", lastDevice, d);
        ReleaseFont();
    }
    lastDevice = d;
    void* target = nullptr;
    if (VCall<HRESULT>(d, kDevGetRenderTarget, 0ul, &target) != 0 || !target) { InterlockedIncrement(&noTarget); return; }
    SurfaceDesc desc{};
    HRESULT described = VCall<HRESULT>(target, kSurfaceGetDesc, &desc);
    void* backBuffer = OffscreenBackBuffer(d, target, desc, described);   // referenced, or null
    VCall<ULONG>(target, kRelease);
    auto dropBackBuffer = [&] { if (backBuffer) VCall<ULONG>(backBuffer, kRelease); backBuffer = nullptr; };
    if (described != 0 || desc.width < 320 || desc.height < 200 || desc.width > 16384 || desc.height > 16384) {
        dropBackBuffer();
        InterlockedIncrement(&smallTarget);
        return;
    }
    if (!loggedTarget || static_cast<LONG>(desc.width) != targetW || static_cast<LONG>(desc.height) != targetH) {
        uint32_t presentSize[2]{};
        Read(base + kPresentParamsRva, presentSize, 8);
        Line("render target %ux%u format %u, back buffer %ux%u", desc.width, desc.height, desc.format, presentSize[0], presentSize[1]);
        loggedTarget = true;
    }
    InterlockedExchange(&targetW, static_cast<LONG>(desc.width));
    InterlockedExchange(&targetH, static_cast<LONG>(desc.height));
    InterlockedExchange(&targetFormat, static_cast<LONG>(desc.format));
    const LONG serial = InterlockedCompareExchange(&sharedSerial, 0, 0);
    if (serial != viewSerial) {
        AcquireSRWLockShared(&viewLock);
        view = shared;
        ReleaseSRWLockShared(&viewLock);
        viewSerial = serial;
    }
    const int px = coop_shop::GlyphPixels(static_cast<int>(desc.height), scalePercent);
    // [Shop] FontCycleSeconds > 0 alternates the custom file's face with [Shop] Font that often; 0 (the
    // default) leaves the custom face on. Either way a change rebuilds the glyph atlas once.
    const DWORD nowTick = GetTickCount();
    if (customFontFaceName[0] && fontCycleMs && (nowTick - lastFontCycleTime >= fontCycleMs || !lastFontCycleTime)) {
        useCustomFontNow = !useCustomFontNow;
        std::snprintf(fontFaces[0], sizeof(fontFaces[0]), "%s", useCustomFontNow ? customFontFaceName : configuredFace);
        lastFontCycleTime = nowTick;
        Line("font cycle: %s", fontFaces[0]);
        // Force rebuild on next frame
        font.px = 0;
    }
    if (!font.texture || font.px != px || font.device != d) {
        if (!BuildFont(d, px)) {
            dropBackBuffer();
            InterlockedIncrement(&fontFailures);
            const DWORD now = GetTickCount();
            if (now - fontWindowStart > kTroubleWindowMs) { fontWindowStart = now; fontFailuresInWindow = 0; }
            if (++fontFailuresInWindow >= 3) {
                PauseDrawing("three font builds failed within 10 s");
                Line("three font builds failed within 10 s: nothing drawn for 30 s, then the font is built again");
            }
            return;
        }
    }
    void* block = nullptr;
    if (VCall<HRESULT>(d, kDevCreateStateBlock, 1u, &block) != 0 || !block) {   // D3DSBT_ALL
        dropBackBuffer();
        if (InterlockedIncrement(&blockFailures) <= 3) Line("CreateStateBlock(D3DSBT_ALL) failed: nothing drawn (no way to put the game's state back)");
        return;
    }
    activeBlock = block;
    drawDevice = d;
    vertexCount = 0;
    if (backBuffer) {
        void* taken = backBuffer;
        backBuffer = nullptr;
        BindBackBuffer(d, taken);
    }
    SetStates(d, desc.width, desc.height);
    const bool loadingUp = LoadingScreenUp();   // 0.1.3.452: nothing but a panel, the chat typed and the curtain over it
    if (veilNow && !loadingUp) DrawVeil(static_cast<int>(desc.width), static_cast<int>(desc.height));
    if (vignetteNow && !loadingUp) DrawVignette(static_cast<int>(desc.width), static_cast<int>(desc.height));
    if (CurtainUp()) DrawCurtain(static_cast<int>(desc.width), static_cast<int>(desc.height));
    const bool panel = InterlockedCompareExchange(&visible, 0, 0) != 0;
    // 0.1.3.415: the Spawn Editor's zones, under its panel
    if (panel && InterlockedCompareExchange(&spawnZonesUnderPanel, 0, 0) && !CurtainUp() && InterlockedCompareExchange(&marksVisible, 0, 0) && marksView.count > 0)
        DrawMarks(static_cast<int>(desc.width), static_cast<int>(desc.height), true);
    if (panel) {
        DrawView(static_cast<int>(desc.width), static_cast<int>(desc.height));
        InterlockedIncrement(&panelFrames);
    }
    if (panel && InterlockedCompareExchange(&pointerOn, 0, 0))
        DrawPointer(static_cast<int>(InterlockedCompareExchange(&pointerX, 0, 0)), static_cast<int>(InterlockedCompareExchange(&pointerY, 0, 0)));
    if (curseIconsNow && !loadingUp && !CurtainUp() && (!panel || curseIconPreview))
        DrawCurseIcons(static_cast<int>(desc.width), static_cast<int>(desc.height));
    if (bannerView.until && static_cast<LONG>(bannerView.until - GetTickCount()) > 0) DrawBanner(static_cast<int>(desc.width), static_cast<int>(desc.height));
    if (noteView.until && static_cast<LONG>(noteView.until - GetTickCount()) > 0) DrawNote();
    if (cornerView.until && static_cast<LONG>(cornerView.until - GetTickCount()) > 0) DrawCornerNotice(static_cast<int>(desc.width), static_cast<int>(desc.height));
    if (hintView.until && static_cast<LONG>(hintView.until - GetTickCount()) > 0) DrawHint(static_cast<int>(desc.width), static_cast<int>(desc.height));
    if (pageView.until && static_cast<LONG>(pageView.until - GetTickCount()) > 0) DrawPage(static_cast<int>(desc.width), static_cast<int>(desc.height));
    if (!panel && !loadingUp && InterlockedCompareExchange(&gadgetMenuVisible, 0, 0) && !InterlockedCompareExchange(&cameraHidden, 0, 0) && !CurtainUp())
        DrawGadgetMenu(static_cast<int>(desc.width), static_cast<int>(desc.height));
    {
        bool chatNow = chatView.typing;
        for (int i = 0; i < chatView.count && !chatNow; ++i) chatNow = GetTickCount() - chatView.at[i] < chatView.showMs + 1000;
        if (chatNow && (!loadingUp || chatView.typing)) DrawChat(static_cast<int>(desc.width), static_cast<int>(desc.height));
    }
    Flush();
    // The panel shows the wave itself; the HUD keeps out of its way. The marks
    // stay under the HUD and away from the curtain, the panel and the banner.
    const bool clean = InterlockedCompareExchange(&cameraHidden, 0, 0) != 0 || loadingUp;   // 0.1.3.452
    const bool hudNow = !panel && !clean && hudView.line[0] && InterlockedCompareExchange(&hudVisible, 0, 0);
    const bool subtitlesNow = !panel && !clean && !CurtainUp() && subtitleView.count > 0 && InterlockedCompareExchange(&subtitlesVisible, 0, 0);
    const bool marksNow = !panel && !clean && !CurtainUp() && !(bannerView.until && static_cast<LONG>(bannerView.until - GetTickCount()) > 0) && marksView.count > 0 &&
                          InterlockedCompareExchange(&marksVisible, 0, 0);
    const bool timersNow = !panel && !clean && !CurtainUp() && buffTimerView.count > 0 && InterlockedCompareExchange(&buffTimersVisible, 0, 0);
    const bool skinNow = !panel && !clean && !CurtainUp() && markerSkinView.count > 0 && GetTickCount() - static_cast<DWORD>(InterlockedCompareExchange(&markerSkinAt, 0, 0)) <= 200;
    if (hudNow || marksNow || subtitlesNow || timersNow || skinNow) {
        VCall<HRESULT>(d, kDevSetSamplerState, 0ul, 5ul, 2ul);   // mag filter linear
        VCall<HRESULT>(d, kDevSetSamplerState, 0ul, 6ul, 2ul);   // min filter linear
        if (skinNow) DrawMarkerSkin(static_cast<int>(desc.width), static_cast<int>(desc.height));
        if (marksNow) DrawMarks(static_cast<int>(desc.width), static_cast<int>(desc.height));
        if (hudNow) DrawHud(static_cast<int>(desc.width), static_cast<int>(desc.height));
        if (subtitlesNow) DrawSubtitles(static_cast<int>(desc.width), static_cast<int>(desc.height));
        if (timersNow) DrawBuffTimers(static_cast<int>(desc.width), static_cast<int>(desc.height));
        Flush();
    }
    UnbindBackBuffer(d);
    VCall<HRESULT>(block, kBlockApply);
    VCall<ULONG>(block, kRelease);
    activeBlock = nullptr;
    InterlockedIncrement(&framesDrawn);
}
int DrawFilter(unsigned code) {
    if (InterlockedIncrement(&drawFaults) <= 5) gate::Event("shop overlay FAULT code %08X while drawing", code);
    return EXCEPTION_EXECUTE_HANDLER;
}
__declspec(noinline) void RestoreAfterFault() {
    void* block = activeBlock;
    activeBlock = nullptr;
    vertexCount = 0;
    if (savedTarget && drawDevice) {
        __try {
            UnbindBackBuffer(drawDevice);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            savedTarget = nullptr;
            savedDepth = nullptr;
        }
    }
    if (!block) return;
    __try {
        VCall<HRESULT>(block, kBlockApply);
        VCall<ULONG>(block, kRelease);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
__declspec(noinline) void DrawGuarded(uint32_t device) {
    LARGE_INTEGER t0{}, t1{}, hz{};
    QueryPerformanceCounter(&t0);
    __try {
        DrawFrame(device);
    } __except (DrawFilter(GetExceptionCode())) {
        RestoreAfterFault();
        const DWORD now = GetTickCount();
        if (now - faultWindowStart > kTroubleWindowMs) { faultWindowStart = now; faultsInWindow = 0; }
        if (++faultsInWindow >= 3) {
            PauseDrawing("three draw faults within 10 s");
        }
    }
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&hz);
    if (hz.QuadPart > 0) {
        const LONG us = static_cast<LONG>((t1.QuadPart - t0.QuadPart) * 1000000 / hz.QuadPart);
        InterlockedExchangeAdd(&drawMicrosTotal, us);
        if (us > drawMicrosMax) InterlockedExchange(&drawMicrosMax, us);
    }
}
// The mid hook: esi holds the device EndFrame loaded; the call to EndScene follows.
// --- the controller prompts, switched while the game runs ([Menu] ButtonPromptsKey, 0.1.3.423) ---
// The game reads its button font once, at start ([Menu] ButtonPrompts picks the Xbox or the PS3
// copy of text_assets_global, runtime_coop_gamemode.inc). Its pictures are one Direct3D texture,
// 512x256 DXT5 with 3 levels; both sets use the same cells, so switching is writing the other
// set's pixels into that texture. randomizer\ds2coop_buttons.bin (tools/build_text_assets.py)
// holds both sets as the texture stores them.
// Finding it: every Direct3D texture object starts with the same vtable (read off a texture the
// overlay makes). A background pass lists the heap words equal to it; here, on the render thread,
// each is asked GetType/GetLevelCount/GetLevelDesc and the one whose level 0 begins like one of
// the two sets is the button texture. Every later use checks the vtable word first, and all
// calls are guarded: a texture the game let go of is looked for again.
namespace buttonswap {
enum : unsigned { kTexGetType = 10, kTexGetLevelCount = 13, kTexGetLevelDesc = 17 };
constexpr uint32_t kDxt5 = 0x35545844u, kW = 512, kH = 256, kLevels = 3, kCompare = 256;
constexpr size_t kSetBytes = 512 * 256 + 256 * 128 + 128 * 64;
// a chosen set is checked every second (one read-only lock of a 512x256 texture), so a picture
// the game loads again shows the other set for at most about a second (0.1.3.424); a texture
// not found is looked for again every 5 s
// 0.1.3.437: once found, no more searches every 15 s (each read ~860 MB of the game's memory,
// 0.4-0.9 s on another thread, and the game stuttered with it). A search runs again only when
// none is known, a known one is gone, at a grab, and once 3 s after each level start.
// 0.1.3.438: and no searches at all. The user: the frame rate fell when a grab started (each grab
// started a search, 0.1.3.437's log: 120 -> 32 fps; 0.1.3.436's: 12 fps after the first ones), and
// the game later crashed at 80000000: the search called texture methods on whatever looked like a
// texture, freed ones included. Now each texture is looked at as the game binds it (SetTexture,
// hooked), while it is surely alive, and the button texture is painted there, before it is drawn.
constexpr DWORD kCheckMs = 1000, kForgetMs = 10000;   // a bound copy is checked once a second; the table is forgotten every 10 s
std::vector<uint8_t> sets[2];   // 0 Xbox, 1 PS3
// 0.1.3.425: per set, the A cell (64x64 at 192,128) showing B, X, Y, up, left, down, right, each
// its 3 levels of DXT5 blocks row by row (built: the arrows are not on block bounds)
constexpr uint32_t kFaces = 7, kFaceBytes = 64 * 64 + 32 * 32 + 16 * 16;
std::vector<uint8_t> faceCells[2];
char tags[2][9]{};
bool loaded = false, usable = false, keyWas = false, byKey = false;
bool probeWanted = false;   // [Menu] GrabIconProbe (0.1.3.428 test; off by default since 0.1.3.437)
int key = 122;   // F11
int shown = -1;   // the set the button texture held when last looked at (render thread)
volatile LONG knownCount = 0;   // 1 once a button texture was bound (Found)
uint32_t textureVtable = 0;
LONG lines = 0;
LONG switches = 0, restores = 0, finds = 0, lost = 0, failures = 0;
void Say(const char* format, ...) {
    if (InterlockedIncrement(&lines) > 40) return;
    char buffer[300];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    gate::Event("button prompts: %s", buffer);
}
void Load(const std::string& ini) {
    key = static_cast<int>(GetPrivateProfileIntA("Menu", "ButtonPromptsKey", 122, ini.c_str()));
    if (key < 0 || key > 255) key = 0;
    char exe[MAX_PATH]{};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string path(exe);
    path = path.substr(0, path.find_last_of('\\') + 1) + "randomizer\\ds2coop_buttons.bin";
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "rb") != 0) f = nullptr;
    const char* why = "ok";
    if (!f) why = "randomizer\\ds2coop_buttons.bin missing (built only with the PS3 copy)";
    else {
        uint32_t head[7]{};
        if (std::fread(head, 4, 7, f) != 7 || head[0] != 0x42325344u || head[1] != 2 || head[2] != kW || head[3] != kH || head[4] != kLevels ||
            head[5] != kSetBytes || head[6] != 2) {
            why = "ds2coop_buttons.bin: unexpected header";
        } else {
            for (int i = 0; i < 2; ++i) {
                sets[i].resize(kSetBytes);
                if (std::fread(tags[i], 1, 8, f) != 8 || std::fread(sets[i].data(), 1, kSetBytes, f) != kSetBytes) { why = "ds2coop_buttons.bin: short"; break; }
            }
            uint32_t faceHead[2]{};
            if (!std::strcmp(why, "ok") && (std::fread(faceHead, 4, 2, f) != 2 || faceHead[0] != kFaces || faceHead[1] != kFaceBytes)) why = "ds2coop_buttons.bin: no grab button cells";
            for (int i = 0; i < 2 && !std::strcmp(why, "ok"); ++i) {
                faceCells[i].resize(static_cast<size_t>(kFaces) * kFaceBytes);
                if (std::fread(faceCells[i].data(), 1, faceCells[i].size(), f) != faceCells[i].size()) why = "ds2coop_buttons.bin: short";
            }
        }
        std::fclose(f);
    }
    probeWanted = GetPrivateProfileIntA("Menu", "GrabIconProbe", 0, ini.c_str()) != 0;   // 0.1.3.428 test
    usable = !std::strcmp(why, "ok");   // 0.1.3.425: the grab button needs it with the key off too
    loaded = true;
    Say("switch key %d (%s): %s", key, key ? "[Menu] ButtonPromptsKey" : "off", why);
}
// a texture's level 0 against both sets: 0 or 1, -1 neither (guarded)
int Matches(uintptr_t t) {
    __try {
        uint32_t vt = 0;
        std::memcpy(&vt, reinterpret_cast<const void*>(t), 4);
        if (!textureVtable || vt != textureVtable) return -2;
        void* tex = reinterpret_cast<void*>(t);
        if (VCall<uint32_t>(tex, kTexGetType) != 3 || VCall<uint32_t>(tex, kTexGetLevelCount) != kLevels) return -1;
        SurfaceDesc d{};
        if (VCall<HRESULT>(tex, kTexGetLevelDesc, 0u, &d) != 0 || d.format != kDxt5 || d.width != kW || d.height != kH) return -1;
        LockedRect r{};
        if (VCall<HRESULT>(tex, kTextureLockRect, 0u, &r, static_cast<const RECT*>(nullptr), 0x10ul /* READONLY */) != 0 || !r.bits) return -1;
        int found = -1;
        for (int i = 0; i < 2 && found < 0; ++i)
            if (!sets[i].empty() && std::memcmp(r.bits, sets[i].data(), kCompare) == 0) found = i;
        VCall<HRESULT>(tex, kTextureUnlockRect, 0u);
        return found;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -3;
    }
}
bool Write(uintptr_t t, const uint8_t* data) {
    __try {
        void* tex = reinterpret_cast<void*>(t);
        size_t at = 0;
        for (uint32_t level = 0; level < kLevels; ++level) {
            const uint32_t w = kW >> level, h = kH >> level, rowBytes = (w / 4) * 16, rows = h / 4;
            LockedRect r{};
            if (VCall<HRESULT>(tex, kTextureLockRect, level, &r, static_cast<const RECT*>(nullptr), 0ul) != 0 || !r.bits) return false;
            for (uint32_t y = 0; y < rows; ++y)
                std::memcpy(static_cast<uint8_t*>(r.bits) + static_cast<size_t>(y) * r.pitch, data + at + static_cast<size_t>(y) * rowBytes, rowBytes);
            VCall<HRESULT>(tex, kTextureUnlockRect, level);
            at += static_cast<size_t>(rowBytes) * rows;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// 0.1.3.427 (the user: "the fps was low"): what the checks cost, and the frame rate
double Ms(LARGE_INTEGER a, LARGE_INTEGER b) {
    static LARGE_INTEGER f{};
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    return f.QuadPart ? (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart : 0.0;
}
bool LearnVtable(uint32_t device) {
    if (textureVtable) return true;
    __try {
        void* probe = nullptr;
        // a 4x4 texture of our own, only for its vtable (CreateTexture as for the overlay's font)
        if (VCall<HRESULT>(reinterpret_cast<void*>(device), kDevCreateTexture, 4u, 4u, 1u, 0ul, 21u, 1u, &probe, static_cast<HANDLE*>(nullptr)) != 0 || !probe)
            return false;
        std::memcpy(&textureVtable, probe, 4);
        VCall<ULONG>(probe, kRelease);
        return textureVtable != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// --- the grab button (0.1.3.425) ---
// The grab's icon on Isaac is drawn from the A cell of this texture (the user: F11 during a grab
// switched it). runtime_grab_prompt.inc picks A/B/X/Y (controller) or W/A/S/D (keyboard, shown as
// the arrows up/left/down/right) for each grab and asks for that picture here: the A cell (code
// 0x0D) shows it, at all 3 levels, until A is asked for again or nothing asks for 3 s (a grab
// that ended unseen).
// face 0: the cell's own picture; 1..7: B, X, Y, up, left, down, right (faceCells).
constexpr uint32_t kCellRow = 128, kCellX = 192, kCellSize = 64;
constexpr const char* kFaceNames[8] = {"A", "B", "X", "Y", "up (W)", "left (A)", "down (S)", "right (D)"};
constexpr DWORD kFaceHoldMs = 3000;
volatile LONG faceWanted = 0, faceAskedAt = 0, faceKick = 0;
LONG faceWrites = 0;
std::vector<uint8_t> composite;
size_t LevelOffset(uint32_t level) {
    size_t at = 0;
    for (uint32_t l = 0; l < level; ++l) at += static_cast<size_t>(kW >> l) * (kH >> l);   // DXT5: 1 byte a texel
    return at;
}
const uint8_t* FaceLevel(int set, int face, uint32_t level) {
    size_t at = static_cast<size_t>(face - 1) * kFaceBytes;
    for (uint32_t l = 0; l < level; ++l) at += static_cast<size_t>(kCellSize >> l) * (kCellSize >> l);
    return faceCells[set].data() + at;
}
// the set's bytes with the A cell showing the face
const uint8_t* Composite(int set, int face) {
    if (face <= 0) return sets[set].data();
    composite = sets[set];
    for (uint32_t level = 0; level < kLevels; ++level) {
        const uint32_t rowBytes = ((kW >> level) / 4) * 16, cellBlocks = (kCellSize >> level) / 4, y0 = (kCellRow >> level) / 4;
        const uint8_t* src = FaceLevel(set, face, level);
        for (uint32_t by = 0; by < cellBlocks; ++by)
            std::memcpy(composite.data() + LevelOffset(level) + static_cast<size_t>(y0 + by) * rowBytes + ((kCellX >> level) / 4) * 16, src + by * cellBlocks * 16,
                        cellBlocks * 16);
    }
    return composite.data();
}
// Does the texture's A cell (level 0, its first block row) show this face of the set? 1 yes, 0 no, -1 unread
int CellHolds(uintptr_t t, int set, int face) {
    __try {
        void* tex = reinterpret_cast<void*>(t);
        LockedRect r{};
        if (VCall<HRESULT>(tex, kTextureLockRect, 0u, &r, static_cast<const RECT*>(nullptr), 0x10ul) != 0 || !r.bits) return -1;
        const uint8_t* line = static_cast<const uint8_t*>(r.bits) + static_cast<size_t>(kCellRow / 4) * r.pitch + (kCellX / 4) * 16;
        const uint8_t* want = face <= 0 ? sets[set].data() + static_cast<size_t>(kCellRow / 4) * ((kW / 4) * 16) + (kCellX / 4) * 16 : FaceLevel(set, face, 0);
        const int same = std::memcmp(line, want, (kCellSize / 4) * 16) == 0;
        VCall<HRESULT>(tex, kTextureUnlockRect, 0u);
        return same;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
// Game thread (runtime_grab_prompt.inc). True when a button texture is known, so the icon can show the face.
bool Found() { return loaded && usable && InterlockedCompareExchange(&knownCount, 0, 0) > 0; }

// --- 0.1.3.438: the button texture, looked at as the game binds it ---
// OnBound runs in the SetTexture hook (iconprobe::OnSetTexture), on the render thread, before the
// call goes on. Each new pointer is classified once (Matches: type, level count, size and format,
// then level 0 against both sets; only DXT5 256x256 textures get locked). The table is forgotten
// every 10 s, so an address a new texture reuses is classified again. A copy of the button texture
// is checked at most once a second, or at once when TickBody asks for something new (targetGen),
// and written when it does not hold what is asked.
enum : uint8_t { kOther = 1, kButton = 2 };
struct Bound { uintptr_t p; uint8_t kind; int8_t set, face; LONG gen; DWORD checkedAt; };
constexpr int kBoundSlots = 4096;
Bound boundTable[kBoundSlots];
int boundUsed = 0;
DWORD boundClearedAt = 0, boundThread = 0;
volatile LONG targetSet = -1, targetFace = 0, targetGen = 0, keyAt = 0;   // TickBody -> OnBound; set -1: keep, -2: the other one
LONG binds = 0, classified = 0, buttonBinds = 0, writes = 0, otherThread = 0;
void OnBound(void* texture) {
    if (!loaded || !usable || !texture || !textureVtable) return;
    const DWORD thread = GetCurrentThreadId();
    if (!boundThread) boundThread = thread;
    if (thread != boundThread) { ++otherThread; return; }   // the table belongs to one render thread
    ++binds;
    const DWORD now = GetTickCount();
    if (!boundClearedAt) boundClearedAt = now;
    if (now - boundClearedAt >= kForgetMs || boundUsed >= kBoundSlots * 3 / 4) {
        std::memset(boundTable, 0, sizeof(boundTable));
        boundUsed = 0;
        boundClearedAt = now;
    }
    const uintptr_t p = reinterpret_cast<uintptr_t>(texture);
    Bound* e = nullptr;
    bool fresh = false;
    for (unsigned i = static_cast<unsigned>((p >> 4) * 2654435761u) & (kBoundSlots - 1), n = 0; n < kBoundSlots; ++n, i = (i + 1) & (kBoundSlots - 1)) {
        Bound& b = boundTable[i];
        if (b.p == p) { e = &b; break; }
        if (b.p) continue;
        ++classified;
        const int m = Matches(p);
        b = Bound{p, static_cast<uint8_t>(m >= 0 ? kButton : kOther), static_cast<int8_t>(m), -1, -1, 0};
        ++boundUsed;
        e = &b;
        if (m >= 0) {
            fresh = true;
            b.face = static_cast<int8_t>(CellHolds(p, m, 0) == 1 ? 0 : -1);
            InterlockedExchange(&knownCount, 1);
            if (InterlockedIncrement(&finds) <= 8) Say("button texture %08X bound, holding %s", static_cast<unsigned>(p), tags[m]);
        }
        break;
    }
    if (!e || e->kind != kButton) return;
    ++buttonBinds;
    const LONG gen = InterlockedCompareExchange(&targetGen, 0, 0);
    if (e->gen == gen && now - e->checkedAt < kCheckMs) return;
    if (!fresh) {   // still the button texture, and what does it hold now?
        const int m = Matches(p);
        if (m < 0) {
            e->kind = kOther;
            InterlockedIncrement(&lost);
            Say("button texture %08X changed (%d): no longer looked after", static_cast<unsigned>(p), m);
            return;
        }
        if (e->set != m || (e->face > 0 && CellHolds(p, m, e->face) != 1)) e->face = -1;   // the game wrote it again
        e->set = static_cast<int8_t>(m);
    }
    e->checkedAt = now;
    e->gen = gen;
    shown = e->set;
    int set = static_cast<int>(InterlockedCompareExchange(&targetSet, 0, 0));
    if (set == -2) {   // F11 before anything was known: the other set from this one's
        set = 1 - e->set;
        InterlockedCompareExchange(&targetSet, set, -2);
    }
    if (set < 0 || set > 1) set = e->set;
    int face = static_cast<int>(InterlockedCompareExchange(&targetFace, 0, 0));
    if (face < 0 || face > static_cast<int>(kFaces)) face = 0;
    if (e->set == set && e->face == face) return;
    if (!Write(p, Composite(set, face))) {
        e->kind = kOther;
        InterlockedIncrement(&failures);
        Say("writing %s into %08X failed: no longer looked after", tags[set], static_cast<unsigned>(p));
        return;
    }
    ++writes;
    if (e->set != set) {
        if (now - static_cast<DWORD>(InterlockedCompareExchange(&keyAt, 0, 0)) < 3000)
            Say("switched %s -> %s at %08X (switch %ld)", tags[e->set], tags[set], static_cast<unsigned>(p), InterlockedIncrement(&switches));
        else
            Say("the game loaded the %s pictures again: %s written back at %08X (restore %ld)", tags[e->set], tags[set], static_cast<unsigned>(p), InterlockedIncrement(&restores));
    }
    if (e->face != face && InterlockedIncrement(&faceWrites) <= 16) Say("grab icon: the A cell shows %s (%s) at %08X", kFaceNames[face], tags[set], static_cast<unsigned>(p));
    e->set = static_cast<int8_t>(set);
    e->face = static_cast<int8_t>(face);
    shown = set;
}
// render thread: the button textures in the table (the icon probe's report)
std::vector<uintptr_t> ButtonPointers() {
    std::vector<uintptr_t> out;
    for (const Bound& b : boundTable) if (b.p && b.kind == kButton) out.push_back(b.p);
    return out;
}
// --- where the grab icon is drawn from (0.1.3.428 test, [Menu] GrabIconProbe) ---
// 0.1.3.427's log: one button texture, the asked picture written into it every grab, yet the
// user saw the icon "still shows a with flashes of byx". So the icon mostly comes from another
// texture. For the first 3 grabs that ask for a picture, IDirect3DDevice9::SetTexture is watched
// in two windows: while the icon is up (A, up to 1.5 s) and the 1.5 s after (B). Textures bound
// in A and never in B are the icon's candidates; each is logged with its size, format, pool,
// usage (1 = render target) and level count, and whether it is the button texture. The button
// texture's own bind count in A and B is logged too. Greppable: "grab icon probe:".
namespace iconprobe {
enum : unsigned { kTexGetLevelCountSlot = 13, kTexGetLevelDescSlot = 17 };
constexpr int kSlots = 8192;
struct Seen { uintptr_t p; uint32_t a, b, stages; };
Seen table[kSlots];
int used = 0;
volatile LONG phase = 0;   // 0 off, 1 window A, 2 window B, 3 to report
DWORD phaseEnds = 0;
SRWLOCK lock = SRWLOCK_INIT;
safetyhook::InlineHook hook;
bool tried = false;
int probes = 0;
LONG calls = 0;
HRESULT __stdcall OnSetTexture(void* device, DWORD stage, void* tex) {
    OnBound(tex);   // 0.1.3.438: the button prompts, while the texture is surely alive
    const LONG ph = phase;
    if ((ph == 1 || ph == 2) && tex) {
        AcquireSRWLockExclusive(&lock);
        ++calls;
        const uintptr_t p = reinterpret_cast<uintptr_t>(tex);
        unsigned i = static_cast<unsigned>((p >> 4) * 2654435761u) & (kSlots - 1);
        for (int n = 0; n < kSlots; ++n, i = (i + 1) & (kSlots - 1)) {
            Seen& s = table[i];
            if (s.p == p || (!s.p && used < kSlots - 16)) {
                if (!s.p) { s = Seen{p, 0, 0, 0}; ++used; }
                (ph == 1 ? s.a : s.b)++;
                if (stage < 32) s.stages |= 1u << stage;
                break;
            }
        }
        ReleaseSRWLockExclusive(&lock);
    }
    return hook.stdcall<HRESULT>(device, stage, tex);
}
void* SlotOf(uint32_t device) {
    __try {
        return (*reinterpret_cast<void***>(device))[kDevSetTexture];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
// 0.1.3.432: the Unitology script test's shell probe (shell::Ask, below) hooks it too
volatile LONG shellAsked = 0;   // game thread: the shell test's mode to probe (0 none)
int shellMode = 0;              // render thread: the mode the windows run for (0: the grab icon)
void Install(uint32_t device) {
    if (tried || !device) return;   // 0.1.3.438: always (the button prompts need it); the probes stay off unless asked
    tried = true;
    void* fn = SlotOf(device);
    if (fn) hook = safetyhook::create_inline(fn, reinterpret_cast<void*>(OnSetTexture));
    gate::Event("texture probe: SetTexture (%08X) %s", static_cast<unsigned>(reinterpret_cast<uintptr_t>(fn)), hook ? "hooked (button prompts; probes only when asked)" : "NOT hooked");
}
// render thread: a grab asked for a picture (face != 0)
void Clear() {
    AcquireSRWLockExclusive(&lock);
    std::memset(table, 0, sizeof(table));
    used = 0;
    calls = 0;
    ReleaseSRWLockExclusive(&lock);
}
void Start(DWORD now) {
    if (!hook || !probeWanted || probes >= 3 || phase) return;
    ++probes;
    shellMode = 0;
    Clear();
    phaseEnds = now + 1500;
    InterlockedExchange(&phase, 1);
}
// 0.1.3.432: the shell test: window A without the effect (the game thread holds it back
// shell::kLeadMs), window B with it; what is bound only in B, or far more in B, is the effect's
void StartShell(DWORD now, int mode) {
    if (!hook || phase) return;
    shellMode = mode;
    Clear();
    phaseEnds = now + 1500;
    InterlockedExchange(&phase, 1);
}
void Describe(const Seen& s, bool button, const char* what) {
    char desc[160] = "unread", bytes[80] = "";
    __try {
        void* tex = reinterpret_cast<void*>(s.p);
        const uint32_t type = VCall<uint32_t>(tex, 10);
        if (type == 3) {   // a 2D texture
            SurfaceDesc d{};
            const uint32_t levels = VCall<uint32_t>(tex, kTexGetLevelCountSlot);
            if (VCall<HRESULT>(tex, kTexGetLevelDescSlot, 0u, &d) == 0) {
                char fmt[8]{};
                if (d.format > 0xFFFF) std::memcpy(fmt, &d.format, 4);
                else std::snprintf(fmt, sizeof(fmt), "%u", d.format);
                std::snprintf(desc, sizeof(desc), "%ux%u %s, %u level(s), pool %u, usage %X%s", d.width, d.height, fmt, levels, d.pool, d.usage,
                              (d.usage & 1) ? " (render target)" : "");
                // 0.1.3.432: its first 24 bytes (read-only lock; a managed texture's copy), to find its file
                LockedRect r{};
                if (shellMode && d.pool == 1 && VCall<HRESULT>(tex, kTextureLockRect, 0u, &r, static_cast<const RECT*>(nullptr), 0x10ul) == 0 && r.bits) {
                    const unsigned char* b = static_cast<const unsigned char*>(r.bits);
                    size_t at = std::snprintf(bytes, sizeof(bytes), ", data");
                    for (int i = 0; i < 24 && at + 4 < sizeof(bytes); ++i) at += std::snprintf(bytes + at, sizeof(bytes) - at, " %02X", b[i]);
                    VCall<HRESULT>(tex, kTextureUnlockRect, 0u);
                }
            }
        } else std::snprintf(desc, sizeof(desc), "resource type %u (not a 2D texture)", type);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        std::snprintf(desc, sizeof(desc), "fault reading it");
    }
    gate::Event("%s:   %s %08X bound %u times in A, %u in B, stages %X: %s%s%s", shellMode ? "shell probe" : "grab icon probe", what, static_cast<unsigned>(s.p), s.a, s.b,
                s.stages, desc, bytes, button ? " - THE BUTTON TEXTURE" : "");
}
// render thread, every frame
void Tick(DWORD now, const std::vector<uintptr_t>& buttons) {
    const LONG ph = phase;
    if (!ph || static_cast<LONG>(now - phaseEnds) < 0) return;
    if (ph == 1) { phaseEnds = now + 1500; InterlockedExchange(&phase, 2); return; }
    InterlockedExchange(&phase, 0);
    AcquireSRWLockExclusive(&lock);
    std::vector<Seen> all;
    for (const Seen& s : table) if (s.p) all.push_back(s);
    const LONG n = calls;
    ReleaseSRWLockExclusive(&lock);
    int onlyA = 0;
    for (const Seen& s : all) onlyA += s.a && !s.b;
    if (shellMode) {   // 0.1.3.432: the effect is on in B
        int onlyB = 0, moreB = 0;
        for (const Seen& s : all) { onlyB += s.b && !s.a; moreB += s.a && s.b >= 2 * s.a + 20; }
        gate::Event("shell probe: mode %d: %ld SetTexture calls, %d textures; %d bound only with the effect on, %d far more often with it:", shellMode, n,
                    static_cast<int>(all.size()), onlyB, moreB);
        int listed = 0;
        for (const Seen& s : all)
            if (listed < 24 && ((s.b && !s.a) || (s.a && s.b >= 2 * s.a + 20))) { Describe(s, false, s.a ? "more-B" : "only-B"); ++listed; }
        shellMode = 0;
        return;
    }
    gate::Event("grab icon probe: grab %d: %ld SetTexture calls, %d textures, %d bound only while the icon was up:", probes, n, static_cast<int>(all.size()), onlyA);
    int listed = 0;
    for (const Seen& s : all) {
        const bool button = std::find(buttons.begin(), buttons.end(), s.p) != buttons.end();
        if ((s.a && !s.b && listed < 24) || button) {
            Describe(s, button, s.a && !s.b ? "only-A" : "both");
            listed += s.a && !s.b;
        }
    }
    bool buttonBound = false;
    for (const Seen& s : all) buttonBound |= std::find(buttons.begin(), buttons.end(), s.p) != buttons.end();
    if (!buttonBound) gate::Event("grab icon probe:   the button texture was not bound at all in either window");
}
}  // namespace iconprobe

// 0.1.3.463: the Extra page's Button Icons row (settings/options.inc, ApplyIcons), on the game
// thread: show this set (0 Xbox, 1 PS3) from now on, as F11 does. Says why when it cannot.
const char* Choose(int set) {
    if (set < 0 || set > 1) return "no such set";
    if (!loaded) return "not loaded yet: the next start uses [Menu] ButtonPrompts";
    if (!usable) return "randomizer\\ds2coop_buttons.bin missing or unusable (built only with the PS3 copy): the next start uses [Menu] ButtonPrompts";
    InterlockedExchange(&targetSet, set);
    InterlockedExchange(&keyAt, static_cast<LONG>(GetTickCount()));
    InterlockedIncrement(&targetGen);
    return InterlockedCompareExchange(&knownCount, 0, 0) > 0 ? "switching now" : "asked; written when the game next draws its button texture";
}
void AskShell(int mode) { InterlockedExchange(&iconprobe::shellAsked, mode); }   // 0.1.3.432: game thread
void AskFace(int slot) {
    const LONG was = InterlockedExchange(&faceWanted, slot);
    InterlockedExchange(&faceAskedAt, static_cast<LONG>(GetTickCount()));
    if (was != slot) InterlockedExchange(&faceKick, 1);
}

// Render thread, every frame the overlay hook runs.
// 0.1.3.426 (the user: the grab icon "turns into O, square, triangle but keeps swapping back to
// X"): the game can hold more than one copy of the button texture (0.1.3.425's log found a second
// one at another address after a level load) and draws from either; only the first was written.
// Every copy is written (0.1.3.438: as the game binds it, see OnBound; no memory searches).
// The frame rate (overlay hook calls, one a frame) and the render-thread time spent here, every 30 s.
struct Perf { DWORD since = 0; LONG frames = 0; double workMs = 0, worstMs = 0, addMs = 0; int lines = 0; } perf;
void TickBody(uint32_t device);
void Tick(uint32_t device) {
    if (const LONG m = InterlockedCompareExchange(&iconprobe::shellAsked, 0, 0)) {   // 0.1.3.432
        iconprobe::Install(device);
        if (!iconprobe::phase) { InterlockedCompareExchange(&iconprobe::shellAsked, 0, m); iconprobe::StartShell(GetTickCount(), static_cast<int>(m)); }
    }
    if (!loaded || !usable || !device) iconprobe::Tick(GetTickCount(), std::vector<uintptr_t>{});   // else TickBody runs it
    LARGE_INTEGER a{}, b{};
    QueryPerformanceCounter(&a);
    TickBody(device);
    QueryPerformanceCounter(&b);
    const double ms = Ms(a, b);
    const DWORD now = GetTickCount();
    if (!perf.since) perf.since = now;
    ++perf.frames;
    perf.workMs += ms;
    if (ms > perf.worstMs) perf.worstMs = ms;
    if (now - perf.since >= 30000) {
        if (perf.lines++ < 60)
            gate::Event("button prompts perf: %.1f fps over %.0f s; here %.2f ms in all, worst frame %.2f ms; binds %ld, textures classified %ld, button binds %ld, writes %ld, other threads %ld",
                        perf.frames * 1000.0 / (now - perf.since), (now - perf.since) / 1000.0, perf.workMs, perf.worstMs, binds, classified, buttonBinds, writes,
                        otherThread);
        perf = Perf{now, 0, 0, 0, 0, perf.lines};
    }
}
void TickBody(uint32_t device) {
    if (!loaded || !usable || !device) return;
    const bool focused = [] {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        return pid == GetCurrentProcessId();
    }();
    const bool down = key && focused && (GetAsyncKeyState(key) & 0x8000) != 0;
    const bool pressed = down && !keyWas;
    keyWas = down;
    const DWORD now = GetTickCount();
    if (pressed) {
        InterlockedExchange(&targetSet, shown >= 0 ? 1 - shown : -2);
        InterlockedExchange(&keyAt, static_cast<LONG>(now));
        InterlockedIncrement(&targetGen);
    }
    int face = static_cast<int>(InterlockedCompareExchange(&faceWanted, 0, 0));
    if (face && now - static_cast<DWORD>(InterlockedCompareExchange(&faceAskedAt, 0, 0)) > kFaceHoldMs) {
        InterlockedCompareExchange(&faceWanted, 0, face);
        face = 0;
    }
    if (face < 0 || face > static_cast<int>(kFaces)) face = 0;
    if (InterlockedExchange(&targetFace, face) != face) InterlockedIncrement(&targetGen);
    if (!textureVtable && !LearnVtable(device)) {
        if (InterlockedIncrement(&failures) <= 3) Say("could not make a probe texture: no switching, no grab button");
        usable = false;
        return;
    }
    iconprobe::Install(device);
    iconprobe::Tick(now, iconprobe::phase ? ButtonPointers() : std::vector<uintptr_t>{});
    if (InterlockedExchange(&faceKick, 0) && face) iconprobe::Start(now);
}
}  // namespace buttonswap

void OnEndScene(safetyhook::Context& ctx) {
    InterlockedIncrement(&hookCalls);
    buttonswap::Tick(static_cast<uint32_t>(ctx.esi));
    if (InterlockedCompareExchange(&disabled, 0, 0) && disabledAt && GetTickCount() - disabledAt >= kRetryAfterMs) {
        disabledAt = 0;
        faultsInWindow = fontFailuresInWindow = 0;
        InterlockedIncrement(&retries);
        InterlockedExchange(&disabled, 0);
        Line("drawing again after a 30 s pause (%s)", disabledWhy);
    }
    NoteLoadingScreen(GetTickCount());   // 0.1.3.404: before the messages are taken
    const bool banner = TakeBanner() | TakeNote() | TakeCornerNotice();
    const bool hintUp = TakeHint();
    const bool pageUp = TakePage();
    const bool chatUp = TakeChat();
    const bool hudUp = TakeHud();
    const bool curtain = CurtainUp();
    const bool marksUp = TakeMarks();
    const bool subtitlesUp = TakeSubtitles();
    const bool timersUp = TakeBuffTimers();
    curseIconsNow = TakeCurseIcons(GetTickCount());
    if (!timersUp) buffTimerView.count = 0;
    const bool gadgetsUp = TakeGadgetMenu();
    const bool markerSkinUp = TakeMarkerSkin() && !InterlockedCompareExchange(&cameraHidden, 0, 0);
    veilNow = TakeVeil() && !InterlockedCompareExchange(&cameraHidden, 0, 0);
    vignetteNow = TakeVignette() && !InterlockedCompareExchange(&cameraHidden, 0, 0);
    if ((!InterlockedCompareExchange(&visible, 0, 0) && !banner && !hintUp && !pageUp && !chatUp && !hudUp && !curtain && !marksUp && !subtitlesUp && !timersUp && !veilNow && !vignetteNow && !gadgetsUp && !markerSkinUp && !curseIconsNow) ||
        InterlockedCompareExchange(&disabled, 0, 0)) {
        InterlockedIncrement(&hiddenFrames);
        return;
    }
    DrawGuarded(static_cast<uint32_t>(ctx.esi));
}

// --- custom font file ([Shop] CustomFontFile) ---
// AddFontResourceExA takes three arguments: the path to a .ttf/.otf, the flags and a reserved NULL. It
// returns how many faces it added (0 = failure), not a handle. FR_PRIVATE installs them for this process
// only, which is all GDI needs here. What CreateFont wants in lfFaceName afterwards is the font's family
// name; a file path there makes GDI substitute another face silently and GetTextFace then reports that
// other face, so the name is read out of the file itself: sfnt table directory -> 'name' table -> record
// 16 (typographic family) or 1 (family), Windows-platform strings first.
namespace fontfile {

constexpr uint32_t kMaxNameTable = 1u << 20;   // a bigger 'name' table is not a font worth reading

bool ReadAt(HANDLE file, uint64_t offset, void* dst, DWORD size) {
    LARGE_INTEGER pos{};
    pos.QuadPart = static_cast<LONGLONG>(offset);
    DWORD got = 0;
    return SetFilePointerEx(file, pos, nullptr, FILE_BEGIN) && ReadFile(file, dst, size, &got, nullptr) && got == size;
}

uint16_t Be16(const unsigned char* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
uint32_t Be32(const unsigned char* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

// The best record for one name id: Windows' UTF-16 first, then plain Unicode, then Mac Roman.
int BestRecord(const unsigned char* table, uint32_t len, uint32_t count, uint32_t stringOffset, uint16_t nameId) {
    int best = -1, bestScore = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const unsigned char* r = table + 6 + i * 6;
        if (r + 6 > table + len) break;
        if (Be16(r + 6) != nameId) continue;
        const uint32_t length = Be16(r + 8), offset = Be16(r + 10);
        if (!length || static_cast<uint64_t>(stringOffset) + offset + length > len) continue;
        const uint16_t platform = Be16(r), encoding = Be16(r + 2);
        int score = 1;
        if (platform == 3 && encoding == 1) score = 4;   // Windows, Unicode BMP
        else if (platform == 0) score = 3;               // Unicode
        else if (platform == 1) score = 2;               // Mac Roman
        if (score > bestScore) { bestScore = score; best = static_cast<int>(i); }
    }
    return best;
}

// The string from the table into the ANSI text CreateFontA takes.
bool Decode(const unsigned char* src, uint32_t bytes, bool utf16, char* out, size_t outSize) {
    wchar_t wide[64]{};
    uint32_t n = 0;
    if (utf16) {
        for (uint32_t i = 0; i + 1 < bytes && n + 1 < static_cast<uint32_t>(sizeof(wide) / sizeof(wide[0])); i += 2) wide[n++] = static_cast<wchar_t>((src[i] << 8) | src[i + 1]);
    } else {
        for (uint32_t i = 0; i < bytes && n + 1 < static_cast<uint32_t>(sizeof(wide) / sizeof(wide[0])); ++i) wide[n++] = static_cast<wchar_t>(src[i]);
    }
    wide[n] = 0;
    const int written = WideCharToMultiByte(CP_ACP, 0, wide, -1, out, static_cast<int>(outSize), nullptr, nullptr);
    return written > 0 && out[0];
}

bool ReadFamilyName(const char* path, char* out, size_t outSize) {
    if (!path || !path[0] || !out || outSize < 2) return false;
    out[0] = 0;
    const HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    bool ok = false;
    do {   // one pass, so the handle is closed on every way out
        unsigned char head[12]{};
        if (!ReadAt(file, 0, head, sizeof(head))) break;
        uint64_t headerOffset = 0;   // where this font's own sfnt header is
        if (std::memcmp(head, "ttcf", 4) == 0) {   // TrueType collection: the first font in it
            unsigned char first[4]{};
            if (!ReadAt(file, 12, first, sizeof(first))) break;
            headerOffset = Be32(first);
            if (!ReadAt(file, headerOffset, head, sizeof(head))) break;   // that font's header again
        } else if (std::memcmp(head, "\x00\x01\x00\x00", 4) != 0 && std::memcmp(head, "OTTO", 4) != 0 && std::memcmp(head, "true", 4) != 0) {
            break;   // not an sfnt font file
        }
        const uint32_t numTables = Be16(head + 4);
        if (!numTables || numTables > 128) break;
        unsigned char dir[128 * 16]{};
        if (!ReadAt(file, headerOffset + sizeof(head), dir, numTables * 16)) break;   // the directory follows the header
        uint64_t nameOffset = 0;
        uint32_t nameLength = 0;
        for (uint32_t i = 0; i < numTables; ++i) {
            if (std::memcmp(dir + i * 16, "name", 4) == 0) {
                nameOffset = Be32(dir + i * 16 + 8);
                nameLength = Be32(dir + i * 16 + 12);
                break;
            }
        }
        if (!nameLength || nameLength > kMaxNameTable) break;
        std::vector<unsigned char> table(nameLength);
        if (!ReadAt(file, nameOffset, table.data(), nameLength)) break;
        const unsigned char* t = table.data();
        const uint32_t count = Be16(t + 2), stringOffset = Be16(t + 4);
        if (static_cast<uint64_t>(6) + static_cast<uint64_t>(count) * 6 > nameLength) break;
        const uint16_t wantedIds[2] = {16, 1};   // typographic family, then plain family
        for (const uint16_t nameId : wantedIds) {
            const int rec = BestRecord(t, nameLength, count, stringOffset, nameId);
            if (rec < 0) continue;
            const unsigned char* r = t + 6 + static_cast<uint32_t>(rec) * 6;
            const bool utf16 = Be16(r) == 3 || Be16(r) == 0;
            if (Decode(t + stringOffset + Be16(r + 10), Be16(r + 8), utf16, out, outSize)) { ok = true; break; }
        }
    } while (false);
    CloseHandle(file);
    return ok;
}

}   // namespace fontfile

// --- setup ---
bool Install(FILE* log, const std::string& ini) {
    if (ready) return true;   // the shop, the debug menu and the HUD each ask for it
    buttonswap::Load(ini);   // 0.1.3.423
    scalePercent = GetPrivateProfileIntA("Shop", "Scale", 100, ini.c_str());
    backBufferFix = GetPrivateProfileIntA("Shop", "OverlayBackBuffer", 0, ini.c_str()) != 0;
    char faceText[48]{};
    GetPrivateProfileStringA("Shop", "Font", "Bahnschrift SemiBold", faceText, sizeof(faceText), ini.c_str());
    if (faceText[0]) {
        std::snprintf(fontFaces[0], sizeof(fontFaces[0]), "%s", faceText);
        std::snprintf(configuredFace, sizeof(configuredFace), "%s", faceText);
    }

    // Custom font file: install it for this process only and remember the family name GDI answers to.
    GetPrivateProfileStringA("Shop", "CustomFontFile", "", customFontFile, sizeof(customFontFile), ini.c_str());
    fontCycleMs = static_cast<DWORD>(GetPrivateProfileIntA("Shop", "FontCycleSeconds", 0, ini.c_str())) * 1000;
    if (fontCycleMs && fontCycleMs < 2000) fontCycleMs = 2000;   // a rebuild of the glyph atlas costs something
    if (customFontFile[0]) {
        const int facesAdded = AddFontResourceExA(customFontFile, FR_PRIVATE, nullptr);   // path, flags, reserved NULL; returns faces added
        if (!facesAdded) {
            std::fprintf(log, "shop overlay: AddFontResourceExA(%s) added nothing (GetLastError %lu): the file must exist and be a .ttf/.otf\n", customFontFile,
                         static_cast<unsigned long>(GetLastError()));
        } else if (fontfile::ReadFamilyName(customFontFile, customFontFaceName, sizeof(customFontFaceName))) {
            std::snprintf(fontFaces[0], sizeof(fontFaces[0]), "%s", customFontFaceName);
            if (fontCycleMs) {
                std::fprintf(log, "shop overlay: %s installed for this process (%d face(s)); GDI answers to '%s', alternated with [Shop] Font every %lu ms\n",
                             customFontFile, facesAdded, customFontFaceName, static_cast<unsigned long>(fontCycleMs));
            } else {
                std::fprintf(log, "shop overlay: %s installed for this process (%d face(s)); GDI answers to '%s', used for the panel's text\n", customFontFile, facesAdded,
                             customFontFaceName);
            }
        } else {
            std::fprintf(log, "shop overlay: %s was installed but its family name could not be read from it; put that name in [Shop] Font\n", customFontFile);
        }
    }
    const uint32_t inScene = static_cast<uint32_t>(base + kInSceneRva), device = static_cast<uint32_t>(base + kDeviceGlobalRva);
    // sub esp,18h / push ebx / xor ebx,ebx / cmp [in-scene flag],bl / jz
    const unsigned char kEntry[] = {0x83, 0xEC, 0x18, 0x53, 0x33, 0xDB, 0x38, 0x1D, static_cast<unsigned char>(inScene), static_cast<unsigned char>(inScene >> 8),
                                    static_cast<unsigned char>(inScene >> 16), static_cast<unsigned char>(inScene >> 24), 0x0F, 0x84};
    // mov esi,[device]
    const unsigned char kLoad[] = {0x8B, 0x35, static_cast<unsigned char>(device), static_cast<unsigned char>(device >> 8), static_cast<unsigned char>(device >> 16),
                                   static_cast<unsigned char>(device >> 24)};
    // mov eax,[esi] / mov ecx,[eax+0A8h] / push esi / call ecx / pop esi / pop ebx / add esp,18h / ret
    static const unsigned char kCall[] = {0x8B, 0x06, 0x8B, 0x88, 0xA8, 0x00, 0x00, 0x00, 0x56, 0xFF, 0xD1, 0x5E, 0x5B, 0x83, 0xC4, 0x18, 0xC3};
    unsigned char entry[sizeof(kEntry)]{}, load[sizeof(kLoad)]{}, caller[5]{};
    const bool entryOk = Read(base + kEndFrameRva, entry, sizeof(entry)) && std::memcmp(entry, kEntry, sizeof(kEntry)) == 0;
    const bool loadOk = Read(base + kEndFrameRva + kDeviceLoad, load, sizeof(load)) && std::memcmp(load, kLoad, sizeof(kLoad)) == 0;
    int32_t rel = 0;
    const bool callerOk = Read(base + kEndFrameCallerRva, caller, sizeof(caller)) && caller[0] == 0xE8 && (std::memcpy(&rel, caller + 1, 4), true) &&
                          base + kEndFrameCallerRva + 5 + rel == base + kEndFrameRva;
    uint32_t deviceNow = 0, flags = 0;
    Read(base + kDeviceGlobalRva, &deviceNow, 4);
    Read(base + 0x1B639F0, &flags, 4);   // the BehaviorFlags CreateDevice was given
    if (entryOk && loadOk)
        ready = hook_site::InstallMid(log, "shop overlay EndFrame EndScene call", base + kEndSceneCallRva, kCall, sizeof(kCall), OnEndScene, endSceneHook);
    std::fprintf(log, "shop overlay render hook %s: EndFrame %08X (entry=%d device_load=%d, caller %08X=%d) EndScene call site %08X | device source [%08X] "
                      "(IDirect3D9::CreateDevice ppDevice, compared with esi every frame; now %08X, behavior flags %08X%s) lost flag [%08X] in-scene [%08X] "
                      "| font: GDI '%s' (then %s, %s, %s) into a managed texture on the first visible frame, scale %d%%\n",
                 ready ? "installed" : "NOT installed", static_cast<unsigned>(base + kEndFrameRva), entryOk, loadOk, static_cast<unsigned>(base + kEndFrameCallerRva),
                 callerOk, static_cast<unsigned>(base + kEndSceneCallRva), device, deviceNow, flags, (flags & 0x10) ? ", pure device" : "",
                 static_cast<unsigned>(base + kLostFlagRva), inScene, fontFaces[0], fontFaces[1], fontFaces[2], fontFaces[3], scalePercent);
    return ready;
}

// Something is meant to be on screen (the panel, the status line, the marks) but no frame
// was drawn for 3 s: one line with every reason counter, and one when drawing resumes.
void WatchStall(FILE* log) {
    static LONG lastDrawn = -1, lastHooks = 0, lostAt = 0, mismatchAt = 0, noTargetAt = 0, smallAt = 0, blockAt = 0, fontAt = 0, faultAt = 0;
    static DWORD stuckSince = 0;
    static bool reported = false;
    const DWORD now = GetTickCount();
    const LONG drawn = InterlockedCompareExchange(&framesDrawn, 0, 0), hooks = InterlockedCompareExchange(&hookCalls, 0, 0);
    const bool onScreen = InterlockedCompareExchange(&visible, 0, 0) || InterlockedCompareExchange(&hudVisible, 0, 0) || InterlockedCompareExchange(&marksVisible, 0, 0);
    if (drawn != lastDrawn || !onScreen) {
        if (reported && drawn != lastDrawn)
            std::fprintf(log, "shop overlay drawing again after %lu ms without a frame\n", static_cast<unsigned long>(now - stuckSince));
        reported = false;
        stuckSince = now;
        lastDrawn = drawn;
        lastHooks = hooks;
        lostAt = lostSkips; mismatchAt = deviceMismatch; noTargetAt = noTarget; smallAt = smallTarget; blockAt = blockFailures; fontAt = fontFailures; faultAt = drawFaults;
        return;
    }
    if (reported || now - stuckSince < 3000) return;
    reported = true;
    std::fprintf(log,
                 "shop overlay STALL: nothing drawn for %lu ms while panel=%ld hud=%ld marks=%ld; end_scene_calls=+%ld disabled=%ld (%s) lost_skips=+%ld device_mismatch=+%ld "
                 "no_target=+%ld small_target=+%ld stateblock_failures=+%ld font_failures=+%ld faults=+%ld camera_hidden=%ld pauses=%ld retries=%ld\n",
                 static_cast<unsigned long>(now - stuckSince), InterlockedCompareExchange(&visible, 0, 0), InterlockedCompareExchange(&hudVisible, 0, 0),
                 InterlockedCompareExchange(&marksVisible, 0, 0), hooks - lastHooks, InterlockedCompareExchange(&disabled, 0, 0), disabled ? disabledWhy : "-",
                 lostSkips - lostAt, deviceMismatch - mismatchAt, noTarget - noTargetAt, smallTarget - smallAt, blockFailures - blockAt, fontFailures - fontAt,
                 drawFaults - faultAt, InterlockedCompareExchange(&cameraHidden, 0, 0), InterlockedCompareExchange(&pauses, 0, 0), InterlockedCompareExchange(&retries, 0, 0));
}

void WriteDiagnostics(FILE* log) {
    WatchStall(log);
    static LONG last = -1;
    const LONG sum = framesDrawn / 600 + lostSkips + resets + deviceMismatch + noTarget + smallTarget + blockFailures + fontBuilds + fontFailures + drawFaults + deviceChanges +
                     offscreenFrames / 60 + backBufferFailures * 29 + panelFrames / 60 +
                     (visible ? 1 : 0) * 7 + disabled * 13 + bannerShows + hudShows * 17 + curtainShows * 19 + marksShows * 23 + marksFrames / 600 + marksNoCamera / 60;
    if (sum == last) return;
    last = sum;
    const LONG drawn = InterlockedCompareExchange(&framesDrawn, 0, 0);
    std::fprintf(log, "shop overlay visible=%ld disabled=%ld hook_calls=%ld drawn=%ld hidden=%ld lost_skips=%ld resets=%ld device_mismatch=%ld no_target=%ld "
                      "small_target=%ld stateblock_failures=%ld font_builds=%ld font_failures=%ld faults=%ld device_changes=%ld draw_calls=%ld avg_us=%ld max_us=%ld "
                      "target=%ldx%ld fmt=%ld font='%s' %dpx banner_shows=%ld banner_frames=%ld hud_shows=%ld hud_frames=%ld curtain_shows=%ld curtain_frames=%ld\n",
                 visible, disabled, hookCalls, drawn, hiddenFrames, lostSkips, resets, deviceMismatch, noTarget, smallTarget, blockFailures, fontBuilds, fontFailures,
                 drawFaults, deviceChanges, drawCalls, drawn ? drawMicrosTotal / drawn : 0L, drawMicrosMax, targetW, targetH, targetFormat, font.face, font.px,
                 InterlockedCompareExchange(&bannerShows, 0, 0), InterlockedCompareExchange(&bannerFrames, 0, 0), InterlockedCompareExchange(&hudShows, 0, 0),
                 InterlockedCompareExchange(&hudFrames, 0, 0), InterlockedCompareExchange(&curtainShows, 0, 0), InterlockedCompareExchange(&curtainFrames, 0, 0));
    std::fprintf(log, "shop overlay panel_frames=%ld offscreen_frames=%ld back_buffer_draws=%ld back_buffer_failures=%ld back_buffer_fix=%d\n",
                 InterlockedCompareExchange(&panelFrames, 0, 0), InterlockedCompareExchange(&offscreenFrames, 0, 0),
                 InterlockedCompareExchange(&backBufferDraws, 0, 0), InterlockedCompareExchange(&backBufferFailures, 0, 0), backBufferFix ? 1 : 0);
    std::fprintf(log, "shop overlay hints on=%d shows=%ld frames=%ld\n", hintsOn ? 1 : 0, InterlockedCompareExchange(&hintShows, 0, 0),
                 InterlockedCompareExchange(&hintFrames, 0, 0));
    // 0.1.3.404: the mod's messages kept off the game's loading screen
    std::fprintf(log, "shop overlay loading screens seen=%ld up=%ld messages_waited=%ld frames_hidden=%ld (no messages over the loading screen; one raised there comes after it)\n",
                 InterlockedCompareExchange(&loadingScreens, 0, 0), InterlockedCompareExchange(&loadingNow, 0, 0),
                 InterlockedCompareExchange(&loadingHeld, 0, 0), InterlockedCompareExchange(&loadingHidden, 0, 0));
    std::fprintf(log, "shop overlay marks shows=%ld frames=%ld no_camera=%ld on_screen=%ld at_edge=%ld fov=%.3f aspect=%.3f draw_thread=%ld\n",
                 InterlockedCompareExchange(&marksShows, 0, 0), InterlockedCompareExchange(&marksFrames, 0, 0), InterlockedCompareExchange(&marksNoCamera, 0, 0),
                 InterlockedCompareExchange(&marksOnScreen, 0, 0), InterlockedCompareExchange(&marksAtEdge, 0, 0),
                 InterlockedCompareExchange(&marksFovMilli, 0, 0) / 1000.0, InterlockedCompareExchange(&marksAspectMilli, 0, 0) / 1000.0,
                 InterlockedCompareExchange(&marksDrawThread, 0, 0));
    std::fprintf(log, "shop overlay power-up beacons drawn=%ld as_marker=%ld marker_faults=%ld (marker model %d triangles, CC BY 4.0 thing:3497406)\n",
                 InterlockedCompareExchange(&marksBeacons, 0, 0), InterlockedCompareExchange(&marksModels, 0, 0),
                 InterlockedCompareExchange(&marksModelFaults, 0, 0), marker_mesh::kTriangleCount);
}
}  // namespace overlay
