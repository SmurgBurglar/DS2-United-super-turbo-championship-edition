// Dead Space 2 United by Richard Hafer.
// 0.1.3.409: the Spawn Editor ([SpawnEditor] in DS2United.ini). The user: "create a tool for the
// more enemy's feature to add new spawns to the game via an overlay", and then "extend the feature
// for more complex spawns so the proximity spawn trigger can activate another spawn point rather
// than spawn an enemy and the enemy spawned can be randomized and multiplied themselves, and given
// a % chance of it being active in a playthrough determined by seed".
//
// An overlay panel like the server browser. Its key ([SpawnEditor] Key, default Numpad /) or the
// debug menu's TEST row opens it.
// - PLACE: a new point where Isaac stands (or 2 to 12 m ahead of him): its enemy (a kind, RANDOM
//   from a pool, or NO ENEMY), how many, multiplied by More Enemies or not, its chance of being
//   there in a playthrough (decided by the seed), what fires it (the player near it, only another
//   point, or another point and then the player near it), its radius, its name, the points it
//   activates, a delay, and this level or every level. ADD writes it. TEST spawns its enemies at
//   the spot now (host only, nothing is written).
// - POINTS: this level's points by distance, with what each did in this run. Space edits one
//   (move it, change it, fire it now, remove it); the first row arms every point again.
// The points are rows of plugins\DS2ExtraSpawns.tsv (src/extra_spawns.h), which the randomizer
// half reads again within two seconds of a save, so a new point works without a restart. Every
// row is built by src/spawn_editor.h and read back before it is written; the file is replaced in
// one move (a .tmp beside it), and the first save of a session keeps the old file as .bak. A file
// the randomizer would refuse is never written over: the panel says so and waits for a fix.
// They fire on the host only (a co-op client's own spawns are off); the host's file counts.
// spawn_editor_api.h and spawn_editor.h: included by coop_plugin.cpp at file scope (0.1.3.410),
// since this file is included inside a namespace and the standard headers they pull in cannot be.
// Their names are written ::ds2:: here: inside namespace coop, ds2:: would mean coop::ds2.
namespace spawnedit {
bool enabled = true, installed = false;
int key = VK_DIVIDE;   // Numpad /
constexpr int kRowsShown = 12;
constexpr DWORD kStatusMs = 6000, kConfirmMs = 4000;
enum Tab { kPlace = 0, kPoints = 1, kTabCount = 2 };
const char* const kTabNames[kTabCount] = {"PLACE", "POINTS"};
enum PlaceRow { kWhere = 0, kEnemy, kPool, kCount, kMultiply, kChance, kTrigger, kRadius, kName, kActivates, kDelay, kLevel,
                kAdd, kTest, kFire, kRemove, kCancel, kExtraSwitch, kPlaceRows };

bool open = false, published = false;
coop_debug::Confirm confirm;
coop_shop::Edge toggleEdge, refreshEdge;
panelinput::Reader input;
coop_shop::View lastView{};
int tab = kPlace, row[kTabCount]{}, top[kTabCount]{};
char status[96] = "";
uint8_t statusKind = coop_shop::kStatusInfo;
DWORD statusAt = 0, openedAt = 0;
bool drawCheckDone = true;
LONG framesAtOpen = 0;
volatile LONG opens = 0, saves = 0, saveFailures = 0, removes = 0, tests = 0, fires = 0, rearms = 0, refusedFiles = 0, faults = 0, lines = 0;
FILE* logOut = nullptr;
std::string ini;
char keyLabel[16] = "";

void Line(const char* format, ...) {
    if (!logOut) return;
    char text[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (InterlockedIncrement(&lines) > 400) return;   // the session's log stays readable
    std::fprintf(logOut, "spawn editor: %s\n", text);
    std::fflush(logOut);
}
void SetStatus(uint8_t kind, const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vsnprintf(status, sizeof(status), format, args);
    va_end(args);
    statusKind = kind;
    statusAt = GetTickCount();
}

// ---------------------------------------------------------------- the randomizer half
using InfoFn = int(__cdecl*)(::ds2::SpawnEditorInfo*);
using KindFn = int(__cdecl*)(int, char*, int);
using StateFn = int(__cdecl*)(char*, int);
using TestFn = int(__cdecl*)(const char*, int, float, float, float, float);
using ActivateFn = int(__cdecl*)(const char*);
using RearmFn = int(__cdecl*)();
InfoFn infoFn = nullptr;
KindFn kindFn = nullptr;
StateFn stateFn = nullptr;
TestFn testFn = nullptr;
ActivateFn activateFn = nullptr;
RearmFn rearmFn = nullptr;
DWORD lookAt = 0;
std::vector<std::string> kinds;      // what the enemy row offers (the randomizer's pool)
size_t ordinaryKinds = 0;            // the first ones: what a random point draws from by itself
::ds2::SpawnEditorInfo info{};
bool infoOk = false;
std::string pointStates;             // DS2Randomizer_SpawnEditorState
// [DS2Randomizer] ExtraSpawns as DS2Randomizer.ini has it (-1: not read). The randomizer reads it
// again at the next loading screen or the menu, so what runs can differ until then.
int extraInFile = -1;
DWORD infoAt = 0;

void LookUp(DWORD now) {
    if ((infoFn && !kinds.empty()) || (lookAt && now - lookAt < 3000)) return;
    lookAt = now ? now : 1;
    const HMODULE module = ds2coop::PartnerModule("DS2RandomizerObserver.asi");
    if (!module) return;
    infoFn = reinterpret_cast<InfoFn>(GetProcAddress(module, "DS2Randomizer_SpawnEditorInfo"));
    kindFn = reinterpret_cast<KindFn>(GetProcAddress(module, "DS2Randomizer_SpawnEditorKind"));
    stateFn = reinterpret_cast<StateFn>(GetProcAddress(module, "DS2Randomizer_SpawnEditorState"));
    testFn = reinterpret_cast<TestFn>(GetProcAddress(module, "DS2Randomizer_SpawnEditorTest"));
    activateFn = reinterpret_cast<ActivateFn>(GetProcAddress(module, "DS2Randomizer_SpawnEditorActivate"));
    rearmFn = reinterpret_cast<RearmFn>(GetProcAddress(module, "DS2Randomizer_SpawnEditorRearm"));
    if (kindFn && kinds.empty()) {
        const int n = std::min(kindFn(-1, nullptr, 0), 256);
        for (int i = 0; i < n; ++i) {
            char name[40] = "";
            const int kind = kindFn(i, name, sizeof(name));
            if (!kind || !::ds2::validExtraKind(name)) continue;
            kinds.push_back(name);
            if (kind == 2) ordinaryKinds = kinds.size();
        }
    }
    Line("randomizer exports %s, %zu kinds (%zu a random point draws from)", infoFn && kindFn && stateFn && testFn && activateFn && rearmFn ? "found" : "MISSING",
         kinds.size(), ordinaryKinds);
}
void ReadInfo(DWORD now, bool force) {
    if (!force && infoAt && now - infoAt < 250) return;
    infoAt = now ? now : 1;
    LookUp(now);
    infoOk = false;
    if (!infoFn) return;
    ::ds2::SpawnEditorInfo fresh{};
    fresh.size = sizeof(fresh);
    if (infoFn(&fresh) != 1 || fresh.version != ::ds2::kSpawnEditorApiVersion) return;
    fresh.path[sizeof(fresh.path) - 1] = fresh.level[sizeof(fresh.level) - 1] = fresh.lastTest[sizeof(fresh.lastTest) - 1] = 0;
    info = fresh;
    infoOk = true;
    char states[2049] = "";
    pointStates.clear();
    if (stateFn && stateFn(states, sizeof(states)) > 0) pointStates = states;
}
bool Client() { return infoOk && (info.flags & ::ds2::kSpawnEditorClient) != 0; }
std::string Level() { return infoOk ? std::string(info.level) : std::string(); }

// ---------------------------------------------------------------- the file
std::string filePath, fileText;
std::vector<::ds2::ExtraSpawnLine> fileLines;
bool fileRead = false, fileBad = false, fileMissing = false, backupDone = false;
FILETIME fileTime{};
DWORD fileCheckAt = 0;

bool ReadWhole(const std::string& path, std::string& text, FILETIME& written, bool& missing) {
    text.clear();
    missing = false;
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &attributes)) { missing = true; written = FILETIME{}; return true; }
    written = attributes.ftLastWriteTime;
    if (attributes.nFileSizeHigh || attributes.nFileSizeLow > ::ds2::kExtraSpawnsMaxBytes) return false;
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "rb") != 0 || !file) return false;
    text.resize(attributes.nFileSizeLow);
    const size_t got = text.empty() ? 0 : std::fread(&text[0], 1, text.size(), file);
    std::fclose(file);
    text.resize(got);
    return true;
}
// Read the file again (on open, R, after a save, and when it changed on disk).
void LoadFile(const char* why) {
    if (infoOk && info.path[0]) filePath = info.path;
    if (filePath.empty()) { fileRead = false; return; }
    std::string text;
    FILETIME written{};
    bool missing = false;
    fileRead = true;
    fileBad = false;
    fileMissing = false;
    fileLines.clear();
    fileText.clear();
    if (!ReadWhole(filePath, text, written, missing)) { fileBad = true; InterlockedIncrement(&refusedFiles); Line("%s: could not read %s", why, filePath.c_str()); return; }
    fileTime = written;
    if (missing) { fileMissing = true; Line("%s: %s does not exist yet (the first ADD makes it)", why, filePath.c_str()); return; }
    std::vector<::ds2::ExtraSpawnLine> parsed;
    if (!::ds2::spawnedit::parseFileText(text, parsed)) {
        fileBad = true;
        InterlockedIncrement(&refusedFiles);
        Line("%s: %s has a line the randomizer refuses; the editor does not write it", why, filePath.c_str());
        return;
    }
    fileText = text;
    fileLines.swap(parsed);
}
void FileTick(DWORD now) {
    if (now - fileCheckAt < 1000) return;
    fileCheckAt = now;
    if (filePath.empty() && infoOk && info.path[0]) { LoadFile("first look"); return; }
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    const bool exists = GetFileAttributesExA(filePath.c_str(), GetFileExInfoStandard, &attributes) != 0;
    if (exists == !fileMissing && (!exists || CompareFileTime(&attributes.ftLastWriteTime, &fileTime) == 0)) return;
    LoadFile("changed on disk");
}
// Replace the file with `next` in one move. The text on disk must still be the one read.
bool WriteFile(const std::vector<::ds2::ExtraSpawnLine>& next, const char* what) {
    if (filePath.empty()) { SetStatus(coop_shop::kStatusBad, "The randomizer half did not say where its file is"); return false; }
    if (fileBad) { SetStatus(coop_shop::kStatusBad, "DS2ExtraSpawns.tsv has a line the randomizer refuses: fix it, then R"); return false; }
    std::string now;
    FILETIME written{};
    bool missing = false;
    if (!ReadWhole(filePath, now, written, missing) || missing != fileMissing || now != fileText) {
        LoadFile("changed before a save");
        SetStatus(coop_shop::kStatusBad, "The file changed outside the editor: read again, try once more");
        return false;
    }
    const std::string text = ::ds2::formatExtraSpawnLines(next);
    std::vector<::ds2::ExtraSpawnLine> back;
    if (!::ds2::spawnedit::parseFileText(text, back)) { SetStatus(coop_shop::kStatusBad, "That change would not read back: not saved"); return false; }
    if (!backupDone && !fileMissing) {
        backupDone = CopyFileA(filePath.c_str(), (filePath + ".bak").c_str(), FALSE) != 0;
        Line("the file as it was kept as %s.bak: %s", filePath.c_str(), backupDone ? "yes" : "NO");
    }
    const std::string temp = filePath + ".tmp";
    FILE* file = nullptr;
    bool ok = fopen_s(&file, temp.c_str(), "wb") == 0 && file;
    if (ok) {
        ok = std::fwrite(text.data(), 1, text.size(), file) == text.size();
        ok = std::fclose(file) == 0 && ok;
    }
    ok = ok && MoveFileExA(temp.c_str(), filePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok) {
        DeleteFileA(temp.c_str());
        InterlockedIncrement(&saveFailures);
        SetStatus(coop_shop::kStatusBad, "Could not write DS2ExtraSpawns.tsv (error %lu)", GetLastError());
        Line("%s: write failed, error %lu", what, GetLastError());
        return false;
    }
    InterlockedIncrement(&saves);
    LoadFile(what);
    Line("%s: saved %zu bytes", what, text.size());
    return true;
}

// ---------------------------------------------------------------- the draft
::ds2::spawnedit::Draft draft;
size_t editing = SIZE_MAX;      // the file line being edited, SIZE_MAX: a new point
std::string editingRaw;         // that line as it was, to notice it changed
int aheadStep = 0;
int kindIndex = 0;              // into kinds; -2 RANDOM, -1 NO ENEMY
int poolCursor = 0;

void NewDraft() {
    const bool level = draft.thisLevel;
    draft = ::ds2::spawnedit::Draft{};
    draft.thisLevel = level;
    editing = SIZE_MAX;
    editingRaw.clear();
    if (kindIndex >= 0 && kindIndex < static_cast<int>(kinds.size())) draft.kind = kinds[static_cast<size_t>(kindIndex)];
    else if (kindIndex == -2) draft.choice = ::ds2::spawnedit::KindChoice::Random;
    else if (kindIndex == -1) draft.choice = ::ds2::spawnedit::KindChoice::None;
    else if (!kinds.empty()) { kindIndex = 0; draft.kind = kinds[0]; }
    draft.ahead = ::ds2::spawnedit::kAheadSteps[aheadStep];
    draft.id = ::ds2::spawnedit::freeId(::ds2::spawnedit::idsOn(fileLines, Level()));
}
void SyncKindIndex() {
    if (draft.choice == ::ds2::spawnedit::KindChoice::Random) { kindIndex = -2; return; }
    if (draft.choice == ::ds2::spawnedit::KindChoice::None) { kindIndex = -1; return; }
    for (size_t i = 0; i < kinds.size(); ++i) if (kinds[i] == draft.kind) { kindIndex = static_cast<int>(i); return; }
}
void SetKind(int index) {
    const int n = static_cast<int>(kinds.size());
    if (index < -2) index = n - 1;
    if (index >= n) index = -2;
    kindIndex = index;
    if (index == -2) draft.choice = ::ds2::spawnedit::KindChoice::Random;
    else if (index == -1) draft.choice = ::ds2::spawnedit::KindChoice::None;
    else { draft.choice = ::ds2::spawnedit::KindChoice::Named; draft.kind = kinds[static_cast<size_t>(index)]; }
}
// Where the draft goes now: its kept spot, or Isaac's (and ahead of him).
bool DraftSpot(float spot[3], float& yaw) {
    if (draft.keepSpot) { std::memcpy(spot, draft.position, sizeof(draft.position)); yaw = draft.yaw; return true; }
    if (!infoOk || !(info.flags & ::ds2::kSpawnEditorPlayer)) return false;
    ::ds2::spawnedit::placeFrom(info.position, info.forward, draft.ahead, spot, yaw);
    return true;
}
float DistanceTo(const float* p) {
    if (!infoOk || !(info.flags & ::ds2::kSpawnEditorPlayer)) return -1.0f;
    const float dx = p[0] - info.position[0], dy = p[1] - info.position[1], dz = p[2] - info.position[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// ---------------------------------------------------------------- text entry (name, activates)
enum class Field { None, Name, Activates };
Field typing = Field::None;
coop_browser::TextField field;
coop_shop::Edge keyEdge[256];
coop_shop::Repeat backRepeat;
void BeginEdit(Field f, const std::string& text) {
    typing = f;
    field.text = text;
    field.limit = f == Field::Name ? ::ds2::kExtraIdMax : 120;
    field.masked = false;
    for (int vk = 1; vk < 256; ++vk) keyEdge[vk].was = (GetAsyncKeyState(vk) & 0x8000) != 0;
    backRepeat = coop_shop::Repeat{};
}
void EndEdit() {
    typing = Field::None;
    field.Clear();
    for (int vk = 1; vk < 256; ++vk) keyEdge[vk].was = (GetAsyncKeyState(vk) & 0x8000) != 0;
}
void CommitEdit() {
    const Field f = typing;
    const std::string text = field.text;
    EndEdit();
    if (f == Field::Name) {
        if (text.empty()) { draft.id.clear(); SetStatus(coop_shop::kStatusInfo, "No name: no other point can activate this one"); return; }
        if (!::ds2::validExtraId(text)) { SetStatus(coop_shop::kStatusBad, "A name is letters, digits and _ (24 at most)"); return; }
        const auto taken = ::ds2::spawnedit::idsOn(fileLines, draft.thisLevel ? Level() : std::string(), editing);
        if (std::find(taken.begin(), taken.end(), text) != taken.end()) { SetStatus(coop_shop::kStatusBad, "%s is taken on this level", text.c_str()); return; }
        draft.id = text;
        SetStatus(coop_shop::kStatusGood, "Named %s", text.c_str());
        return;
    }
    if (f == Field::Activates) {
        std::vector<std::string> ids;
        std::string why;
        if (!::ds2::spawnedit::parseIdList(text, ids, why)) { SetStatus(coop_shop::kStatusBad, "%s", why.c_str()); return; }
        draft.activate = ids;
        // a name no point has yet is fine (it may be placed next); say so
        const auto known = ::ds2::spawnedit::idsOn(fileLines, Level(), editing);
        std::string unknown;
        for (const auto& id : ids) if (std::find(known.begin(), known.end(), id) == known.end()) unknown += (unknown.empty() ? "" : ", ") + id;
        if (!unknown.empty()) SetStatus(coop_shop::kStatusInfo, "No point here is named %.60s yet", unknown.c_str());
        else SetStatus(coop_shop::kStatusGood, ids.empty() ? "Activates nothing" : "Activates %s", ::ds2::spawnedit::joinIds(ids, ", ").c_str());
    }
}
void EditTick(DWORD now, bool focused) {
    auto down = [&](int vk) { return focused && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    if (keyEdge[VK_RETURN].Pressed(down(VK_RETURN))) { CommitEdit(); return; }
    if (keyEdge[VK_ESCAPE].Pressed(down(VK_ESCAPE)) || keyEdge[key & 0xFF].Pressed(down(key))) { SetStatus(coop_shop::kStatusInfo, "Cancelled"); EndEdit(); return; }
    if (backRepeat.Step(down(VK_BACK), now)) field.Back();
    if (!focused) return;
    const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
    for (int vk = 0x20; vk < 0xFF; ++vk) {
        if ((vk >= 0x21 && vk <= 0x2F) || (vk >= 0x5B && vk <= 0x5F) || (vk >= 0x70 && vk <= 0x87) || (vk >= 0x90 && vk <= 0xB9) || vk == key) continue;
        if (!keyEdge[vk].Pressed(down(vk))) continue;
        const char c = browser::Typed(vk, layout);
        const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        if (word || (typing == Field::Activates && (c == ',' || c == ' '))) field.Type(c);
    }
}

// ---------------------------------------------------------------- POINTS
struct Shown { size_t line; float distance; };
std::vector<Shown> shown;   // the POINTS tab's rows after the first, by distance
// The file line's index among the area lines (the randomizer's state string counts those).
size_t AreaIndex(size_t line) {
    size_t n = 0;
    for (size_t i = 0; i < line && i < fileLines.size(); ++i) n += fileLines[i].type == ::ds2::ExtraSpawnLine::Type::Area;
    return n;
}
size_t AreaCount() {
    size_t n = 0;
    for (const auto& l : fileLines) n += l.type == ::ds2::ExtraSpawnLine::Type::Area;
    return n;
}
void BuildShown() {
    shown.clear();
    const std::string level = Level();
    for (size_t i = 0; i < fileLines.size(); ++i) {
        const auto& l = fileLines[i];
        if (l.type != ::ds2::ExtraSpawnLine::Type::Area || !::ds2::extraLevelMatches(l.rule.level, level)) continue;
        shown.push_back(Shown{i, DistanceTo(l.rule.position)});
    }
    std::stable_sort(shown.begin(), shown.end(), [](const Shown& a, const Shown& b) {
        if ((a.distance < 0) != (b.distance < 0)) return a.distance >= 0;
        return a.distance < b.distance;
    });
}
const char* StateName(size_t line) {
    // the randomizer read the same file: its states line up with ours
    if (!infoOk || pointStates.size() != AreaCount() || static_cast<uint32_t>(AreaCount()) != info.areaPoints) return "";
    const size_t at = AreaIndex(line);
    if (at >= pointStates.size()) return "";
    switch (pointStates[at]) {
    case 'F': return "FIRED";
    case 'A': return "ARMED";
    case 'P': return "STARTING";
    case 'O': return "OFF THIS RUN";
    case 'L': return "OTHER LEVEL";
    default: return "WAITING";
    }
}

// ---------------------------------------------------------------- the panel
int RowCount(int t) { return t == kPlace ? kPlaceRows : 1 + static_cast<int>(shown.size()); }
void Fit(int t) {
    const int count = RowCount(t);
    if (row[t] >= count) row[t] = count - 1;
    if (row[t] < 0) row[t] = 0;
    if (row[t] < top[t]) top[t] = row[t];
    if (row[t] >= top[t] + kRowsShown) top[t] = row[t] - kRowsShown + 1;
    if (top[t] < 0) top[t] = 0;
}
bool Editing() { return editing != SIZE_MAX; }
bool PlaceRowAvailable(int r) {
    using ::ds2::spawnedit::KindChoice;
    switch (r) {
    case kPool: return draft.choice == KindChoice::Random;
    case kCount: case kMultiply: return draft.choice != KindChoice::None;
    case kRadius: return draft.trigger != ::ds2::ExtraTrigger::Chain;
    case kFire: return Editing() && !draft.id.empty();
    case kRemove: case kCancel: return Editing();
    case kTest: return draft.choice != KindChoice::None && !Client();
    default: return true;
    }
}
void PlaceText(int i, coop_shop::Row& r, char* detail, size_t detailSize) {
    using ::ds2::spawnedit::KindChoice;
    const bool more = infoOk && (info.flags & ::ds2::kSpawnEditorMoreEnemies);
    switch (i) {
    case kWhere:
        std::snprintf(r.label, sizeof(r.label), "%s", Editing() ? "Spot" : "Where");
        if (draft.keepSpot) std::snprintf(r.right, sizeof(r.right), "KEPT");
        else if (draft.ahead <= 0) std::snprintf(r.right, sizeof(r.right), "WHERE YOU STAND");
        else std::snprintf(r.right, sizeof(r.right), "%.0f M AHEAD", draft.ahead);
        std::snprintf(detail, detailSize, "%s", draft.keepSpot ? "Where the point is now. Space: move it to you (Q/E: ahead of you)"
                                                              : "Q/E: at your feet, or 2 to 12 m ahead of you (facing you). The spot is taken when you add it");
        return;
    case kEnemy:
        std::snprintf(r.label, sizeof(r.label), "Enemy");
        if (draft.choice == KindChoice::Random) std::snprintf(r.right, sizeof(r.right), "RANDOM");
        else if (draft.choice == KindChoice::None) std::snprintf(r.right, sizeof(r.right), "NO ENEMY");
        else std::snprintf(r.right, sizeof(r.right), "%.23s", draft.kind.c_str());
        std::snprintf(detail, detailSize, "%s", draft.choice == KindChoice::Random ? "Each enemy is drawn from the pool below, by the seed (the same seed, the same enemies)"
                                              : draft.choice == KindChoice::None ? "Spawns nothing: it only activates other points (needs Activates)"
                                                                                 : "Q/E: the kind (from this run's pool). Also RANDOM and NO ENEMY");
        return;
    case kPool: {
        const std::string cursor = poolCursor >= 0 && poolCursor < static_cast<int>(kinds.size()) ? kinds[static_cast<size_t>(poolCursor)] : std::string("?");
        const bool in = std::find(draft.pick.begin(), draft.pick.end(), cursor) != draft.pick.end();
        std::snprintf(r.label, sizeof(r.label), "Random pool: %.32s", cursor.c_str());
        std::snprintf(r.right, sizeof(r.right), "%s", in ? "IN" : "OUT");
        if (draft.pick.empty()) std::snprintf(detail, detailSize, "Empty: any of %zu ordinary kinds. Q/E: a kind, Space: put it in or take it out", ordinaryKinds);
        else std::snprintf(detail, detailSize, "%.95s", ::ds2::spawnedit::joinIds(draft.pick, ", ").c_str());
        return;
    }
    case kCount:
        std::snprintf(r.label, sizeof(r.label), "How many");
        std::snprintf(r.right, sizeof(r.right), "%u", draft.count);
        std::snprintf(detail, detailSize, "Q/E: 1 to 8 enemies each time it fires");
        return;
    case kMultiply:
        std::snprintf(r.label, sizeof(r.label), "Multiplied by More Enemies");
        std::snprintf(r.right, sizeof(r.right), "%s", draft.multiply ? "YES" : "NO");
        std::snprintf(detail, detailSize, "%s", more ? "Each enemy comes as many times as [MoreEnemies] gives its kind (16 at most)"
                                                     : "Each enemy comes as many times as [MoreEnemies] gives its kind, once MoreEnemies is on (it is off)");
        return;
    case kChance:
        std::snprintf(r.label, sizeof(r.label), "Chance it is there");
        std::snprintf(r.right, sizeof(r.right), "%u%%", draft.chance);
        std::snprintf(detail, detailSize, "Of playthroughs, by the seed (seed %u): the same seed always has the same points. Q/E: 5, Shift: 1", infoOk ? info.seed : 0u);
        return;
    case kTrigger:
        std::snprintf(r.label, sizeof(r.label), "Fires when");
        std::snprintf(r.right, sizeof(r.right), "%s", draft.trigger == ::ds2::ExtraTrigger::Chain ? "ACTIVATED" : draft.trigger == ::ds2::ExtraTrigger::Armed ? "ACTIVATED + NEAR" : "YOU COME NEAR");
        std::snprintf(detail, detailSize, "%s", draft.trigger == ::ds2::ExtraTrigger::Chain ? "Only when another point activates it (it needs a name)"
                                              : draft.trigger == ::ds2::ExtraTrigger::Armed ? "Another point arms it, then it fires when you come near"
                                                                                          : "When Isaac comes within the radius");
        return;
    case kRadius:
        std::snprintf(r.label, sizeof(r.label), "Radius");
        std::snprintf(r.right, sizeof(r.right), "%.0f M", draft.radius);
        std::snprintf(detail, detailSize, "Q/E: 1 m, Shift: 5 m (1 to 100)");
        return;
    case kName:
        std::snprintf(r.label, sizeof(r.label), "Name");
        if (typing == Field::Name) std::snprintf(r.right, sizeof(r.right), "%s", field.Shown(22, true).c_str());
        else std::snprintf(r.right, sizeof(r.right), "%.23s", draft.id.empty() ? "NONE" : draft.id.c_str());
        std::snprintf(detail, detailSize, "Space: type it. Other points activate this one by its name");
        return;
    case kActivates: {
        std::snprintf(r.label, sizeof(r.label), "Activates");
        if (typing == Field::Activates) std::snprintf(r.right, sizeof(r.right), "%s", field.Shown(22, true).c_str());
        else std::snprintf(r.right, sizeof(r.right), "%.23s", draft.activate.empty() ? "NOTHING" : ::ds2::spawnedit::joinIds(draft.activate).c_str());
        const auto known = ::ds2::spawnedit::idsOn(fileLines, Level(), editing);
        std::snprintf(detail, detailSize, "Space: type names, split by commas. Here: %.70s", known.empty() ? "no named points yet" : ::ds2::spawnedit::joinIds(known, ", ").c_str());
        return;
    }
    case kDelay:
        std::snprintf(r.label, sizeof(r.label), "Delay when activated");
        if (draft.delayMs) std::snprintf(r.right, sizeof(r.right), "%.2f S", draft.delayMs / 1000.0);
        else std::snprintf(r.right, sizeof(r.right), "NONE");
        std::snprintf(detail, detailSize, "Q/E: 0.25 s, Shift: 1 s (60 s at most)");
        return;
    case kLevel:
        std::snprintf(r.label, sizeof(r.label), "Level");
        std::snprintf(r.right, sizeof(r.right), "%.23s", !draft.thisLevel ? "EVERY LEVEL" : Level().empty() ? "THIS (UNKNOWN)" : Level().c_str());
        std::snprintf(detail, detailSize, "Space: this level only, or every level (a point on every level fires wherever its spot is)");
        return;
    case kAdd:
        std::snprintf(r.label, sizeof(r.label), "%s", Editing() ? "Save changes" : "Add this point");
        std::snprintf(r.right, sizeof(r.right), "%s", Editing() ? "SAVE" : "ADD");
        std::snprintf(detail, detailSize, "%s", Client() ? "You are a co-op client: the point is saved, and fires when you host" : "Saved to DS2ExtraSpawns.tsv; it works within 2 s, once you have left its radius");
        return;
    case kTest:
        std::snprintf(r.label, sizeof(r.label), "Test: its enemies here now");
        std::snprintf(r.right, sizeof(r.right), "SPAWN");
        std::snprintf(detail, detailSize, "%.95s", infoOk && info.lastTest[0] ? info.lastTest : "Nothing is written, and More Enemies does not multiply it. Host only");
        return;
    case kFire:
        std::snprintf(r.label, sizeof(r.label), "Fire it now (and its chain)");
        std::snprintf(r.right, sizeof(r.right), "FIRE");
        std::snprintf(detail, detailSize, "As if another point activated it. A point fires once: POINTS > first row arms them again");
        return;
    case kRemove:
        std::snprintf(r.label, sizeof(r.label), "Remove this point");
        std::snprintf(r.right, sizeof(r.right), "%s", confirm.tab == kPlace && confirm.row == kRemove ? "PRESS AGAIN" : "REMOVE");
        std::snprintf(detail, detailSize, "Two presses. Points that activate it keep its name (it then does nothing)");
        return;
    case kCancel:
        std::snprintf(r.label, sizeof(r.label), "Stop editing");
        std::snprintf(r.right, sizeof(r.right), "NEW POINT");
        std::snprintf(detail, detailSize, "Leaves this point as it is in the file");
        return;
    case kExtraSwitch: {
        const bool on = infoOk && (info.flags & ::ds2::kSpawnEditorExtraOn);
        std::snprintf(r.label, sizeof(r.label), "Hand-placed extra spawns");
        if (extraInFile >= 0 && (extraInFile != 0) != on) std::snprintf(r.right, sizeof(r.right), "%s", extraInFile ? "ON AT NEXT LOAD" : "OFF AT NEXT LOAD");
        else std::snprintf(r.right, sizeof(r.right), "%s", on ? "ON" : "OFF");
        if (infoOk && !(info.flags & ::ds2::kSpawnEditorSelection)) std::snprintf(detail, detailSize, "Needs the randomizer on ([DS2Randomizer] Enabled=1) from the start of the game");
        else std::snprintf(detail, detailSize, "[DS2Randomizer] ExtraSpawns: Space switches it; read again at the next loading screen or the menu");
        return;
    }
    default: return;
    }
}
void PointText(int i, coop_shop::Row& r, char* detail, size_t detailSize) {
    if (i == 0) {
        std::snprintf(r.label, sizeof(r.label), "Arm every point again");
        std::snprintf(r.right, sizeof(r.right), "%zu HERE", shown.size());
        std::snprintf(detail, detailSize, "As a checkpoint reload does. A point you stand in fires once you have left it");
        return;
    }
    const size_t at = static_cast<size_t>(i - 1);
    if (at >= shown.size() || shown[at].line >= fileLines.size()) return;
    const auto& line = fileLines[shown[at].line];
    const auto& rule = line.rule;
    std::snprintf(r.label, sizeof(r.label), "%.14s %.32s", rule.id.empty() ? "-" : rule.id.c_str(), ::ds2::spawnedit::describe(line).c_str());
    const char* state = StateName(shown[at].line);
    if (shown[at].distance >= 0) std::snprintf(r.right, sizeof(r.right), "%.0fM %.13s", shown[at].distance, state);
    else std::snprintf(r.right, sizeof(r.right), "%.23s", state);
    std::snprintf(detail, detailSize, "%u%%, %s%s%s%s%s. Space: edit", rule.chance, ::ds2::spawnedit::triggerName(rule.trigger),
                  rule.activate.empty() ? "" : ", activates ", rule.activate.empty() ? "" : ::ds2::spawnedit::joinIds(rule.activate).substr(0, 30).c_str(),
                  rule.delayMs ? ", delayed" : "", rule.level.empty() ? ", every level" : "");
}
void PublishView(DWORD now) {
    coop_shop::View v;
    std::memset(&v, 0, sizeof(v));
    std::snprintf(v.title, sizeof(v.title), "SPAWN EDITOR");
    std::snprintf(v.credits, sizeof(v.credits), "%zu POINT%s HERE", shown.size(), shown.size() == 1 ? "" : "S");
    if (!infoOk) std::snprintf(v.wave, sizeof(v.wave), "THE RANDOMIZER IS NOT READY");
    else if (fileBad) std::snprintf(v.wave, sizeof(v.wave), "DS2EXTRASPAWNS.TSV HAS A BAD LINE: NOT WRITTEN");
    else std::snprintf(v.wave, sizeof(v.wave), "%.30s  EXTRA SPAWNS %s%s", info.level[0] ? info.level : "LEVEL UNKNOWN",
                       (info.flags & ::ds2::kSpawnEditorExtraOn) ? "ON" : "OFF", Client() ? "  CLIENT: THE HOST SPAWNS" : "");
    v.tabCount = kTabCount;
    for (int t = 0; t < kTabCount; ++t) std::snprintf(v.tabNames[t], sizeof(v.tabNames[t]), "%s", kTabNames[t]);
    v.tab = tab;
    Fit(tab);
    const int count = RowCount(tab);
    v.rowCapacity = kRowsShown;
    for (int i = top[tab]; i < count && v.rowCount < kRowsShown; ++i) {
        coop_shop::Row& r = v.rows[v.rowCount++];
        r.style = coop_shop::kRowNormal;
        char detail[96] = "";
        if (tab == kPlace) {
            PlaceText(i, r, detail, sizeof(detail));
            if (!PlaceRowAvailable(i)) r.style = coop_shop::kRowUnavailable;
        } else {
            PointText(i, r, detail, sizeof(detail));
        }
        if (i == row[tab]) { r.style |= coop_shop::kRowSelected; std::snprintf(v.detail, sizeof(v.detail), "%s", detail); }
    }
    v.above = top[tab] > 0;
    v.below = top[tab] + v.rowCount < count;
    if (status[0] && now - statusAt < kStatusMs) { std::snprintf(v.status, sizeof(v.status), "%s", status); v.statusKind = statusKind; }
    if (typing != Field::None) std::snprintf(v.hint, sizeof(v.hint), "TYPE  ENTER OK  BACKSPACE DELETE  ESC CANCEL");
    else if (input.padLast) std::snprintf(v.hint, sizeof(v.hint), "LB/RB TAB  D-PAD ROW AND CHANGE  A USE  X READ FILE  B CLOSE");
    else std::snprintf(v.hint, sizeof(v.hint), "A/D TAB  W/S ROW  Q/E CHANGE  SPACE USE  R READ FILE  %s CLOSE", keyLabel);
    if (published && std::memcmp(&v, &lastView, sizeof(v)) == 0) return;
    lastView = v;
    published = true;
    overlay::Publish(v);
}

// ---------------------------------------------------------------- acting
void StartEditing(size_t line) {
    if (line >= fileLines.size() || fileLines[line].type != ::ds2::ExtraSpawnLine::Type::Area) return;
    draft = ::ds2::spawnedit::draftFrom(fileLines[line]);
    editing = line;
    editingRaw = ::ds2::formatExtraSpawnRow(fileLines[line]);
    SyncKindIndex();
    tab = kPlace;
    row[kPlace] = kAdd;
    SetStatus(coop_shop::kStatusInfo, "Editing %s", draft.id.empty() ? "a point" : draft.id.c_str());
}
// The line being edited, found again (the file may have been read again since).
bool FindEdited() {
    if (!Editing()) return true;
    if (editing < fileLines.size() && fileLines[editing].type == ::ds2::ExtraSpawnLine::Type::Area && ::ds2::formatExtraSpawnRow(fileLines[editing]) == editingRaw) return true;
    for (size_t i = 0; i < fileLines.size(); ++i)
        if (fileLines[i].type == ::ds2::ExtraSpawnLine::Type::Area && ::ds2::formatExtraSpawnRow(fileLines[i]) == editingRaw) { editing = i; return true; }
    SetStatus(coop_shop::kStatusBad, "That point changed in the file: open it again from POINTS");
    editing = SIZE_MAX;
    return false;
}
void Save() {
    if (!FindEdited()) return;
    float spot[3]{}, yaw = 0;
    if (!DraftSpot(spot, yaw)) { SetStatus(coop_shop::kStatusBad, "Isaac's position cannot be read here"); return; }
    ::ds2::ExtraSpawnLine line;
    std::string why;
    if (!::ds2::spawnedit::buildLine(draft, spot, yaw, Level(), line, why)) { SetStatus(coop_shop::kStatusBad, "%s", why.c_str()); return; }
    auto next = fileLines;
    if (!::ds2::spawnedit::putLine(next, line, editing, why)) { SetStatus(coop_shop::kStatusBad, "%s", why.c_str()); return; }
    const bool wasEditing = Editing();
    const std::string name = draft.id;
    if (!WriteFile(next, wasEditing ? "changed a point" : "added a point")) return;
    Line("%s %s: %s", wasEditing ? "changed" : "added", name.empty() ? "-" : name.c_str(), ::ds2::formatExtraSpawnRow(line).c_str());
    SetStatus(coop_shop::kStatusGood, "%s %s%s", wasEditing ? "Saved" : "Added", name.empty() ? "the point" : name.c_str(),
              infoOk && !(info.flags & ::ds2::kSpawnEditorExtraOn) ? " (extra spawns are off)" : "");
    if (wasEditing) {
        // keep editing the saved line
        for (size_t i = 0; i < fileLines.size(); ++i)
            if (fileLines[i].type == ::ds2::ExtraSpawnLine::Type::Area && ::ds2::formatExtraSpawnRow(fileLines[i]) == ::ds2::formatExtraSpawnRow(line)) {
                editing = i;
                editingRaw = ::ds2::formatExtraSpawnRow(fileLines[i]);
                draft = ::ds2::spawnedit::draftFrom(fileLines[i]);
            }
    } else {
        // the next point: same settings, a new name
        const auto keep = draft;
        NewDraft();
        const std::string id = draft.id;
        draft = keep;
        draft.id = id;
        draft.keepSpot = false;
    }
}
void Remove(DWORD now) {
    if (!confirm.Press(kPlace, kRemove, now, kConfirmMs)) { SetStatus(coop_shop::kStatusInfo, "Press again to remove %s", draft.id.empty() ? "this point" : draft.id.c_str()); return; }
    if (!FindEdited()) return;
    auto next = fileLines;
    unsigned orphans = 0;
    std::string why;
    if (!::ds2::spawnedit::removeLine(next, editing, orphans, why)) { SetStatus(coop_shop::kStatusBad, "%s", why.c_str()); return; }
    const std::string name = draft.id;
    if (!WriteFile(next, "removed a point")) return;
    InterlockedIncrement(&removes);
    Line("removed %s (%u point(s) still name it)", name.empty() ? "-" : name.c_str(), orphans);
    NewDraft();
    SetStatus(coop_shop::kStatusGood, orphans ? "Removed: %u point(s) still activate its name" : "Removed", orphans);
}
void Test() {
    if (!testFn) { SetStatus(coop_shop::kStatusBad, "The randomizer half has no test (an older DS2RandomizerObserver?)"); return; }
    float spot[3]{}, yaw = 0;
    if (!DraftSpot(spot, yaw)) { SetStatus(coop_shop::kStatusBad, "Isaac's position cannot be read here"); return; }
    std::string kind = draft.choice == ::ds2::spawnedit::KindChoice::Random ? std::string("random") : draft.kind;
    if (draft.choice == ::ds2::spawnedit::KindChoice::Random && !draft.pick.empty()) kind = draft.pick[GetTickCount() % draft.pick.size()];
    const int result = testFn(kind.c_str(), static_cast<int>(draft.count), spot[0], spot[1], spot[2], yaw);
    InterlockedIncrement(&tests);
    switch (result) {
    case 1: SetStatus(coop_shop::kStatusInfo, "Test: %u x %s asked for", draft.count, kind.c_str()); break;
    case -1: SetStatus(coop_shop::kStatusBad, "Only the host spawns enemies"); break;
    case -2: SetStatus(coop_shop::kStatusBad, "Needs the randomizer on ([DS2Randomizer] Enabled=1) from the start"); break;
    case -3: SetStatus(coop_shop::kStatusBad, "That enemy or spot cannot be tested"); break;
    default: SetStatus(coop_shop::kStatusBad, "Not now: a test is still waiting"); break;
    }
}
void Fire() {
    if (!activateFn || draft.id.empty()) return;
    const int result = activateFn(draft.id.c_str());
    InterlockedIncrement(&fires);
    if (result == 1) SetStatus(coop_shop::kStatusGood, "%s activated (a fired point stays quiet until re-armed)", draft.id.c_str());
    else SetStatus(coop_shop::kStatusBad, "Could not activate %s now", draft.id.c_str());
}
void ReadExtraSwitch() {
    const std::string& path = native_settings::randomizerPath;
    extraInFile = path.empty() ? -1 : GetPrivateProfileIntA("DS2Randomizer", "ExtraSpawns", 1, path.c_str()) != 0;
}
void SwitchExtra() {
    const std::string& path = native_settings::randomizerPath;
    ReadExtraSwitch();
    if (path.empty() || extraInFile < 0) { SetStatus(coop_shop::kStatusBad, "DS2Randomizer.ini was not found"); return; }
    const bool want = extraInFile == 0;
    if (!WritePrivateProfileStringA("DS2Randomizer", "ExtraSpawns", want ? "1" : "0", path.c_str())) { SetStatus(coop_shop::kStatusBad, "Could not write DS2Randomizer.ini"); return; }
    extraInFile = want ? 1 : 0;
    Line("[DS2Randomizer] ExtraSpawns=%d written", want ? 1 : 0);
    SetStatus(coop_shop::kStatusGood, "Extra spawns %s from the next loading screen or the menu", want ? "on" : "off");
}
void Step(int d, bool fast) {
    switch (row[kPlace]) {
    case kWhere: {
        if (draft.keepSpot) { draft.keepSpot = false; aheadStep = 0; }
        const int n = static_cast<int>(std::size(::ds2::spawnedit::kAheadSteps));
        aheadStep = ((aheadStep + d) % n + n) % n;
        draft.ahead = ::ds2::spawnedit::kAheadSteps[aheadStep];
        return;
    }
    case kEnemy: SetKind(kindIndex + d); return;
    case kPool:
        if (kinds.empty()) return;
        poolCursor = ((poolCursor + d) % static_cast<int>(kinds.size()) + static_cast<int>(kinds.size())) % static_cast<int>(kinds.size());
        return;
    case kCount: draft.count = static_cast<unsigned>(std::clamp(static_cast<int>(draft.count) + d, 1, static_cast<int>(::ds2::spawnedit::kCountMax))); return;
    case kMultiply: draft.multiply = !draft.multiply; return;
    case kChance: {
        int c = static_cast<int>(draft.chance) + d * (fast ? 1 : 5);
        if (!fast && d < 0 && draft.chance == 100) c = 95;
        draft.chance = static_cast<unsigned>(std::clamp(c, 1, 100));
        return;
    }
    case kTrigger: {
        const int t = (static_cast<int>(draft.trigger) + d + 3) % 3;
        draft.trigger = static_cast<::ds2::ExtraTrigger>(t);
        return;
    }
    case kRadius: draft.radius = std::clamp(std::round(draft.radius) + d * (fast ? 5.0f : 1.0f), 1.0f, 100.0f); return;
    case kDelay: draft.delayMs = static_cast<unsigned>(std::clamp(static_cast<int>(draft.delayMs) + d * (fast ? 1000 : 250), 0, static_cast<int>(::ds2::kExtraDelayMaxMs))); return;
    case kLevel: draft.thisLevel = !draft.thisLevel; return;
    default: return;
    }
}
void Use(DWORD now) {
    if (tab == kPoints) {
        if (row[kPoints] == 0) {
            const int n = rearmFn ? rearmFn() : -1;
            InterlockedIncrement(&rearms);
            if (n >= 0) SetStatus(coop_shop::kStatusGood, "%d point(s) armed again", n);
            else SetStatus(coop_shop::kStatusBad, "The randomizer half is not ready");
            return;
        }
        const size_t at = static_cast<size_t>(row[kPoints] - 1);
        if (at < shown.size()) StartEditing(shown[at].line);
        return;
    }
    const int r = row[kPlace];
    if (!PlaceRowAvailable(r)) return;
    switch (r) {
    case kWhere: if (draft.keepSpot) { draft.keepSpot = false; draft.ahead = ::ds2::spawnedit::kAheadSteps[aheadStep]; SetStatus(coop_shop::kStatusInfo, "It moves to you when you save"); } else Step(1, false); return;
    case kEnemy: SetKind(kindIndex + 1); return;
    case kPool: {
        if (poolCursor < 0 || poolCursor >= static_cast<int>(kinds.size())) return;
        const std::string& k = kinds[static_cast<size_t>(poolCursor)];
        const auto it = std::find(draft.pick.begin(), draft.pick.end(), k);
        if (it != draft.pick.end()) draft.pick.erase(it);
        else if (draft.pick.size() < ::ds2::kExtraPickMax) draft.pick.push_back(k);
        else SetStatus(coop_shop::kStatusBad, "16 kinds at most");
        return;
    }
    case kCount: Step(1, false); return;
    case kMultiply: case kTrigger: case kLevel: Step(1, false); return;
    case kChance: case kRadius: case kDelay: Step(1, false); return;
    case kName: BeginEdit(Field::Name, draft.id); return;
    case kActivates: BeginEdit(Field::Activates, ::ds2::spawnedit::joinIds(draft.activate)); return;
    case kAdd: Save(); return;
    case kTest: Test(); return;
    case kFire: Fire(); return;
    case kRemove: Remove(now); return;
    case kCancel: NewDraft(); SetStatus(coop_shop::kStatusInfo, "A new point"); return;
    case kExtraSwitch: SwitchExtra(); return;
    default: return;
    }
}

void Close(const char* why) {
    if (!open) return;
    if (typing != Field::None) EndEdit();
    open = false;
    published = false;
    overlay::Hide();
    overlay::SetPointer(false, 0, 0);
    InterlockedExchange(&shop::foreignPanel, 0);
    focusrate::PanelHolds(16, false);
    focusrate::padhold::SwallowHeld();
    Line("closed (%s) after %lu s", why, static_cast<unsigned long>((GetTickCount() - openedAt) / 1000));
}
void CloseForOther(const char* why) { Close(why); }
bool Available() { return installed; }
void Open(DWORD now) {
    if (shop::open) shop::Close("the spawn editor opened", coop_shop::GateOut::Open, false);
    if (debugmenu::open) debugmenu::Close("the spawn editor opened");
    if (browser::open) browser::Close("the spawn editor opened");
    ReadInfo(now, true);
    LoadFile("opened");
    ReadExtraSwitch();
    if (draft.id.empty() && !Editing()) NewDraft();
    open = true;
    openedAt = now;
    published = false;
    input.Reset();
    // Space or a click that opened it from the debug menu acts only once let go
    input.use.was = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
    input.click.was = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    InterlockedExchange(&shop::foreignPanel, 1);
    focusrate::PanelHolds(16, true);
    InterlockedIncrement(&opens);
    drawCheckDone = false;
    framesAtOpen = InterlockedCompareExchange(&overlay::panelFrames, 0, 0);
    if (!infoOk) SetStatus(coop_shop::kStatusBad, "The randomizer half is not ready (DS2RandomizerObserver)");
    else if (fileBad) SetStatus(coop_shop::kStatusBad, "DS2ExtraSpawns.tsv has a line the randomizer refuses: fix it, then R");
    else if (!(info.flags & ::ds2::kSpawnEditorSelection)) SetStatus(coop_shop::kStatusInfo, "The randomizer is off: points are saved, they fire once it is on");
    Line("opened (level %s, %zu lines in the file, overlay %s)", info.level[0] ? info.level : "?", fileLines.size(), overlay::ready ? "ready" : "NOT READY");
}
bool OpenFromDebug() {
    if (!installed) return false;
    Open(GetTickCount());
    return true;
}
void TickInner() {
    const DWORD now = GetTickCount();
    const bool focused = necro::GameWindowFocused();
    auto down = [&](int vk) { return focused && vk && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    const bool keyDown = down(key);
    if (typing == Field::None) {
        if (toggleEdge.Pressed(keyDown)) {
            if (open) Close("its key");
            else Open(now);
        }
    } else {
        toggleEdge.was = keyDown;
    }
    if (!open) {
        if (InterlockedCompareExchange(&focusrate::panelHolds, 0, 0) & 16) focusrate::PanelHolds(16, false);
        return;
    }
    if (!drawCheckDone && now - openedAt >= 1000) {
        drawCheckDone = true;
        if (InterlockedCompareExchange(&overlay::panelFrames, 0, 0) == framesAtOpen) { Close("nothing drawn: the input goes back to the game"); return; }
    }
    if (debugmenu::open || shop::open || browser::open) { Close("another panel opened"); return; }
    ReadInfo(now, false);
    FileTick(now);
    BuildShown();
    if (typing != Field::None) {
        EditTick(now, focused);
        PublishView(now);
        return;
    }
    const panelinput::Frame f = input.Read(now, focused);
    if (f.back) { Close("the pad's B"); return; }
    if (f.tab >= 0 && f.tab < kTabCount) tab = f.tab;
    if (f.left) tab = (tab + kTabCount - 1) % kTabCount;
    if (f.right) tab = (tab + 1) % kTabCount;
    const int count = RowCount(tab);
    if (f.up) row[tab] = (row[tab] - 1 + count) % count;
    if (f.down) row[tab] = (row[tab] + 1) % count;
    if (f.scroll) row[tab] = std::clamp(row[tab] + f.scroll, 0, count - 1);
    const bool fast = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    if (tab == kPlace && (f.pageUp || f.pageDown) && PlaceRowAvailable(row[kPlace])) Step(f.pageDown ? 1 : -1, fast);
    if (tab == kPoints && (f.pageUp || f.pageDown)) row[tab] = std::clamp(row[tab] + (f.pageDown ? kRowsShown : -kRowsShown), 0, count - 1);
    if (f.hoverRow >= 0 && top[tab] + f.hoverRow < count) row[tab] = top[tab] + f.hoverRow;
    bool use = f.use;
    if (f.clickRow >= 0 && top[tab] + f.clickRow < count) {
        const int r = top[tab] + f.clickRow;
        if (r == row[tab]) use = true;
        else row[tab] = r;
    }
    if (refreshEdge.Pressed(down('R')) || f.refresh) { LoadFile("R"); SetStatus(fileBad ? coop_shop::kStatusBad : coop_shop::kStatusInfo, "%s", fileBad ? "The file still has a bad line" : "File read again"); }
    if (use) Use(now);
    PublishView(now);
}
int TickFilter(unsigned code) {
    InterlockedIncrement(&faults);
    gate::Event("spawn editor FAULT tick code %08X", code);
    return EXCEPTION_EXECUTE_HANDLER;
}
// Game thread, from coop::Poll.
void Tick() {
    if (!installed) return;
    __try {
        TickInner();
    } __except (TickFilter(GetExceptionCode())) {
        if (InterlockedCompareExchange(&faults, 0, 0) >= 5) {
            installed = false;
            open = false;
            overlay::Hide();
            overlay::SetPointer(false, 0, 0);
            InterlockedExchange(&shop::foreignPanel, 0);
            focusrate::PanelHolds(16, false);
            gate::Event("spawn editor: five faulted ticks, switched off for the session");
        }
    }
}

// ---------------------------------------------------------------- 0.1.3.415: the zones on the screen
// Each point of this level as a ring on the floor at its radius (overlay kMarkSpawnZone),
// [SpawnEditor] ShowZones (spawn_editor.h). Added to the waypoints by marks::Tick.
int showZones = ::ds2::spawnedit::kZonesAlways;
volatile LONG zonesShownTicks = 0;
bool ZonesWanted() { return installed && showZones != ::ds2::spawnedit::kZonesOff; }
// Game thread, from marks::Tick.
void AddZones(overlay::Marks& out, const float self[3], bool selfValid) {
    if (!ZonesWanted() || !selfValid) { InterlockedExchange(&overlay::spawnZonesUnderPanel, 0); return; }
    const DWORD now = GetTickCount();
    // open, TickInner keeps the file and the states fresh; closed, they are read here (not again
    // when the randomizer's exports were looked for and are missing)
    if (!open && (infoFn || !lookAt)) {
        ReadInfo(now, false);
        FileTick(now);
    }
    const bool extraOn = infoOk && (info.flags & ::ds2::kSpawnEditorExtraOn) != 0;
    InterlockedExchange(&overlay::spawnZonesUnderPanel, open && showZones != ::ds2::spawnedit::kZonesOff ? 1 : 0);
    if (!::ds2::spawnedit::zonesShown(showZones, open, extraOn) || fileLines.empty()) return;
    const std::string level = Level();
    const bool statesFit = infoOk && pointStates.size() == AreaCount() && static_cast<uint32_t>(AreaCount()) == info.areaPoints;
    struct Near { size_t line, area; float d2; };
    Near nearest[::ds2::spawnedit::kZonesMax]{};
    int count = 0;
    size_t area = 0;
    const float range2 = ::ds2::spawnedit::kZoneRange * ::ds2::spawnedit::kZoneRange;
    for (size_t i = 0; i < fileLines.size(); ++i) {
        const auto& l = fileLines[i];
        if (l.type != ::ds2::ExtraSpawnLine::Type::Area) continue;
        const size_t at = area++;
        if (!::ds2::extraLevelMatches(l.rule.level, level)) continue;
        const float dx = l.rule.position[0] - self[0], dy = l.rule.position[1] - self[1], dz = l.rule.position[2] - self[2];
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (!(d2 <= range2)) continue;
        if (count == ::ds2::spawnedit::kZonesMax && d2 >= nearest[count - 1].d2) continue;
        int slot = count < ::ds2::spawnedit::kZonesMax ? count++ : count - 1;
        while (slot > 0 && nearest[slot - 1].d2 > d2) { nearest[slot] = nearest[slot - 1]; --slot; }
        nearest[slot] = Near{i, at, d2};
    }
    for (int k = 0; k < count && out.count < static_cast<int>(std::size(out.m)); ++k) {
        const auto& l = fileLines[nearest[k].line];
        const char state = statesFit && nearest[k].area < pointStates.size() ? pointStates[nearest[k].area] : '?';
        const uint32_t color = ::ds2::spawnedit::zoneColor(state);
        if (!color) continue;
        overlay::Mark& m = out.m[out.count++];
        m = overlay::Mark{};
        std::memcpy(m.pos, l.rule.position, sizeof(m.pos));
        m.color = color;
        m.kind = overlay::kMarkSpawnZone;
        m.radius = l.radius;
        m.pulse = ::ds2::spawnedit::zonePulses(state);
        std::snprintf(m.text, sizeof(m.text), "%s%s%s", l.rule.id.c_str(), l.rule.id.empty() ? "" : " ", l.rule.kind.c_str());
        for (char* c = m.text; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = static_cast<char>(*c - 'a' + 'A');
        std::snprintf(m.sub, sizeof(m.sub), "%.0f M %s", std::sqrt(nearest[k].d2), ::ds2::spawnedit::zoneStateText(state));
    }
    if (count) InterlockedIncrement(&zonesShownTicks);
}

void Install(FILE* log, const std::string& iniPath) {
    ini = iniPath;
    logOut = log;
    enabled = GetPrivateProfileIntA("SpawnEditor", "Enabled", 1, ini.c_str()) != 0;
    if (!enabled) { std::fprintf(log, "spawn editor off ([SpawnEditor] Enabled=0)\n"); return; }
    key = GetPrivateProfileIntA("SpawnEditor", "Key", VK_DIVIDE, ini.c_str());
    showZones = ::ds2::spawnedit::clampZonesSetting(static_cast<int>(GetPrivateProfileIntA("SpawnEditor", "ShowZones", ::ds2::spawnedit::kZonesAlways, ini.c_str())));   // 0.1.3.415
    if (key < 0 || key > 255) key = 0;
    char name[32] = "";
    if (key) {
        UINT scan = MapVirtualKeyA(static_cast<UINT>(key), MAPVK_VK_TO_VSC);
        if (key == VK_DIVIDE) scan = 0x35 | 0x100;   // the numpad's / is the extended /
        if (!scan || !GetKeyNameTextA(static_cast<LONG>((scan & 0xFF) << 16 | ((scan & 0x100) ? 1 << 24 : 0)), name, sizeof(name)))
            std::snprintf(name, sizeof(name), "KEY %d", key);
    } else {
        std::snprintf(name, sizeof(name), "%s", "DEBUG MENU");
    }
    std::snprintf(keyLabel, sizeof(keyLabel), "%s", coop_browser::CleanText(name, 12).c_str());
    for (char* c = keyLabel; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = static_cast<char>(*c - 'a' + 'A');
    if (!overlay::ready) overlay::Install(log, ini);
    installed = overlay::ready;
    if (installed && key) focusrate::HideKeyFromGame(key);
    std::fprintf(log, "spawn editor %s: key %d%s (also the debug menu's TEST tab), zones on the screen %d (0 never, 1 with the editor, 2 also while playing)\n",
                 installed ? "on" : "OFF (the overlay did not install)", key, key ? "" : " (no key)", showZones);
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    const LONG values[] = {open ? 1 : 0, opens, saves, saveFailures, removes, tests, fires, rearms, refusedFiles, faults};
    static LONG last[sizeof(values) / sizeof(values[0])] = {-1};
    if (std::memcmp(last, values, sizeof(values)) == 0) return;
    std::memcpy(last, values, sizeof(values));
    std::fprintf(log, "spawn editor open=%ld opens=%ld saves=%ld save_failures=%ld removes=%ld tests=%ld fires=%ld rearms=%ld refused_files=%ld faults=%ld\n",
                 values[0], values[1], values[2], values[3], values[4], values[5], values[6], values[7], values[8], values[9]);
}
}  // namespace spawnedit
