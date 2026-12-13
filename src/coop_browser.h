// Dead Space 2 United by Richard Hafer.
#pragma once
// The in-game server browser (runtime_coop_browser.inc): pure logic, no game memory and
// no network. It talks to the online directory of tools/master_server (master_server.py)
// and treats everything that comes back as untrusted, the same way directory_common.py
// does for the desktop browser:
//   * the directory URL: http:// only for localhost and private/LAN/VPN addresses,
//     no user name, query or fragment;
//   * every response is size-limited, parsed by a small depth-limited JSON reader,
//     type-checked and cleaned to printable ASCII (the overlay font has 95 glyphs);
//   * a join answer must be a usable IPv4 and port, and a public directory may not
//     point the game at a private or local address.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace coop_browser {

constexpr size_t kMaxResponse = 1024 * 1024;
constexpr int kMaxServers = 200;            // rows the panel keeps (the directory caps at 2000)
constexpr int kNameChars = 48, kBuildChars = 64;
// 0.1.3.407: what the host plays ("Story", "Survival", "Lobby"...) and its difficulty ("Zealot"),
// optional in the listing (an older directory or host sends none)
constexpr int kModeChars = 20, kDifficultyChars = 16;
constexpr int kMaxPassword = 128;
constexpr int kCodeLen = 8;
constexpr char kCodeAlphabet[] = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";   // master_server.py INVITE_ALPHABET

// ---------------------------------------------------------------- text

// Printable single-line ASCII only: control characters and whitespace runs become one
// space, anything outside ASCII a '?'. At most `limit` characters.
inline std::string CleanText(const std::string& in, size_t limit) {
    std::string out;
    bool space = false;
    for (unsigned char c : in) {
        if (out.size() >= limit) break;
        if (c < 0x20 || c == 0x7F || c == ' ') { space = !out.empty(); continue; }
        if (c >= 0x80) {
            // one '?' per UTF-8 sequence: skip continuation bytes
            if ((c & 0xC0) == 0x80) continue;
            c = '?';
        }
        if (space) {
            if (out.size() + 1 >= limit) break;
            out += ' ';
            space = false;
        }
        out += static_cast<char>(c);
    }
    return out;
}

inline std::string JsonEscape(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 2);
    for (unsigned char c : in) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char u[8];
                std::snprintf(u, sizeof(u), "\\u%04x", c);
                out += u;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------- invite codes

// 'abcd-efgh', 'ABCD EFGH', ... -> the canonical 8 characters, or "" when it is not a code.
inline std::string NormalizeCode(const std::string& text) {
    std::string code;
    for (char ch : text) {
        if (ch == '-' || ch == ' ' || ch == '\t') continue;
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
        if (!std::strchr(kCodeAlphabet, ch) || ch == 0) return "";
        code += ch;
        if (code.size() > static_cast<size_t>(kCodeLen)) return "";
    }
    return code.size() == static_cast<size_t>(kCodeLen) ? code : "";
}
inline std::string FormatCode(const std::string& code) {
    return code.size() == static_cast<size_t>(kCodeLen) ? code.substr(0, 4) + "-" + code.substr(4) : code;
}

// ---------------------------------------------------------------- addresses

// Dotted IPv4, four decimal parts 0..255, no leading '+', no spaces. Network order bytes in out[].
inline bool ParseIpv4(const std::string& text, uint8_t out[4]) {
    int part = 0;
    size_t i = 0;
    for (; part < 4; ++part) {
        if (i >= text.size() || text[i] < '0' || text[i] > '9') return false;
        unsigned v = 0, digits = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
            v = v * 10 + static_cast<unsigned>(text[i] - '0');
            if (++digits > 3 || v > 255) return false;
            ++i;
        }
        out[part] = static_cast<uint8_t>(v);
        if (part < 3) {
            if (i >= text.size() || text[i] != '.') return false;
            ++i;
        }
    }
    return i == text.size();
}
// Python's ipaddress.IPv4Address.is_global (the parts the directory and its clients use).
inline bool IsGlobal(const uint8_t a[4]) {
    const uint32_t v = static_cast<uint32_t>(a[0]) << 24 | static_cast<uint32_t>(a[1]) << 16 | static_cast<uint32_t>(a[2]) << 8 | a[3];
    struct Net { uint32_t base; int bits; };
    static const Net kNotGlobal[] = {
        {0x00000000, 8},  {0x0A000000, 8},  {0x64400000, 10}, {0x7F000000, 8},  {0xA9FE0000, 16}, {0xAC100000, 12},
        {0xC0000000, 24}, {0xC0000200, 24}, {0xC0A80000, 16}, {0xC6120000, 15}, {0xC6336400, 24}, {0xCB007100, 24},
        {0xE0000000, 4},  {0xF0000000, 4},
    };
    for (const Net& n : kNotGlobal) {
        const uint32_t mask = n.bits == 0 ? 0 : 0xFFFFFFFFu << (32 - n.bits);
        if ((v & mask) == n.base) return false;
    }
    return true;
}
// Multicast, unspecified or reserved (240/4, broadcast included): never a game host.
inline bool CannotHost(const uint8_t a[4]) {
    return (a[0] & 0xF0) == 0xE0 || (a[0] & 0xF0) == 0xF0 || (a[0] == 0 && a[1] == 0 && a[2] == 0 && a[3] == 0);
}

// ---------------------------------------------------------------- the directory URL

struct Url {
    bool secure = false;
    std::string host;      // without brackets
    unsigned port = 0;
    std::string path;      // the base path without a trailing '/', "" for the root
    bool local = false;    // localhost or a non-public IP literal
};
// The same rules as directory_common.check_master_url. On failure `why` says what is wrong.
inline bool ParseMasterUrl(const std::string& raw, Url& url, std::string& why) {
    url = Url{};
    std::string v = raw;
    while (!v.empty() && (v.back() == ' ' || v.back() == '/' || v.back() == '\t')) v.pop_back();
    size_t s = 0;
    while (s < v.size() && (v[s] == ' ' || v[s] == '\t')) ++s;
    v = v.substr(s);
    if (v.empty()) { why = "No directory set: enter its address on the HOST tab"; return false; }
    std::string lower;
    for (char c : v) lower += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    size_t rest = 0;
    if (lower.rfind("https://", 0) == 0) { url.secure = true; rest = 8; }
    else if (lower.rfind("http://", 0) == 0) rest = 7;
    else { why = "The directory address must begin with http:// or https://"; return false; }
    if (v.find_first_of("?#") != std::string::npos) { why = "The directory address must not contain a query or fragment"; return false; }
    for (unsigned char c : v)
        if (c <= 0x20 || c >= 0x7F) { why = "The directory address contains spaces or non-ASCII characters"; return false; }
    const size_t slash = v.find('/', rest);
    std::string authority = v.substr(rest, slash == std::string::npos ? std::string::npos : slash - rest);
    url.path = slash == std::string::npos ? "" : v.substr(slash);
    if (authority.find('@') != std::string::npos) { why = "The directory address must not contain a user name or password"; return false; }
    std::string portText;
    if (!authority.empty() && authority[0] == '[') {
        const size_t close = authority.find(']');
        if (close == std::string::npos) { why = "The directory address has an invalid host"; return false; }
        url.host = authority.substr(1, close - 1);
        if (close + 1 < authority.size()) {
            if (authority[close + 1] != ':') { why = "The directory address has an invalid host"; return false; }
            portText = authority.substr(close + 2);
            if (portText.empty()) { why = "The directory address has an invalid port"; return false; }
        }
    } else {
        const size_t colon = authority.find(':');
        url.host = authority.substr(0, colon);
        if (colon != std::string::npos) {
            portText = authority.substr(colon + 1);
            if (portText.empty()) { why = "The directory address has an invalid port"; return false; }
        }
    }
    if (url.host.empty()) { why = "The directory address has no host"; return false; }
    url.port = url.secure ? 443 : 80;
    if (!portText.empty()) {
        unsigned p = 0;
        for (char c : portText) {
            if (c < '0' || c > '9' || p > 65535) { why = "The directory address has an invalid port"; return false; }
            p = p * 10 + static_cast<unsigned>(c - '0');
        }
        if (p < 1 || p > 65535) { why = "The directory address has an invalid port"; return false; }
        url.port = p;
    }
    std::string hostLower;
    for (char c : url.host) hostLower += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    uint8_t ip[4];
    if (hostLower == "localhost") url.local = true;
    else if (ParseIpv4(url.host, ip)) url.local = !IsGlobal(ip);
    else if (url.host.find(':') != std::string::npos) {
        // IPv6 literal: only the loopback counts as local here
        url.local = hostLower == "::1";
    }
    if (!url.secure && !url.local) {
        why = "Plain http:// is only allowed for localhost and LAN/VPN addresses: use an https:// directory";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- a small JSON reader

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> items;                                // Array
    std::vector<std::pair<std::string, Json>> members;      // Object
    const Json* Get(const char* key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& m : members) if (m.first == key) return &m.second;
        return nullptr;
    }
};

class JsonReader {
public:
    JsonReader(const char* data, size_t size) : p_(data), end_(data + size) {}
    bool Parse(Json& out) {
        if (!Value(out, 0)) return false;
        Space();
        return p_ == end_;
    }

private:
    static constexpr int kMaxDepth = 16;
    static constexpr size_t kMaxItems = 4096;
    const char* p_;
    const char* end_;
    void Space() { while (p_ < end_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\n' || *p_ == '\r')) ++p_; }
    bool Literal(const char* word) {
        const size_t n = std::strlen(word);
        if (static_cast<size_t>(end_ - p_) < n || std::memcmp(p_, word, n) != 0) return false;
        p_ += n;
        return true;
    }
    static int Hex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
    bool String(std::string& out) {
        if (p_ >= end_ || *p_ != '"') return false;
        ++p_;
        while (p_ < end_) {
            const char c = *p_++;
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') { out += c; continue; }
            if (p_ >= end_) return false;
            const char e = *p_++;
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                if (end_ - p_ < 4) return false;
                unsigned cp = 0;
                for (int i = 0; i < 4; ++i) {
                    const int h = Hex(p_[i]);
                    if (h < 0) return false;
                    cp = cp << 4 | static_cast<unsigned>(h);
                }
                p_ += 4;
                // ASCII stays, anything else becomes one non-ASCII marker CleanText turns into '?'
                if (cp >= 0xDC00 && cp <= 0xDFFF) break;   // the second half of a pair: already marked
                out += cp < 0x80 ? static_cast<char>(cp) : static_cast<char>(0xC0);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool Number(double& out) {
        const char* start = p_;
        if (p_ < end_ && *p_ == '-') ++p_;
        bool digits = false;
        while (p_ < end_ && *p_ >= '0' && *p_ <= '9') { ++p_; digits = true; }
        if (p_ < end_ && *p_ == '.') { ++p_; while (p_ < end_ && *p_ >= '0' && *p_ <= '9') { ++p_; digits = true; } }
        if (p_ < end_ && (*p_ == 'e' || *p_ == 'E')) {
            ++p_;
            if (p_ < end_ && (*p_ == '+' || *p_ == '-')) ++p_;
            while (p_ < end_ && *p_ >= '0' && *p_ <= '9') ++p_;
        }
        if (!digits || p_ - start > 40) return false;
        char buffer[48]{};
        std::memcpy(buffer, start, static_cast<size_t>(p_ - start));
        char* stop = nullptr;
        out = std::strtod(buffer, &stop);
        return stop && *stop == 0;
    }
    bool Value(Json& out, int depth) {
        if (depth > kMaxDepth) return false;
        Space();
        if (p_ >= end_) return false;
        const char c = *p_;
        if (c == '{') {
            ++p_;
            out.type = Json::Type::Object;
            Space();
            if (p_ < end_ && *p_ == '}') { ++p_; return true; }
            for (;;) {
                Space();
                std::string key;
                if (!String(key)) return false;
                Space();
                if (p_ >= end_ || *p_ != ':') return false;
                ++p_;
                Json v;
                if (!Value(v, depth + 1)) return false;
                if (out.members.size() >= kMaxItems) return false;
                out.members.emplace_back(std::move(key), std::move(v));
                Space();
                if (p_ < end_ && *p_ == ',') { ++p_; continue; }
                if (p_ < end_ && *p_ == '}') { ++p_; return true; }
                return false;
            }
        }
        if (c == '[') {
            ++p_;
            out.type = Json::Type::Array;
            Space();
            if (p_ < end_ && *p_ == ']') { ++p_; return true; }
            for (;;) {
                Json v;
                if (!Value(v, depth + 1)) return false;
                if (out.items.size() >= kMaxItems) return false;
                out.items.push_back(std::move(v));
                Space();
                if (p_ < end_ && *p_ == ',') { ++p_; continue; }
                if (p_ < end_ && *p_ == ']') { ++p_; return true; }
                return false;
            }
        }
        if (c == '"') { out.type = Json::Type::String; return String(out.s); }
        if (c == 't') { out.type = Json::Type::Bool; out.b = true; return Literal("true"); }
        if (c == 'f') { out.type = Json::Type::Bool; out.b = false; return Literal("false"); }
        if (c == 'n') { out.type = Json::Type::Null; return Literal("null"); }
        out.type = Json::Type::Number;
        return Number(out.n);
    }
};

inline bool ParseJsonObject(const std::string& body, Json& out) {
    if (body.size() > kMaxResponse) return false;
    out = Json{};
    JsonReader r(body.data(), body.size());
    return r.Parse(out) && out.type == Json::Type::Object;
}
inline bool AsInt(const Json* j, long long& out) {
    if (!j || j->type != Json::Type::Number || j->n != j->n || j->n < -1e12 || j->n > 1e12) return false;
    out = static_cast<long long>(j->n);
    return true;
}
inline std::string AsText(const Json* j, size_t limit) {
    if (!j) return "";
    if (j->type == Json::Type::String) return CleanText(j->s, limit);
    return "";
}

// ---------------------------------------------------------------- directory answers

struct Server {
    char id[17] = "";
    char name[kNameChars + 1] = "";
    char build[kBuildChars + 1] = "";
    char mode[kModeChars + 1] = "";              // 0.1.3.407: "" when the directory or host sent none
    char difficulty[kDifficultyChars + 1] = "";
    int players = 1, maxPlayers = 2;
    bool isProtected = false;
};
inline bool IsServerId(const std::string& s) {
    if (s.size() != 16) return false;
    for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
// GET /v1/servers -> {"servers":[{id,name,build,players,max_players,protected[,mode,difficulty]}], "ttl_seconds":90}
// Malformed rows are dropped (directory_common.sanitize_listing). -1 when the body is not a listing.
inline int ParseListing(const std::string& body, std::vector<Server>& out) {
    out.clear();
    Json root;
    if (!ParseJsonObject(body, root)) return -1;
    const Json* rows = root.Get("servers");
    if (!rows || rows->type != Json::Type::Array) return -1;
    for (const Json& row : rows->items) {
        if (row.type != Json::Type::Object) continue;
        const Json* id = row.Get("id");
        if (!id || id->type != Json::Type::String || !IsServerId(id->s)) continue;
        long long players = 1, maxPlayers = 2;
        const Json* p = row.Get("players");
        const Json* m = row.Get("max_players");
        if ((p && !AsInt(p, players)) || (m && !AsInt(m, maxPlayers))) continue;
        Server s;
        std::snprintf(s.id, sizeof(s.id), "%s", id->s.c_str());
        std::snprintf(s.name, sizeof(s.name), "%s", AsText(row.Get("name"), kNameChars).c_str());
        std::snprintf(s.build, sizeof(s.build), "%s", AsText(row.Get("build"), kBuildChars).c_str());
        std::snprintf(s.mode, sizeof(s.mode), "%s", AsText(row.Get("mode"), kModeChars).c_str());
        std::snprintf(s.difficulty, sizeof(s.difficulty), "%s", AsText(row.Get("difficulty"), kDifficultyChars).c_str());
        s.players = static_cast<int>(players < 0 ? 0 : players > 99 ? 99 : players);
        s.maxPlayers = static_cast<int>(maxPlayers < 1 ? 1 : maxPlayers > 99 ? 99 : maxPlayers);
        const Json* prot = row.Get("protected");
        s.isProtected = prot && ((prot->type == Json::Type::Bool && prot->b) || (prot->type == Json::Type::Number && prot->n != 0) ||
                                 (prot->type == Json::Type::String && !prot->s.empty()));
        out.push_back(s);
        if (static_cast<int>(out.size()) >= kMaxServers) break;
    }
    return static_cast<int>(out.size());
}

// 10/8, 172.16/12, 192.168/16: a home network's own addresses.
inline bool IsLan(const uint8_t a[4]) { return a[0] == 10 || (a[0] == 172 && (a[1] & 0xF0) == 16) || (a[0] == 192 && a[1] == 168); }

// The join answer {"address":"a.b.c.d","game_port":27015,...} -> "a.b.c.d:port", validated as
// directory_common.validate_endpoint does. `directoryLocal`: the directory itself is on
// localhost or a private network (then LAN/VPN answers are fine). "same_network":true: the host
// is behind this PC's own router, and its home-network address is taken from any directory
// (nothing else private is).
inline bool ParseEndpoint(const std::string& body, bool directoryLocal, std::string& endpoint, std::string& why) {
    endpoint.clear();
    Json root;
    if (!ParseJsonObject(body, root)) { why = "The directory sent an invalid answer"; return false; }
    const Json* address = root.Get("address");
    uint8_t ip[4];
    if (!address || address->type != Json::Type::String || !ParseIpv4(address->s, ip)) {
        why = "The directory returned an invalid host address";
        return false;
    }
    long long port = 0;
    const Json* p = root.Get("game_port");
    if (p && p->type == Json::Type::String) {
        // tolerate "27015"
        port = 0;
        if (p->s.empty() || p->s.size() > 5) { why = "The directory returned an invalid port"; return false; }
        for (char c : p->s) {
            if (c < '0' || c > '9') { why = "The directory returned an invalid port"; return false; }
            port = port * 10 + (c - '0');
        }
    } else if (!AsInt(p, port)) {
        why = "The directory returned an invalid port";
        return false;
    }
    if (port < 1 || port > 65535) { why = "The directory returned an invalid port"; return false; }
    if (CannotHost(ip)) { why = "The directory returned an address that cannot host a game"; return false; }
    const Json* same = root.Get("same_network");
    const bool sameNetwork = same && same->type == Json::Type::Bool && same->b && IsLan(ip);
    if (!directoryLocal && !sameNetwork && !IsGlobal(ip)) {
        why = "This public directory returned a private or local address: refused";
        return false;
    }
    char text[32];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u:%lld", ip[0], ip[1], ip[2], ip[3], port);
    endpoint = text;
    return true;
}

// POST /v1/servers/register -> {"id","token","address","game_port","protected","listed","invite_code"}
struct Registration {
    std::string id, token, invite, address;
    bool listed = true;
};
inline bool ParseRegistration(const std::string& body, Registration& out) {
    out = Registration{};
    Json root;
    if (!ParseJsonObject(body, root)) return false;
    const Json* id = root.Get("id");
    const Json* token = root.Get("token");
    if (!id || id->type != Json::Type::String || !IsServerId(id->s)) return false;
    if (!token || token->type != Json::Type::String || token->s.empty() || token->s.size() > 128) return false;
    for (char c : token->s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_')) return false;
    out.id = id->s;
    out.token = token->s;
    out.invite = FormatCode(NormalizeCode(AsText(root.Get("invite_code"), 16)));
    out.address = AsText(root.Get("address"), 40);
    const Json* listed = root.Get("listed");
    out.listed = !(listed && listed->type == Json::Type::Bool && !listed->b);
    return true;
}

// GET /v1/version -> {"latest":"0.1.3","url":"https://..."}: the newest release the directory
// knows of. Only digits and dots are taken as a version, and only a printable https:// address
// as the download page (it is shown, never opened).
struct VersionInfo { std::string latest, url; };
inline bool IsVersion(const std::string& v) {
    if (v.empty() || v.size() > 19) return false;
    int parts = 1, digits = 0;
    for (char c : v) {
        if (c == '.') { if (!digits || ++parts > 4) return false; digits = 0; }
        else if (c >= '0' && c <= '9') { if (++digits > 4) return false; }
        else return false;
    }
    return digits > 0;
}
inline bool ParseVersionInfo(const std::string& body, VersionInfo& out) {
    out = VersionInfo{};
    Json root;
    if (!ParseJsonObject(body, root)) return false;
    const Json* latest = root.Get("latest");
    if (!latest || latest->type != Json::Type::String || !IsVersion(latest->s)) return false;
    out.latest = latest->s;
    const Json* url = root.Get("url");
    if (url && url->type == Json::Type::String && url->s.size() <= 160 && url->s.size() > 8) {
        std::string lower;
        bool printable = true;
        for (char c : url->s) {
            if (c <= 0x20 || c >= 0x7F) printable = false;
            lower += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }
        if (printable && lower.rfind("https://", 0) == 0) out.url = url->s;
    }
    return true;
}
// <0, 0, >0 as a is older, the same, newer than b ("0.1.10" > "0.1.9"; "0.2" == "0.2.0").
inline int CompareVersions(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        unsigned long x = 0, y = 0;
        while (i < a.size() && a[i] != '.') { if (a[i] >= '0' && a[i] <= '9') x = x * 10 + static_cast<unsigned long>(a[i] - '0'); ++i; }
        while (j < b.size() && b[j] != '.') { if (b[j] >= '0' && b[j] <= '9') y = y * 10 + static_cast<unsigned long>(b[j] - '0'); ++j; }
        if (x != y) return x < y ? -1 : 1;
        if (i < a.size()) ++i;
        if (j < b.size()) ++j;
    }
    return 0;
}

// {"error":"..."} from a refused request, cleaned for the status line; "" when there is none.
inline std::string ErrorText(const std::string& body) {
    Json root;
    if (!ParseJsonObject(body, root)) return "";
    return AsText(root.Get("error"), 90);
}
// The directory's error codes in words.
inline const char* ErrorWords(const std::string& error) {
    if (error == "wrong_password") return "Wrong password";
    if (error == "server_not_found") return "That game is no longer listed";
    if (error == "code_not_found") return "No game has that invite code";
    if (error == "not_found") return "The directory does not know this request (wrong address?)";
    if (error == "version_mismatch") return "The host runs another DS2 United build: both need the same DS2United.asi";
    return nullptr;
}

// ---------------------------------------------------------------- request bodies

// lanAddress: this PC's home-network address (only a joiner behind the same router is given it).
// 0.1.3.407: ,"mode":"...","difficulty":"..." for the ones that are set (an older directory ignores them)
inline std::string DetailFields(const std::string& mode, const std::string& difficulty) {
    std::string s;
    if (!mode.empty()) s += ",\"mode\":\"" + JsonEscape(mode.substr(0, kModeChars)) + "\"";
    if (!difficulty.empty()) s += ",\"difficulty\":\"" + JsonEscape(difficulty.substr(0, kDifficultyChars)) + "\"";
    return s;
}
inline std::string RegisterBody(const std::string& name, unsigned gamePort, const std::string& build, int maxPlayers,
                                const std::string& password, bool listed, const std::string& lanAddress = std::string(),
                                const std::string& mode = std::string(), const std::string& difficulty = std::string()) {
    char port[16], players[16];
    std::snprintf(port, sizeof(port), "%u", gamePort);
    std::snprintf(players, sizeof(players), "%d", maxPlayers);
    return std::string("{\"name\":\"") + JsonEscape(name) + "\",\"game_port\":" + port + ",\"build\":\"" + JsonEscape(build) +
           "\",\"max_players\":" + players + ",\"password\":\"" + JsonEscape(password) + "\",\"listed\":" + (listed ? "true" : "false") +
           (lanAddress.empty() ? std::string() : ",\"lan_address\":\"" + JsonEscape(lanAddress) + "\"") + DetailFields(mode, difficulty) + "}";
}
inline std::string HeartbeatBody(const std::string& token, int players, const std::string& mode = std::string(), const std::string& difficulty = std::string()) {
    char n[16];
    std::snprintf(n, sizeof(n), "%d", players);
    return std::string("{\"token\":\"") + JsonEscape(token) + "\",\"players\":" + n + DetailFields(mode, difficulty) + "}";
}
// The joiner names its build: the directory refuses another in-game build before any password.
inline std::string JoinBody(const std::string& password, const std::string& build = std::string()) {
    std::string s = std::string("{\"password\":\"") + JsonEscape(password) + "\"";
    if (!build.empty()) s += ",\"build\":\"" + JsonEscape(build) + "\"";
    return s + "}";
}
inline std::string CodeBody(const std::string& code, const std::string& build = std::string()) {
    std::string s = std::string("{\"code\":\"") + JsonEscape(code) + "\"";
    if (!build.empty()) s += ",\"build\":\"" + JsonEscape(build) + "\"";
    return s + "}";
}
// The join answer's ticket (coop_ticket.h): only its own alphabet, at most 120 characters; "" when none.
inline std::string JoinTicket(const std::string& body) {
    Json root;
    if (!ParseJsonObject(body, root)) return "";
    const Json* t = root.Get("ticket");
    if (!t || t->type != Json::Type::String || t->s.size() < 20 || t->s.size() > 120) return "";
    for (char c : t->s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '.')) return "";
    return t->s;
}
// The host's build from a version_mismatch answer, for the message.
inline std::string MismatchBuild(const std::string& body) {
    Json root;
    return ParseJsonObject(body, root) ? AsText(root.Get("build"), kBuildChars) : std::string();
}
// This build's label in the directory: "DS2 United <version> #<plugin id><randomizer id>" (the two
// link stamps the game's lobby compares). Two in-game labels match only when they are equal.
inline std::string BuildLabel(const char* version, uint32_t pluginId, uint32_t randomizerId) {
    char text[64];
    std::snprintf(text, sizeof(text), "DS2 United %s #%08X%08X", version ? version : "?", pluginId, randomizerId);
    return text;
}

// ---------------------------------------------------------------- the panel's text entry

struct TextField {
    std::string text;
    size_t limit = 64;
    bool masked = false;
    void Clear() { text.clear(); }
    bool Type(char c) {
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E || text.size() >= limit) return false;
        text += c;
        return true;
    }
    bool Back() {
        if (text.empty()) return false;
        text.pop_back();
        return true;
    }
    // What the row shows: the text (or stars) with a cursor, its tail when it is too long.
    std::string Shown(size_t width, bool cursor) const {
        std::string s = masked ? std::string(text.size(), '*') : text;
        if (cursor) s += '_';
        if (s.size() > width && width > 3) s = "..." + s.substr(s.size() - (width - 3));
        return s;
    }
};

// The row's right column for a listed game: "2/8", with a lock mark for a password.
inline void FormatPlayers(const Server& s, char* out, size_t size) {
    std::snprintf(out, size, "%s%d/%d", s.isProtected ? "PW  " : "", s.players, s.maxPlayers);
}
// Does a listed build look like ours? The in-game browser publishes "DS2 United <version>";
// the desktop browser lets the host type anything, so only a clear version mismatch is flagged.
inline bool SameBuild(const char* listed, const char* ours) {
    if (!listed || !ours) return true;
    // two in-game labels carry the exact build id: they match only when equal
    if (std::strstr(listed, " #") && std::strstr(ours, " #")) return std::strcmp(listed, ours) == 0;
    if (std::strstr(ours, " #")) {
        // ours is a full label, the listing free text: compare the version as below
        const char* hash = std::strstr(ours, " #");
        const char* space = hash;
        while (space > ours && space[-1] != ' ') --space;
        const std::string version(space, static_cast<size_t>(hash - space));
        return SameBuild(listed, version.c_str());
    }
    const char* v = std::strstr(listed, ours);
    if (v) return true;
    // a version-looking token ("0.1.2") that differs from ours
    for (const char* p = listed; *p; ++p) {
        if (*p >= '0' && *p <= '9' && (p == listed || p[-1] == ' ' || p[-1] == 'v' || p[-1] == 'V')) {
            int dots = 0;
            const char* q = p;
            while ((*q >= '0' && *q <= '9') || *q == '.') { if (*q == '.') ++dots; ++q; }
            if (dots >= 2) return false;
        }
    }
    return true;
}

}  // namespace coop_browser
