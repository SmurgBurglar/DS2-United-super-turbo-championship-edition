// Dead Space 2 United by Richard Hafer.
// 0.1.3.409: what the co-op half's Spawn Editor overlay asks the randomizer half (observer.cpp,
// the DS2Randomizer_SpawnEditor* exports). Plain data, the same layout in both halves.
#pragma once
#include <cstdint>

namespace ds2 {
constexpr uint32_t kSpawnEditorApiVersion = 1;
enum SpawnEditorFlags : uint32_t {
    kSpawnEditorExtraOn = 1,        // [DS2Randomizer] ExtraSpawns is in use now
    kSpawnEditorSelection = 2,      // the randomizer's selection hook is in (Enabled=1 at start)
    kSpawnEditorClient = 4,         // a co-op client: the host spawns, this game does not
    kSpawnEditorFileLoaded = 8,     // DS2ExtraSpawns.tsv was read and accepted
    kSpawnEditorFileRejected = 16,  // the last read refused the file (it is malformed)
    kSpawnEditorPlayer = 32,        // position/forward are Isaac's now
    kSpawnEditorMoreEnemies = 64,   // MoreEnemies is on (multiply=1 means something)
};
struct SpawnEditorInfo {
    uint32_t size;              // sizeof(SpawnEditorInfo), set by the caller
    uint32_t version;           // kSpawnEditorApiVersion
    uint32_t flags;
    uint32_t seed;
    uint32_t areaPoints;        // points in the loaded file (every level)
    uint32_t loadSerial;        // grows each time the file is read and accepted
    float position[3];
    float forward[3];
    char path[260];             // DS2ExtraSpawns.tsv
    char level[64];             // the level stream being played, "" when unknown
    char lastTest[160];         // what the last test spawn did
};
// DS2Randomizer_SpawnEditorState: one character per area point, in file order
//   F fired, A armed (waiting for the player), P activated with a delay, O not there in this
//   run (its chance), L another level, W waiting (for the player / an activation)
}  // namespace ds2
