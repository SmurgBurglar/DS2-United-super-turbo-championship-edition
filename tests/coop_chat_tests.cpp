// Dead Space 2 United by Richard Hafer.
// Text chat (src/coop_chat.h).
#include "../src/coop_chat.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace coop_chat;

int main() {
    char out[64];
    Clean("  hello \t  there  ", out, sizeof(out));
    assert(std::strcmp(out, "hello there") == 0);
    Clean("bad\x01\x7F\xC3\xA9 chars", out, sizeof(out));
    assert(std::strcmp(out, "bad chars") == 0);
    Clean("", out, sizeof(out));
    assert(out[0] == 0);
    char small[6];
    Clean("abcdefghij", small, sizeof(small));
    assert(std::strcmp(small, "abcde") == 0);

    Packet p = Make(0x1234, 1, "Isaac", "  on my way  ");
    assert(Valid(p) && std::strcmp(p.name, "Isaac") == 0 && std::strcmp(p.text, "on my way") == 0);
    Packet empty = Make(0x1234, 2, "Isaac", "   ");
    assert(!Valid(empty));                       // nothing to say
    Packet noToken = Make(0, 3, "Isaac", "hi");
    assert(!Valid(noToken));
    Packet broken = p;
    std::memset(broken.text, 'x', sizeof(broken.text));   // no end
    assert(!Valid(broken));
    char longText[300];
    std::memset(longText, 'y', sizeof(longText) - 1);
    longText[sizeof(longText) - 1] = 0;
    Packet longOne = Make(7, 1, "N", longText);
    assert(Valid(longOne) && std::strlen(longOne.text) == kTextBytes - 1);

    Seen seen;
    assert(seen.Check(1, 1) && !seen.Check(1, 1) && seen.Check(1, 2) && seen.Check(2, 1));
    for (uint32_t i = 10; i < 200; ++i) seen.Check(5, i);
    assert(seen.Check(1, 1));   // long gone from the window: shown again (never happens in practice)

    History h;
    for (int i = 0; i < 10; ++i) {
        char t[8];
        std::snprintf(t, sizeof(t), "m%d", i);
        h.Add("A", t, 0xFFFFFFFFu, 100u + static_cast<uint32_t>(i));
    }
    assert(h.count == History::kLines && std::strcmp(h.line[0], "A: m2") == 0 && std::strcmp(h.line[7], "A: m9") == 0 && h.at[7] == 109);
    assert(NameColor("Isaac") == NameColor("Isaac"));
    std::printf("chat tests passed\n");
    return 0;
}
