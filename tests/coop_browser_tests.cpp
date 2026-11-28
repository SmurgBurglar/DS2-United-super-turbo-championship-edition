// Dead Space 2 United by Richard Hafer.
// The in-game server browser's pure logic (src/coop_browser.h): the directory URL rules,
// the JSON reader, the listing, join and registration answers, invite codes and the
// text entry. The answers below are what tools/master_server/master_server.py sends.
// An optional argument names a file of real answers (tests/browser_live_check.py writes
// one): KIND<TAB>JSON lines, checked the same way.
#include "../src/coop_browser.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <string>

using namespace coop_browser;

static void Urls() {
    Url u;
    std::string why;
    assert(ParseMasterUrl("https://ds2.example.org", u, why) && u.secure && u.host == "ds2.example.org" && u.port == 443 && u.path.empty() && !u.local);
    assert(ParseMasterUrl("  https://ds2.example.org:8443/dir/ ", u, why) && u.port == 8443 && u.path == "/dir");
    assert(ParseMasterUrl("HTTP://127.0.0.1:8787", u, why) && !u.secure && u.port == 8787 && u.local);
    // the shipped default
    assert(ParseMasterUrl("https://ds2-master.duckdns.org", u, why) && u.secure && u.port == 443 && !u.local && u.host == "ds2-master.duckdns.org" && u.path.empty());
    assert(ParseMasterUrl("http://localhost:8787/", u, why) && u.local);
    assert(ParseMasterUrl("http://192.168.1.20:8787", u, why) && u.local);
    assert(ParseMasterUrl("http://100.101.102.103:8787", u, why) && u.local);   // Tailscale / CGNAT
    assert(ParseMasterUrl("http://[::1]:8787", u, why) && u.local && u.host == "::1");
    // plain http to the internet: refused (passwords would travel unencrypted)
    assert(!ParseMasterUrl("http://ds2.example.org", u, why) && why.find("https") != std::string::npos);
    assert(!ParseMasterUrl("http://8.8.8.8:8787", u, why));
    assert(!ParseMasterUrl("ftp://ds2.example.org", u, why));
    assert(!ParseMasterUrl("https://user:pw@ds2.example.org", u, why));
    assert(!ParseMasterUrl("https://ds2.example.org/?x=1", u, why));
    assert(!ParseMasterUrl("https://ds2.example.org#top", u, why));
    assert(!ParseMasterUrl("https://ds2.example.org:0", u, why));
    assert(!ParseMasterUrl("https://ds2.example.org:65536", u, why));
    assert(!ParseMasterUrl("https://ds2.example.org:", u, why));
    assert(!ParseMasterUrl("https://ds2.example.org:12a", u, why));
    assert(!ParseMasterUrl("https:///path", u, why));
    assert(!ParseMasterUrl("https://ds2 example.org", u, why));
    assert(!ParseMasterUrl("", u, why) && why.find("No directory") != std::string::npos);
    std::printf("urls ok\n");
}

static void Addresses() {
    uint8_t a[4];
    assert(ParseIpv4("1.2.3.4", a) && a[0] == 1 && a[3] == 4);
    assert(ParseIpv4("255.255.255.255", a));
    assert(!ParseIpv4("256.1.1.1", a) && !ParseIpv4("1.2.3", a) && !ParseIpv4("1.2.3.4.5", a) && !ParseIpv4("1.2.3.4 ", a) && !ParseIpv4("01234.1.1.1", a) &&
           !ParseIpv4("", a) && !ParseIpv4("a.b.c.d", a) && !ParseIpv4("1..2.3", a));
    const char* notGlobal[] = {"10.0.0.1", "127.0.0.1", "172.16.0.1", "172.31.255.255", "192.168.0.1", "169.254.1.1", "100.64.0.1", "100.127.255.255",
                               "0.1.2.3", "192.0.2.5", "198.51.100.7", "203.0.113.9", "198.18.0.1", "224.0.0.1", "240.0.0.1", "255.255.255.255"};
    for (const char* t : notGlobal) { assert(ParseIpv4(t, a)); assert(!IsGlobal(a)); }
    const char* global[] = {"8.8.8.8", "1.1.1.1", "172.32.0.1", "100.128.0.1", "192.169.0.1", "93.184.216.34"};
    for (const char* t : global) { assert(ParseIpv4(t, a)); assert(IsGlobal(a)); }
    assert(ParseIpv4("0.0.0.0", a) && CannotHost(a));
    assert(ParseIpv4("239.1.1.1", a) && CannotHost(a));
    assert(ParseIpv4("250.1.1.1", a) && CannotHost(a));
    assert(ParseIpv4("10.0.0.1", a) && !CannotHost(a));
    std::printf("addresses ok\n");
}

static void JsonReading() {
    Json j;
    assert(ParseJsonObject("{\"a\":1,\"b\":[true,false,null],\"c\":\"x\\\"y\\u0041\\u00e9\"}", j));
    long long n = 0;
    assert(AsInt(j.Get("a"), n) && n == 1);
    assert(j.Get("b")->items.size() == 3 && j.Get("b")->items[2].type == Json::Type::Null);
    assert(AsText(j.Get("c"), 64) == "x\"yA?");
    assert(ParseJsonObject(" { } ", j) && j.members.empty());
    assert(!ParseJsonObject("[]", j));                 // an object is expected
    assert(!ParseJsonObject("{\"a\":1", j));
    assert(!ParseJsonObject("{\"a\":1}x", j));
    assert(!ParseJsonObject("{\"a\":01e}", j));
    assert(!ParseJsonObject("{\"a\":\"\x01\"}", j));
    assert(!ParseJsonObject("{\"a\":tru}", j));
    assert(!ParseJsonObject("{\"a\":\"\\q\"}", j));
    std::string deep = "{\"a\":";
    for (int i = 0; i < 40; ++i) deep += "[";
    for (int i = 0; i < 40; ++i) deep += "]";
    deep += "}";
    assert(!ParseJsonObject(deep, j));                 // depth limit
    assert(!ParseJsonObject(std::string(kMaxResponse + 1, ' '), j));
    // text: control characters and newlines become one space, non-ASCII a '?'
    assert(CleanText("  a\tb\r\n\x01 c  ", 64) == "a b c");
    assert(CleanText("Isaac\xc3\xa9s game", 64) == "Isaac?s game");
    assert(CleanText("abcdef", 3) == "abc");
    assert(JsonEscape("a\"b\\c\n\x01") == "a\\\"b\\\\c\\n\\u0001");
    std::printf("json ok\n");
}

static void Listing() {
    // master_server.py's listing, plus rows a hostile directory might send
    const std::string body =
        "{\"servers\":["
        "{\"id\":\"0123456789abcdef\",\"name\":\"Ishimura crew\",\"build\":\"DS2 United 0.1.2\",\"players\":2,\"max_players\":4,\"protected\":true},"
        "{\"id\":\"fedcba9876543210\",\"name\":\"open\\ngame\",\"build\":\"x\",\"players\":1,\"max_players\":2,\"protected\":false},"
        "{\"id\":\"NOTHEX0000000000\",\"name\":\"bad id\"},"
        "{\"id\":\"1111111111111111\",\"players\":\"two\"},"
        "{\"id\":\"2222222222222222\",\"name\":\"" + std::string(300, 'N') + "\",\"players\":500,\"max_players\":-3},"
        "7,"
        "{\"id\":42}"
        "],\"ttl_seconds\":90}";
    std::vector<Server> rows;
    assert(ParseListing(body, rows) == 3);
    assert(std::string(rows[0].id) == "0123456789abcdef" && std::string(rows[0].name) == "Ishimura crew" && rows[0].players == 2 && rows[0].maxPlayers == 4 &&
           rows[0].isProtected);
    assert(std::string(rows[1].name) == "open game" && !rows[1].isProtected);
    assert(std::strlen(rows[2].name) == static_cast<size_t>(kNameChars) && rows[2].players == 99 && rows[2].maxPlayers == 1);
    char right[24];
    FormatPlayers(rows[0], right, sizeof(right));
    assert(std::string(right) == "PW  2/4");
    assert(ParseListing("{\"servers\":[]}", rows) == 0 && rows.empty());
    assert(ParseListing("{\"servers\":{}}", rows) == -1);
    assert(ParseListing("{\"error\":\"too many requests; try again later\"}", rows) == -1);
    assert(ParseListing("<html>", rows) == -1);
    std::string many = "{\"servers\":[";
    for (int i = 0; i < kMaxServers + 50; ++i) {
        char row[96];
        std::snprintf(row, sizeof(row), "%s{\"id\":\"%016x\",\"name\":\"g\",\"build\":\"b\",\"players\":1,\"max_players\":2,\"protected\":false}", i ? "," : "", i);
        many += row;
    }
    many += "]}";
    assert(ParseListing(many, rows) == kMaxServers);
    std::printf("listing ok\n");
}

static void Endpoints() {
    std::string e, why;
    assert(ParseEndpoint("{\"address\":\"93.184.216.34\",\"game_port\":27015,\"build\":\"x\"}", false, e, why) && e == "93.184.216.34:27015");
    assert(ParseEndpoint("{\"address\":\"93.184.216.34\",\"game_port\":\"27016\"}", false, e, why) && e == "93.184.216.34:27016");
    // a public directory may not point the game at a private or local address
    assert(!ParseEndpoint("{\"address\":\"192.168.1.5\",\"game_port\":27015}", false, e, why) && e.empty() && why.find("private") != std::string::npos);
    assert(!ParseEndpoint("{\"address\":\"127.0.0.1\",\"game_port\":27015}", false, e, why));
    // a host behind this PC's own router: its home-network address, and nothing else private
    assert(ParseEndpoint("{\"address\":\"192.168.1.2\",\"game_port\":27015,\"same_network\":true}", false, e, why) && e == "192.168.1.2:27015");
    assert(ParseEndpoint("{\"address\":\"10.1.2.3\",\"game_port\":27015,\"same_network\":true}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"192.168.1.2\",\"game_port\":27015,\"same_network\":\"true\"}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"192.168.1.2\",\"game_port\":27015,\"same_network\":false}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"127.0.0.1\",\"game_port\":27015,\"same_network\":true}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"100.64.0.1\",\"game_port\":27015,\"same_network\":true}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"169.254.0.1\",\"game_port\":27015,\"same_network\":true}", false, e, why));
    assert(RegisterBody("n", 27015, "b", 4, "", false, "192.168.1.2").find(",\"lan_address\":\"192.168.1.2\"}") != std::string::npos);
    assert(RegisterBody("n", 27015, "b", 4, "", false).find("lan_address") == std::string::npos);
    // the update notice
    VersionInfo vi;
    assert(ParseVersionInfo("{\"latest\":\"0.1.3\",\"url\":\"https://example.org/ds2united\"}", vi) && vi.latest == "0.1.3" && vi.url == "https://example.org/ds2united");
    assert(ParseVersionInfo("{\"latest\":\"0.2\",\"url\":\"http://example.org/x\"}", vi) && vi.url.empty());   // http: no link shown
    assert(ParseVersionInfo("{\"latest\":\"0.2\",\"url\":\"https://a b\"}", vi) && vi.url.empty());
    assert(ParseVersionInfo("{\"latest\":\"0.2\"}", vi) && vi.url.empty());
    for (const char* bad : {"{\"latest\":\"\"}", "{\"latest\":\"0.1.3-beta\"}", "{\"latest\":\"1..2\"}", "{\"latest\":\".1\"}", "{\"latest\":\"1.\"}",
                            "{\"latest\":\"1.2.3.4.5\"}", "{\"latest\":013}", "{}", "nope"})
        assert(!ParseVersionInfo(bad, vi));
    assert(CompareVersions("0.1.3", "0.1.2") > 0 && CompareVersions("0.1.2", "0.1.3") < 0 && CompareVersions("0.1.2", "0.1.2") == 0);
    assert(CompareVersions("0.1.10", "0.1.9") > 0 && CompareVersions("0.2", "0.2.0") == 0 && CompareVersions("1.0", "0.9.9") > 0);
    // a local directory (LAN, VPN) may
    assert(ParseEndpoint("{\"address\":\"192.168.1.5\",\"game_port\":27015}", true, e, why) && e == "192.168.1.5:27015");
    assert(ParseEndpoint("{\"address\":\"100.88.1.2\",\"game_port\":27015}", true, e, why));
    assert(!ParseEndpoint("{\"address\":\"0.0.0.0\",\"game_port\":27015}", true, e, why));
    assert(!ParseEndpoint("{\"address\":\"224.0.0.1\",\"game_port\":27015}", true, e, why));
    assert(!ParseEndpoint("{\"address\":\"93.184.216.34\",\"game_port\":0}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"93.184.216.34\",\"game_port\":65536}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"93.184.216.34\",\"game_port\":\"27a\"}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"93.184.216.34\"}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"evil.example.org\",\"game_port\":27015}", false, e, why));
    assert(!ParseEndpoint("{\"address\":\"1.2.3.4\\nJoinAddress=6.6.6.6\",\"game_port\":27015}", false, e, why));
    assert(!ParseEndpoint("{\"address\":[1,2,3,4],\"game_port\":27015}", false, e, why));
    assert(!ParseEndpoint("not json", false, e, why));
    std::printf("endpoints ok\n");
}

static void Registrations() {
    Registration r;
    assert(ParseRegistration("{\"id\":\"0123456789abcdef\",\"token\":\"Abc_-123\",\"address\":\"127.0.0.1\",\"game_port\":27015,\"protected\":false,"
                             "\"listed\":false,\"invite_code\":\"K7QM-4TXD\",\"advertise_ignored\":false}",
                             r));
    assert(r.id == "0123456789abcdef" && r.token == "Abc_-123" && r.invite == "K7QM-4TXD" && !r.listed && r.address == "127.0.0.1");
    assert(ParseRegistration("{\"id\":\"0123456789abcdef\",\"token\":\"t\"}", r) && r.listed && r.invite.empty());
    assert(!ParseRegistration("{\"id\":\"0123\",\"token\":\"t\"}", r));
    assert(!ParseRegistration("{\"id\":\"0123456789abcdef\",\"token\":\"a b\"}", r));        // goes into a header
    assert(!ParseRegistration("{\"id\":\"0123456789abcdef\",\"token\":\"a\\r\\nX: y\"}", r));
    assert(!ParseRegistration("{\"id\":\"0123456789abcdef\"}", r));
    assert(ErrorText("{\"error\":\"wrong_password\"}") == "wrong_password");
    assert(std::string(ErrorWords("wrong_password")) == "Wrong password" && ErrorWords("something else") == nullptr);
    assert(ErrorText("oops").empty());
    // bodies the directory parses
    Json j;
    assert(ParseJsonObject(RegisterBody("Isaac's \"game\"", 27015, "DS2 United 0.1.2", 4, "p\\w", false), j));
    long long n = 0;
    assert(j.Get("name")->s == "Isaac's \"game\"" && AsInt(j.Get("game_port"), n) && n == 27015 && j.Get("password")->s == "p\\w" && !j.Get("listed")->b);
    assert(ParseJsonObject(HeartbeatBody("tok", 3), j) && j.Get("token")->s == "tok" && AsInt(j.Get("players"), n) && n == 3);
    assert(ParseJsonObject(JoinBody("pw"), j) && j.Get("password")->s == "pw");
    assert(ParseJsonObject(CodeBody("K7QM4TXD"), j) && j.Get("code")->s == "K7QM4TXD");
    std::printf("registrations ok\n");
}

static void Codes() {
    assert(NormalizeCode("k7qm-4txd") == "K7QM4TXD");
    assert(NormalizeCode(" K7QM 4TXD ") == "K7QM4TXD");
    assert(NormalizeCode("K7QM4TX").empty());
    assert(NormalizeCode("K7QM4TXDA").empty());
    assert(NormalizeCode("K7QM-4TX0").empty());   // 0, O, 1, I and L are not in the alphabet
    assert(NormalizeCode("K7QM-4TXO").empty());
    assert(NormalizeCode("K7QM-4TXI").empty());
    assert(NormalizeCode("K7QM:4TXD").empty());
    assert(FormatCode("K7QM4TXD") == "K7QM-4TXD");
    std::printf("codes ok\n");
}

static void TextEntry() {
    TextField f;
    f.limit = 5;
    assert(f.Type('a') && f.Type('b') && !f.Type('\n') && !f.Type(static_cast<char>(0xE9)));
    assert(f.Shown(10, true) == "ab_");
    f.masked = true;
    assert(f.Shown(10, false) == "**");
    f.masked = false;
    assert(f.Type('c') && f.Type('d') && f.Type('e') && !f.Type('f') && f.text == "abcde");
    assert(f.Shown(5, true) == "...e_");
    assert(f.Back() && f.text == "abcd");
    f.Clear();
    assert(!f.Back());
    std::printf("text entry ok\n");
}

static void BuildIds() {
    const std::string ours = BuildLabel("0.1.2", 0x6553ABCDu, 0x12345678u);
    assert(ours == "DS2 United 0.1.2 #6553ABCD12345678");
    assert(SameBuild(ours.c_str(), ours.c_str()));
    assert(!SameBuild("DS2 United 0.1.2 #6553ABCE12345678", ours.c_str()));   // the same version, another build
    assert(!SameBuild("DS2 United 0.1.2 #6553ABCD00000000", ours.c_str()));   // another randomizer
    assert(SameBuild("my friday build", ours.c_str()));                       // a desktop host's free text
    assert(SameBuild("DS2 United 0.1.2", ours.c_str()));                      // an older in-game label: the version decides
    assert(!SameBuild("DS2 United 0.1.1", ours.c_str()));
    // join bodies carry the build, tickets and mismatches come back out
    Json j;
    assert(ParseJsonObject(JoinBody("pw", ours), j) && j.Get("build")->s == ours && j.Get("password")->s == "pw");
    assert(ParseJsonObject(JoinBody("pw"), j) && !j.Get("build"));
    assert(ParseJsonObject(CodeBody("K7QM4TXD", ours), j) && j.Get("build")->s == ours);
    const std::string t = "v1.0123456789abcdef.1700000000.a1b2c3d4.203.0.113.7.97a323959fe4156421250f20a0a8590c";
    assert(JoinTicket("{\"address\":\"1.2.3.4\",\"game_port\":27015,\"ticket\":\"" + t + "\"}") == t);
    assert(JoinTicket("{\"address\":\"1.2.3.4\"}").empty());
    assert(JoinTicket("{\"ticket\":\"v1.ABC.\\n\"}").empty());
    assert(JoinTicket("{\"ticket\":7}").empty());
    assert(MismatchBuild("{\"error\":\"version_mismatch\",\"build\":\"DS2 United 0.1.2 #1\"}") == "DS2 United 0.1.2 #1");
    assert(std::string(ErrorWords("version_mismatch")).find("same DS2United.asi") != std::string::npos);
    std::printf("build ids ok\n");
}

static void Builds() {
    assert(SameBuild("DS2 United 0.1.2", "0.1.2"));
    assert(!SameBuild("DS2 United 0.1.1", "0.1.2"));
    assert(!SameBuild("v0.2.0", "0.1.2"));
    assert(SameBuild("my build", "0.1.2"));       // the desktop browser's free text: no clear version
    assert(SameBuild("", "0.1.2"));
    assert(SameBuild("DS2 United 0.1.2 test", "0.1.2"));
    std::printf("builds ok\n");
}

// tests/browser_live_check.py: answers of a running master_server.py
static int Live(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::string line;
    int checked = 0;
    while (std::getline(file, line)) {
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::string kind = line.substr(0, tab), body = line.substr(tab + 1);
        if (kind == "list") {
            std::vector<Server> rows;
            const int n = ParseListing(body, rows);
            std::printf("live list: %d game(s)", n);
            for (const Server& s : rows) std::printf(" [%s '%s' %d/%d%s]", s.id, s.name, s.players, s.maxPlayers, s.isProtected ? " pw" : "");
            std::printf("\n");
            assert(n >= 1);
        } else if (kind == "register") {
            Registration r;
            assert(ParseRegistration(body, r));
            std::printf("live register: id %s invite %s %s\n", r.id.c_str(), r.invite.c_str(), r.listed ? "listed" : "unlisted");
            assert(!r.invite.empty());
        } else if (kind == "join" || kind == "code") {
            std::string e, why;
            assert(ParseEndpoint(body, true, e, why));
            std::printf("live %s: %s\n", kind.c_str(), e.c_str());
        } else if (kind == "error") {
            const std::string error = ErrorText(body);
            std::printf("live error: %s -> %s\n", error.c_str(), ErrorWords(error) ? ErrorWords(error) : "(as sent)");
            assert(!error.empty());
        } else if (kind == "body") {
            Json j;
            assert(ParseJsonObject(body, j));
        }
        ++checked;
    }
    std::printf("live answers checked: %d\n", checked);
    return checked;
}

int main(int argc, char** argv) {
    Urls();
    Addresses();
    JsonReading();
    Listing();
    Endpoints();
    Registrations();
    Codes();
    TextEntry();
    Builds();
    BuildIds();
    if (argc > 1) assert(Live(argv[1]) > 0);
    std::printf("browser tests passed\n");
    return 0;
}
