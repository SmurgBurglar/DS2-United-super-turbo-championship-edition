// Dead Space 2 United by Richard Hafer.
#pragma once
// Join tickets (tools/master_server/master_server.py make_ticket): pure logic, no game memory.
// A joiner that got through the directory (the password, or the invite code) carries
//     v1.<listing id>.<issued, unix s>.<nonce>.<joiner IPv4>.<mac>
// where mac is the first 32 hex digits of HMAC-SHA256 under the host's listing token over
// everything before it. The host's game (runtime_coop_lobby.inc) checks it before it lets the
// joiner in: its own listing, fresh, from the address it names (a ticket bound to 127.x came
// from a directory on the joiner's own PC and is taken from any address), and the mac.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace coop_ticket {

// ---- SHA-256 (FIPS 180-4) and HMAC (RFC 2104)
struct Sha256 {
    uint32_t h[8]{0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    uint8_t block[64]{};
    uint64_t length = 0;
    size_t used = 0;
    static uint32_t Rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void Compress(const uint8_t* p) {
        static const uint32_t k[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu,
            0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau,
            0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u,
            0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
            0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
            0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = static_cast<uint32_t>(p[i * 4]) << 24 | static_cast<uint32_t>(p[i * 4 + 1]) << 16 | static_cast<uint32_t>(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t t1 = hh + (Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const uint32_t t2 = (Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    void Update(const void* data, size_t size) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        length += size;
        while (size) {
            const size_t take = size < 64 - used ? size : 64 - used;
            std::memcpy(block + used, p, take);
            used += take; p += take; size -= take;
            if (used == 64) { Compress(block); used = 0; }
        }
    }
    void Final(uint8_t out[32]) {
        const uint64_t bits = length * 8;
        const uint8_t one = 0x80, zero = 0;
        Update(&one, 1);
        while (used != 56) Update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
        Update(len, 8);
        for (int i = 0; i < 8; ++i) {
            out[i * 4] = static_cast<uint8_t>(h[i] >> 24); out[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
            out[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8); out[i * 4 + 3] = static_cast<uint8_t>(h[i]);
        }
    }
};
inline void HmacSha256(const std::string& key, const std::string& message, uint8_t out[32]) {
    uint8_t k[64]{};
    if (key.size() > 64) { Sha256 s; s.Update(key.data(), key.size()); s.Final(k); }
    else std::memcpy(k, key.data(), key.size());
    uint8_t ipad[64], opad[64], inner[32];
    for (int i = 0; i < 64; ++i) { ipad[i] = static_cast<uint8_t>(k[i] ^ 0x36); opad[i] = static_cast<uint8_t>(k[i] ^ 0x5c); }
    Sha256 a; a.Update(ipad, 64); a.Update(message.data(), message.size()); a.Final(inner);
    Sha256 b; b.Update(opad, 64); b.Update(inner, 32); b.Final(out);
}
inline std::string Hex(const uint8_t* p, size_t n) {
    static const char kDigits[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += kDigits[p[i] >> 4]; s += kDigits[p[i] & 15]; }
    return s;
}

// ---- tickets
constexpr int64_t kWindowS = 600;   // issued at most this long ago or ahead (the clocks of two PCs)
enum class Verdict { Ok, Malformed, OtherListing, Stale, OtherAddress, BadMac };
inline const char* VerdictName(Verdict v) {
    switch (v) {
    case Verdict::Ok: return "ok";
    case Verdict::Malformed: return "malformed";
    case Verdict::OtherListing: return "for another game";
    case Verdict::Stale: return "too old (or the clocks differ by more than 10 minutes)";
    case Verdict::OtherAddress: return "issued to another address";
    case Verdict::BadMac: return "not signed by this game's directory listing";
    }
    return "?";
}
inline bool ParseIpv4(const std::string& text, uint8_t out[4]) {
    // four dot-separated numbers 0..255 and nothing else (no sscanf: MSVC's C4996)
    const char* p = text.c_str();
    for (int i = 0; i < 4; ++i) {
        if (*p < '0' || *p > '9') return false;
        unsigned v = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9') { v = v * 10 + static_cast<unsigned>(*p++ - '0'); if (++digits > 3) return false; }
        if (v > 255) return false;
        out[i] = static_cast<uint8_t>(v);
        if (i < 3 && *p++ != '.') return false;
    }
    return *p == 0;
}
// 10/8, 172.16/12, 192.168/16: a home network's own addresses (never routed on the internet).
inline bool IsLan(const uint8_t a[4]) { return a[0] == 10 || (a[0] == 172 && (a[1] & 0xF0) == 16) || (a[0] == 192 && a[1] == 168); }
// sourceIp: where the joiner's packet came from, a.b.c.d as out[0..3]. hostPublic: the host's own
// address as the directory saw it (nullptr: unknown). A joiner behind the host's own router gets
// a ticket for that same public address but reaches the host from its LAN address: such a ticket
// is good from any LAN address (the internet cannot send from one).
inline Verdict Check(const std::string& ticket, const std::string& listingId, const std::string& token, const uint8_t sourceIp[4], int64_t nowUnix,
                     const uint8_t* hostPublic = nullptr) {
    if (ticket.size() < 20 || ticket.size() > 120) return Verdict::Malformed;
    for (char c : ticket)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '.')) return Verdict::Malformed;
    const size_t macDot = ticket.rfind('.');
    if (macDot == std::string::npos || ticket.size() - macDot - 1 != 32) return Verdict::Malformed;
    const std::string body = ticket.substr(0, macDot), mac = ticket.substr(macDot + 1);
    // v1 . id . issued . nonce . a . b . c . d
    std::string part[8];
    size_t at = 0;
    for (int i = 0; i < 8; ++i) {
        const size_t dot = i < 7 ? body.find('.', at) : std::string::npos;
        if (i < 7 && dot == std::string::npos) return Verdict::Malformed;
        part[i] = body.substr(at, i < 7 ? dot - at : std::string::npos);
        at = dot + 1;
        if (part[i].empty()) return Verdict::Malformed;
    }
    if (part[0] != "v1" || part[1].size() != 16) return Verdict::Malformed;
    if (part[1] != listingId) return Verdict::OtherListing;
    int64_t issued = 0;
    for (char c : part[2]) { if (c < '0' || c > '9' || issued > 100000000000LL) return Verdict::Malformed; issued = issued * 10 + (c - '0'); }
    uint8_t bound[4];
    if (!ParseIpv4(part[4] + "." + part[5] + "." + part[6] + "." + part[7], bound)) return Verdict::Malformed;
    // the mac first: nothing below is believed from an unsigned ticket
    uint8_t digest[32];
    HmacSha256(token, body, digest);
    const std::string want = Hex(digest, 16);
    unsigned diff = 0;
    for (size_t i = 0; i < 32; ++i) diff |= static_cast<unsigned>(want[i] ^ mac[i]);
    if (diff) return Verdict::BadMac;
    const int64_t age = nowUnix - issued;
    if (age > kWindowS || age < -kWindowS) return Verdict::Stale;
    if (bound[0] != 127 && std::memcmp(bound, sourceIp, 4) != 0) {
        const bool sameRouter = hostPublic && std::memcmp(bound, hostPublic, 4) == 0 && IsLan(sourceIp);
        if (!sameRouter) return Verdict::OtherAddress;
    }
    return Verdict::Ok;
}

}  // namespace coop_ticket
