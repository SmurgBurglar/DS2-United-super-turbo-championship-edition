// Dead Space 2 United by Richard Hafer.
// 0.1.3.409: the Spawn Editor's model (src/spawn_editor.h).
#include "../src/spawn_editor.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace ds2;
using namespace ds2::spawnedit;

int main() {
    // placing: at the feet faces where Isaac faces, ahead faces back at him
    {
        const float pos[3] = {10, 2, -5}, fwd[3] = {0, 0.3f, 2};   // looking along +z, a bit up
        float spot[3]; float yaw = 0;
        placeFrom(pos, fwd, 0, spot, yaw);
        assert(spot[0] == 10 && spot[1] == 2 && spot[2] == -5 && std::fabs(yaw) < 1e-3f);
        placeFrom(pos, fwd, 4, spot, yaw);
        assert(std::fabs(spot[2] - (-1)) < 1e-4f && spot[1] == 2 && std::fabs(std::fabs(yaw) - 180) < 1e-3f);
        const float east[3] = {1, 0, 0};
        placeFrom(pos, east, 2, spot, yaw);
        assert(std::fabs(spot[0] - 12) < 1e-4f && std::fabs(yaw - (-90)) < 1e-3f);
        const float none[3] = {0, 1, 0};   // straight up: no horizontal direction, +z
        placeFrom(pos, none, 2, spot, yaw);
        assert(std::fabs(spot[2] - (-3)) < 1e-4f);
    }
    // names
    assert(freeId({}) == "p1" && freeId({"p1", "p2", "p4"}) == "p3");
    {
        std::vector<std::string> ids; std::string why;
        assert(parseIdList(" a, b ,c", ids, why) && ids.size() == 3 && ids[2] == "c");
        assert(parseIdList("", ids, why) && ids.empty());
        assert(!parseIdList("a,a", ids, why) && !why.empty());
        assert(!parseIdList("a-b", ids, why));
        assert(!parseIdList("a,b,c,d,e,f,g,h,i", ids, why));
        assert(joinIds({"x", "y"}) == "x,y");
    }
    const float spot[3] = {1.5f, -2.25f, 300.f};
    std::vector<ExtraSpawnLine> lines;
    assert(parseExtraSpawnLines(std::string(kExtraSpawnsHeaderOld) + "\n# my note\n35CAAF64-AB812255-44455257-38343145\tZombie\t1\t100\n", lines));
    // a plain point: near, one Slasher, this level
    {
        Draft d; d.kind = "Slasher"; d.id = "door";
        ExtraSpawnLine line; std::string why;
        assert(buildLine(d, spot, 90.4f, "level_04", line, why));
        assert(line.rule.level == "level_04" && line.rule.kind == "Slasher" && line.rule.yaw == 90.0f && line.radius == 10.0f);
        assert(putLine(lines, line, SIZE_MAX, why));
        // the same name again on this level is refused, on another level it is fine
        assert(!putLine(lines, line, SIZE_MAX, why) && why.find("taken") != std::string::npos);
        ExtraSpawnLine other = line; other.rule.level = "level_05";
        assert(putLine(lines, other, SIZE_MAX, why));
    }
    // a chained, random, multiplied point with a delay and a chance
    {
        Draft d; d.choice = KindChoice::Random; d.pick = {"Lurker", "Puker"}; d.count = 3; d.multiply = true; d.chance = 40;
        d.trigger = ExtraTrigger::Chain; d.id = "wave"; d.delayMs = 1500;
        ExtraSpawnLine line; std::string why;
        assert(buildLine(d, spot, 0, "level_04", line, why));
        assert(line.rule.random() && line.rule.pick.size() == 2 && line.rule.multiply && line.rule.chance == 40 && line.rule.delayMs == 1500);
        assert(putLine(lines, line, SIZE_MAX, why));
        // the door now activates it: edit the door in place
        Draft door = draftFrom(lines[2]);
        assert(door.keepSpot && door.kind == "Slasher" && door.id == "door" && door.thisLevel);
        door.choice = KindChoice::None;
        door.activate = {"wave"};
        ExtraSpawnLine edited;
        assert(buildLine(door, door.position, door.yaw, "level_04", edited, why));
        assert(putLine(lines, edited, 2, why));
        assert(!lines[2].rule.spawns() && lines[2].rule.activate[0] == "wave");
    }
    // refusals
    {
        ExtraSpawnLine line; std::string why;
        Draft none; none.choice = KindChoice::None;
        assert(!buildLine(none, spot, 0, "l", line, why));
        Draft chain; chain.kind = "Zombie"; chain.trigger = ExtraTrigger::Armed;
        assert(!buildLine(chain, spot, 0, "l", line, why));
        Draft self; self.kind = "Zombie"; self.id = "a"; self.activate = {"a"};
        assert(!buildLine(self, spot, 0, "l", line, why));
        Draft noKind;
        assert(!buildLine(noKind, spot, 0, "l", line, why));
        Draft level; level.kind = "Zombie";
        assert(!buildLine(level, spot, 0, "", line, why));
        level.thisLevel = false;
        assert(buildLine(level, spot, 0, "", line, why) && line.rule.level.empty());
        const float bad[3] = {NAN, 0, 0};
        assert(!buildLine(level, bad, 0, "l", line, why));
        Draft radius; radius.kind = "Zombie"; radius.radius = 500;
        assert(!buildLine(radius, spot, 0, "l", line, why));
    }
    // the file round trip keeps the note and the spawner row, writes the new header
    {
        const std::string text = formatExtraSpawnLines(lines);
        assert(text.rfind(kExtraSpawnsHeader, 0) == 0 && text.find("# my note") != std::string::npos);
        std::vector<ExtraSpawnLine> back;
        assert(parseExtraSpawnLines(text, back) && back.size() == lines.size());
        ExtraSpawnRules rules; ExtraAreaRules areas;
        assert(parseExtraSpawns(text, rules, &areas) && areas.size() == 3 && extraSpawnCount(rules) == 1);
        assert(idsOn(back, "level_04").size() == 2 && idsOn(back, "LEVEL_05").size() == 1);
    }
    // removing the activated point leaves the door naming it
    {
        unsigned orphans = 9; std::string why;
        assert(removeLine(lines, 4, orphans, why) && orphans == 1);
        assert(!removeLine(lines, 1, orphans, why));   // the note is not a point
        assert(!removeLine(lines, 99, orphans, why));
    }
    // describe
    {
        ExtraSpawnLine l; l.type = ExtraSpawnLine::Type::Area; l.rule.kind = "random"; l.rule.count = 2; l.rule.multiply = true;
        assert(describe(l) == "RANDOM x2+");
        l.rule.pick = {"Lurker", "Puker"};
        assert(describe(l) == "RANDOM Lurker/Puker x2+");
        l.rule.kind = "none";
        assert(describe(l) == "NO ENEMY");
    }
    // an empty file reads as no lines; a file without the header is refused
    {
        std::vector<ExtraSpawnLine> got(3);
        assert(parseFileText("", got) && got.empty());
        assert(parseFileText(" \r\n\n", got) && got.empty());
        assert(!parseFileText("x\ty\n", got));
        assert(parseFileText(std::string(kExtraSpawnsHeader) + "\n# note\n", got) && got.size() == 1);
    }
    // 0.1.3.415: the zones on the screen
    {
        assert(!zonesShown(kZonesOff, true, true));
        assert(zonesShown(kZonesWithEditor, true, false) && !zonesShown(kZonesWithEditor, false, true));
        assert(zonesShown(kZonesAlways, false, true) && !zonesShown(kZonesAlways, false, false) && zonesShown(kZonesAlways, true, false));
        assert(clampZonesSetting(-1) == kZonesAlways && clampZonesSetting(3) == kZonesAlways && clampZonesSetting(1) == kZonesWithEditor);
        assert(zoneColor('L') == 0);   // another level: not drawn
        for (const char s : {'F', 'A', 'P', 'O', 'W', '?'}) assert(zoneColor(s) >> 24 == 0xFF);
        assert(zoneColor('A') == zoneColor('W') && zoneColor('F') != zoneColor('A'));
        assert(zonePulses('A') && zonePulses('W') && zonePulses('P') && !zonePulses('F') && !zonePulses('O'));
        assert(std::string(zoneStateText('F')) == "FIRED" && std::string(zoneStateText('?')).empty());
    }
    std::puts("Spawn editor model passed: placing, names, build, edit, refusals, file round trip, remove, zones");
    return 0;
}
