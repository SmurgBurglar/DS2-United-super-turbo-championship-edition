// Dead Space 2 United by Richard Hafer.
// Optional local DS3 asset pack. The two meshes are stored in painter's order.
#include "coop_ds3_weapons.h"
namespace specials {
using coop_turret::V3;
struct Triangle { float xy[6]; uint32_t color; };
struct Model { uint32_t count; Triangle tris[4096]; };
static_assert(sizeof(Triangle) == 28);
Model models[3]{};
bool available = false;
coop_ds3::State state;
const char* Name(int slot) { return slot == 1 ? "The Devil Horns" : "Bolas Gun"; }
struct View {
    int slot = 0, count = 0;
    float ready = 0;
    DWORD flash = 0;
    V3 points[5]{}; // optional rebound and up to four contacts
};
SRWLOCK viewLock = SRWLOCK_INIT;
View shared{};
volatile LONG visible = 0;
bool ReadPack(FILE* file) {
    char magic[4];
    if (std::fread(magic, 1, 4, file) != 4 || std::memcmp(magic, "D3W2", 4)) return false;
    for (int i = 1; i <= 2; ++i) {
        Model& m = models[i];
        if (!std::fread(&m.count, 4, 1, file) || !m.count || m.count > std::size(m.tris)) return false;
        if (std::fread(m.tris, sizeof(Triangle), m.count, file) != m.count) return false;
        for (uint32_t j = 0; j < m.count; ++j)
            for (float v : m.tris[j].xy) if (!(std::fabs(v) <= 1)) return false;
    }
    return std::fgetc(file) == EOF;
}
void Load(const std::string& ini, FILE* log) {
    const std::string path = ini.substr(0, ini.find_last_of("\\/") + 1) + "DS3Weapons.bin";
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "rb") || !file) return;
    available = ReadPack(file);
    std::fclose(file);
    std::fprintf(log, "DS3 special weapons: %s\n", available ? "loaded" : "invalid pack");
}
}
