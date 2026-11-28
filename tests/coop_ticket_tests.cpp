// Dead Space 2 United by Richard Hafer.
// Join tickets: src/coop_ticket.h against tools/master_server/master_server.py make_ticket.
#include "../src/coop_ticket.h"

#include <cassert>
#include <cstdio>
#include <string>

using namespace coop_ticket;

static void Hashes() {
    uint8_t d[32];
    Sha256 s;
    s.Final(d);
    assert(Hex(d, 32) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");   // ""
    Sha256 t;
    t.Update("abc", 3);
    t.Final(d);
    assert(Hex(d, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::string million(1000000, 'a');
    Sha256 m;
    m.Update(million.data(), million.size());
    m.Final(d);
    assert(Hex(d, 32) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    // RFC 4231 test case 2
    HmacSha256("Jefe", "what do ya want for nothing?", d);
    assert(Hex(d, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    // a key longer than the block (RFC 4231 test case 6)
    HmacSha256(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First", d);
    assert(Hex(d, 32) == "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
    std::printf("hashes ok\n");
}

static void Tickets() {
    // the vector tests/test_master_server.py pins: make_ticket("secret-token", "0123456789abcdef", "203.0.113.7", 1700000000, "a1b2c3d4")
    const std::string t = "v1.0123456789abcdef.1700000000.a1b2c3d4.203.0.113.7.97a323959fe4156421250f20a0a8590c";
    const uint8_t from[4] = {203, 0, 113, 7}, other[4] = {198, 51, 100, 9};
    assert(Check(t, "0123456789abcdef", "secret-token", from, 1700000000) == Verdict::Ok);
    assert(Check(t, "0123456789abcdef", "secret-token", from, 1700000000 + 599) == Verdict::Ok);
    assert(Check(t, "0123456789abcdef", "secret-token", from, 1700000000 - 599) == Verdict::Ok);       // a host clock behind
    assert(Check(t, "0123456789abcdef", "secret-token", from, 1700000000 + 601) == Verdict::Stale);
    assert(Check(t, "0123456789abcdef", "secret-token", other, 1700000000) == Verdict::OtherAddress);   // stolen
    assert(Check(t, "0123456789abcdef", "another-token", from, 1700000000) == Verdict::BadMac);         // another listing's secret
    assert(Check(t, "fedcba9876543210", "secret-token", from, 1700000000) == Verdict::OtherListing);
    // a joiner behind the host's own router: its ticket names the host's public address (203.0.113.7
    // here) and its packets come from the home network
    const uint8_t lan[4] = {192, 168, 1, 3}, lan10[4] = {10, 0, 0, 5}, lan172[4] = {172, 20, 1, 1}, notLan172[4] = {172, 32, 1, 1}, cgnat[4] = {100, 64, 0, 9};
    const uint8_t hostPublic[4] = {203, 0, 113, 7}, otherPublic[4] = {198, 51, 100, 1};
    assert(Check(t, "0123456789abcdef", "secret-token", lan, 1700000000, hostPublic) == Verdict::Ok);
    assert(Check(t, "0123456789abcdef", "secret-token", lan10, 1700000000, hostPublic) == Verdict::Ok);
    assert(Check(t, "0123456789abcdef", "secret-token", lan172, 1700000000, hostPublic) == Verdict::Ok);
    assert(Check(t, "0123456789abcdef", "secret-token", notLan172, 1700000000, hostPublic) == Verdict::OtherAddress);
    assert(Check(t, "0123456789abcdef", "secret-token", cgnat, 1700000000, hostPublic) == Verdict::OtherAddress);
    assert(Check(t, "0123456789abcdef", "secret-token", lan, 1700000000) == Verdict::OtherAddress);               // host's address unknown
    assert(Check(t, "0123456789abcdef", "secret-token", lan, 1700000000, otherPublic) == Verdict::OtherAddress);  // issued to another router
    assert(Check(t, "0123456789abcdef", "secret-token", other, 1700000000, hostPublic) == Verdict::OtherAddress); // still stolen from the internet
    assert(Check(t, "0123456789abcdef", "another-token", lan, 1700000000, hostPublic) == Verdict::BadMac);
    assert(Check(t, "0123456789abcdef", "secret-token", lan, 1700000000 + 601, hostPublic) == Verdict::Stale);
    // any change breaks the mac
    std::string forged = t;
    forged.replace(forged.find("203.0.113.7"), 11, "198.51.100.9");
    assert(Check(forged, "0123456789abcdef", "secret-token", other, 1700000000) == Verdict::BadMac);
    std::string later = t;
    later.replace(later.find("1700000000"), 10, "1700009999");
    assert(Check(later, "0123456789abcdef", "secret-token", from, 1700009999) == Verdict::BadMac);
    // rubbish
    for (const char* bad : {"", "v1", "v1.0123456789abcdef.1700000000.a1b2c3d4.203.0.113.7.97a3", "v2.0123456789abcdef.1700000000.a1b2c3d4.203.0.113.7.97a323959fe4156421250f20a0a8590c",
                            "v1.0123456789abcdef.17000000x0.a1b2c3d4.203.0.113.7.97a323959fe4156421250f20a0a8590c",
                            "v1.0123456789abcdef.1700000000.a1b2c3d4.203.0.113.97a323959fe4156421250f20a0a8590c",
                            "v1.0123456789abcdef.1700000000.a1b2c3d4.300.0.113.7.97a323959fe4156421250f20a0a8590c",
                            "V1.0123456789ABCDEF.1700000000.a1b2c3d4.203.0.113.7.97a323959fe4156421250f20a0a8590c"})
        assert(Check(bad, "0123456789abcdef", "secret-token", from, 1700000000) != Verdict::Ok);
    std::printf("tickets ok\n");
}

int main(int argc, char** argv) {
    Hashes();
    Tickets();
    // tests/test_master_server.py can hand fresh tickets in: <ticket> <id> <token> <a.b.c.d> <now>
    if (argc == 6) {
        uint8_t ip[4];
        assert(ParseIpv4(argv[4], ip));
        const Verdict v = Check(argv[1], argv[2], argv[3], ip, std::atoll(argv[5]));
        std::printf("live ticket: %s\n", VerdictName(v));
        return v == Verdict::Ok ? 0 : 1;
    }
    std::printf("ticket tests passed\n");
    return 0;
}
