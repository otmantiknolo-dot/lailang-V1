#include "stdlib_crypto.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace lailang {

namespace {

using Bytes = std::vector<uint8_t>;

std::string to_hex(const uint8_t* data, size_t len) {
    static constexpr char lut[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(lut[(data[i] >> 4) & 0xF]);
        out.push_back(lut[data[i] & 0xF]);
    }
    return out;
}

bool from_hex(const std::string& hex, Bytes& out) {
    if (hex.size() % 2 != 0) return false;
    out.clear();
    out.reserve(hex.size() / 2);
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = nib(hex[i]), lo = nib(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return true;
}

bool ct_equal(const uint8_t* a, const uint8_t* b, size_t len) {
    uint8_t diff = 0;
    for (size_t i = 0; i < len; ++i) diff |= (a[i] ^ b[i]);
    return diff == 0;
}

void csprng_fill(uint8_t* out, size_t len) {
    std::ifstream urand("/dev/urandom", std::ios::binary);
    if (urand) {
        urand.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(len));
        if (static_cast<size_t>(urand.gcount()) == len) return;
    }
    std::random_device rd;
    for (size_t i = 0; i < len; ++i) out[i] = static_cast<uint8_t>(rd() & 0xFF);
}

// ==================== SHA-256 (Raw 32 bytes) ====================
std::array<uint8_t, 32> sha256_raw(const uint8_t* data, size_t len) {
    static constexpr uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    auto rotr = [](uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); };
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};

    Bytes msg(data, data + len);
    uint64_t bit_len = static_cast<uint64_t>(len) * 8ULL;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56) msg.push_back(0x00);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bit_len >> (i * 8)) & 0xFF));

    for (size_t chunk = 0; chunk < msg.size(); chunk += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(msg[chunk + i * 4]) << 24) |
                   (static_cast<uint32_t>(msg[chunk + i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(msg[chunk + i * 4 + 2]) << 8) |
                   (static_cast<uint32_t>(msg[chunk + i * 4 + 3]));
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], hh=h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t temp1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t temp2 = S0 + maj;
            hh=g; g=f; f=e; e=d+temp1; d=c; c=b; b=a; a=temp1+temp2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }

    std::array<uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[i * 4]     = static_cast<uint8_t>((h[i] >> 24) & 0xFF);
        out[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xFF);
        out[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xFF);
        out[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xFF);
    }
    return out;
}

// ==================== HMAC-SHA256 (RFC 2104) ====================
std::array<uint8_t, 32> hmac_sha256_raw(const uint8_t* key, size_t key_len,
                                        const uint8_t* msg, size_t msg_len) {
    std::array<uint8_t, 64> k_block{};
    if (key_len > 64) {
        auto kh = sha256_raw(key, key_len);
        std::copy(kh.begin(), kh.end(), k_block.begin());
    } else {
        std::copy(key, key + key_len, k_block.begin());
    }

    Bytes inner;
    inner.reserve(64 + msg_len);
    for (size_t i = 0; i < 64; ++i) inner.push_back(k_block[i] ^ 0x36);
    inner.insert(inner.end(), msg, msg + msg_len);
    auto ih = sha256_raw(inner.data(), inner.size());

    std::array<uint8_t, 64 + 32> outer{};
    for (size_t i = 0; i < 64; ++i) outer[i] = k_block[i] ^ 0x5c;
    std::copy(ih.begin(), ih.end(), outer.begin() + 64);
    return sha256_raw(outer.data(), outer.size());
}

// ==================== PBKDF2-HMAC-SHA256 (32-byte key) ====================
std::array<uint8_t, 32> pbkdf2_sha256_32(const uint8_t* pass, size_t pass_len,
                                         const uint8_t* salt, size_t salt_len,
                                         uint32_t iterations) {
    Bytes salt_block(salt, salt + salt_len);
    salt_block.push_back(0);
    salt_block.push_back(0);
    salt_block.push_back(0);
    salt_block.push_back(1);

    auto u = hmac_sha256_raw(pass, pass_len, salt_block.data(), salt_block.size());
    auto t = u;
    for (uint32_t i = 1; i < iterations; ++i) {
        u = hmac_sha256_raw(pass, pass_len, u.data(), u.size());
        for (size_t j = 0; j < 32; ++j) t[j] ^= u[j];
    }
    return t;
}

// ==================== ChaCha20 (RFC 8439) ====================
inline uint32_t load_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
inline void store_le32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}
inline uint32_t rotl32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

inline void qround(uint32_t& a, uint32_t& b, uint32_t& c, uint32_t& d) {
    a += b; d ^= a; d = rotl32(d, 16);
    c += d; b ^= c; b = rotl32(b, 12);
    a += b; d ^= a; d = rotl32(d, 8);
    c += d; b ^= c; b = rotl32(b, 7);
}

std::array<uint8_t, 64> chacha20_block(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12]) {
    uint32_t st[16] = {
        0x61707865, 0x3320646e, 0x79622d32, 0x6b206574,
        load_le32(key), load_le32(key + 4), load_le32(key + 8), load_le32(key + 12),
        load_le32(key + 16), load_le32(key + 20), load_le32(key + 24), load_le32(key + 28),
        counter, load_le32(nonce), load_le32(nonce + 4), load_le32(nonce + 8)
    };
    uint32_t w[16];
    std::copy(st, st + 16, w);
    for (int i = 0; i < 10; ++i) {
        qround(w[0], w[4], w[8],  w[12]);
        qround(w[1], w[5], w[9],  w[13]);
        qround(w[2], w[6], w[10], w[14]);
        qround(w[3], w[7], w[11], w[15]);
        qround(w[0], w[5], w[10], w[15]);
        qround(w[1], w[6], w[11], w[12]);
        qround(w[2], w[7], w[8],  w[13]);
        qround(w[3], w[4], w[9],  w[14]);
    }
    std::array<uint8_t, 64> out{};
    for (int i = 0; i < 16; ++i) store_le32(out.data() + i * 4, w[i] + st[i]);
    return out;
}

void chacha20_xor(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12],
                  const uint8_t* in, uint8_t* out, size_t len) {
    for (size_t off = 0; off < len; off += 64) {
        auto ks = chacha20_block(key, counter++, nonce);
        size_t n = std::min<size_t>(64, len - off);
        for (size_t i = 0; i < n; ++i) out[off + i] = in[off + i] ^ ks[i];
    }
}

// ==================== Poly1305 (RFC 8439, 130-bit 5x26-bit limbs) ====================
std::array<uint8_t, 16> poly1305_mac(const uint8_t key[32], const uint8_t* msg, size_t len) {
    uint32_t r0 = (load_le32(key + 0)) & 0x3ffffff;
    uint32_t r1 = (load_le32(key + 3) >> 2) & 0x3ffff03;
    uint32_t r2 = (load_le32(key + 6) >> 4) & 0x3ffc0ff;
    uint32_t r3 = (load_le32(key + 9) >> 6) & 0x3f03fff;
    uint32_t r4 = (load_le32(key + 12) >> 8) & 0x00fffff;

    uint32_t s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;
    uint32_t h0 = 0, h1 = 0, h2 = 0, h3 = 0, h4 = 0;

    size_t off = 0;
    while (off < len) {
        uint8_t block[17]{};
        size_t n = std::min<size_t>(16, len - off);
        std::memcpy(block, msg + off, n);
        block[n] = 1;
        off += n;

        uint32_t hibit = (n == 16) ? (1u << 24) : 0u;
        h0 += load_le32(block + 0) & 0x3ffffff;
        h1 += (load_le32(block + 3) >> 2) & 0x3ffffff;
        h2 += (load_le32(block + 6) >> 4) & 0x3ffffff;
        h3 += (load_le32(block + 9) >> 6) & 0x3ffffff;
        h4 += (load_le32(block + 12) >> 8) | hibit;

        uint64_t d0 = uint64_t(h0)*r0 + uint64_t(h1)*s4 + uint64_t(h2)*s3 + uint64_t(h3)*s2 + uint64_t(h4)*s1;
        uint64_t d1 = uint64_t(h0)*r1 + uint64_t(h1)*r0 + uint64_t(h2)*s4 + uint64_t(h3)*s3 + uint64_t(h4)*s2;
        uint64_t d2 = uint64_t(h0)*r2 + uint64_t(h1)*r1 + uint64_t(h2)*r0 + uint64_t(h3)*s4 + uint64_t(h4)*s3;
        uint64_t d3 = uint64_t(h0)*r3 + uint64_t(h1)*r2 + uint64_t(h2)*r1 + uint64_t(h3)*r0 + uint64_t(h4)*s4;
        uint64_t d4 = uint64_t(h0)*r4 + uint64_t(h1)*r3 + uint64_t(h2)*r2 + uint64_t(h3)*r1 + uint64_t(h4)*r0;

        uint32_t c;
        c = static_cast<uint32_t>(d0 >> 26); h0 = static_cast<uint32_t>(d0) & 0x3ffffff; d1 += c;
        c = static_cast<uint32_t>(d1 >> 26); h1 = static_cast<uint32_t>(d1) & 0x3ffffff; d2 += c;
        c = static_cast<uint32_t>(d2 >> 26); h2 = static_cast<uint32_t>(d2) & 0x3ffffff; d3 += c;
        c = static_cast<uint32_t>(d3 >> 26); h3 = static_cast<uint32_t>(d3) & 0x3ffffff; d4 += c;
        c = static_cast<uint32_t>(d4 >> 26); h4 = static_cast<uint32_t>(d4) & 0x3ffffff; h0 += c * 5;
        c = h0 >> 26; h0 &= 0x3ffffff; h1 += c;
    }

    uint32_t c;
    c = h1 >> 26; h1 &= 0x3ffffff; h2 += c;
    c = h2 >> 26; h2 &= 0x3ffffff; h3 += c;
    c = h3 >> 26; h3 &= 0x3ffffff; h4 += c;
    c = h4 >> 26; h4 &= 0x3ffffff; h0 += c * 5;
    c = h0 >> 26; h0 &= 0x3ffffff; h1 += c;

    uint32_t g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffff;
    uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffff;
    uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffff;
    uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffff;
    uint32_t g4 = h4 + c - (1u << 26);

    uint32_t mask = (g4 >> 31) - 1;
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
    mask = ~mask;
    h0 = (h0 & mask) | g0;
    h1 = (h1 & mask) | g1;
    h2 = (h2 & mask) | g2;
    h3 = (h3 & mask) | g3;
    h4 = (h4 & mask) | g4;

    uint32_t f0 = (h0 | (h1 << 26));
    uint32_t f1 = ((h1 >> 6) | (h2 << 20));
    uint32_t f2 = ((h2 >> 12) | (h3 << 14));
    uint32_t f3 = ((h3 >> 18) | (h4 << 8));

    uint64_t t;
    t = uint64_t(f0) + load_le32(key + 16); f0 = static_cast<uint32_t>(t);
    t = uint64_t(f1) + load_le32(key + 20) + (t >> 32); f1 = static_cast<uint32_t>(t);
    t = uint64_t(f2) + load_le32(key + 24) + (t >> 32); f2 = static_cast<uint32_t>(t);
    t = uint64_t(f3) + load_le32(key + 28) + (t >> 32); f3 = static_cast<uint32_t>(t);

    std::array<uint8_t, 16> tag{};
    store_le32(tag.data() + 0, f0);
    store_le32(tag.data() + 4, f1);
    store_le32(tag.data() + 8, f2);
    store_le32(tag.data() + 12, f3);
    return tag;
}

std::array<uint8_t, 16> aead_poly_tag(const uint8_t key[32], const uint8_t nonce[12],
                                      const uint8_t* aad, size_t aad_len,
                                      const uint8_t* ct, size_t ct_len) {
    auto poly_block = chacha20_block(key, 0, nonce);
    Bytes mac_data;
    auto append_pad16 = [&](const uint8_t* p, size_t n) {
        mac_data.insert(mac_data.end(), p, p + n);
        size_t rem = n % 16;
        if (rem) mac_data.insert(mac_data.end(), 16 - rem, 0);
    };
    append_pad16(aad, aad_len);
    append_pad16(ct, ct_len);
    uint8_t lens[16]{};
    for (int i = 0; i < 8; ++i) lens[i] = static_cast<uint8_t>((uint64_t(aad_len) >> (i * 8)) & 0xFF);
    for (int i = 0; i < 8; ++i) lens[8 + i] = static_cast<uint8_t>((uint64_t(ct_len) >> (i * 8)) & 0xFF);
    mac_data.insert(mac_data.end(), lens, lens + 16);
    return poly1305_mac(poly_block.data(), mac_data.data(), mac_data.size());
}

}  // namespace

void register_crypto_stdlib(Environment& globals) {
    // achwa2i_amin(n_bytes) -> hex string
    globals.set("achwa2i_amin", std::make_shared<NativeFunc>(NativeFunc{
        "achwa2i_amin", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_number()) throw RuntimeError("achwa2i_amin(tol) khasha raqm", line);
            int n = static_cast<int>(std::get<double>(args[0].data));
            if (n < 1 || n > 1024) throw RuntimeError("achwa2i_amin: tol khasso ikon bin 1 w 1024", line);
            Bytes buf(static_cast<size_t>(n));
            csprng_fill(buf.data(), buf.size());
            return Value(to_hex(buf.data(), buf.size()));
        }
    }));

    // hmac_sha256(miftah, nas) -> 64-char hex
    globals.set("hmac_sha256", std::make_shared<NativeFunc>(NativeFunc{
        "hmac_sha256", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_string())
                throw RuntimeError("hmac_sha256(miftah, nas) khasha nosus", line);
            const auto& k = std::get<std::string>(args[0].data);
            const auto& m = std::get<std::string>(args[1].data);
            auto mac = hmac_sha256_raw(
                reinterpret_cast<const uint8_t*>(k.data()), k.size(),
                reinterpret_cast<const uint8_t*>(m.data()), m.size());
            return Value(to_hex(mac.data(), mac.size()));
        }
    }));

    // pbkdf2(kalmat_ser, milh, dawarat=10000) -> 64-char hex
    globals.set("pbkdf2", std::make_shared<NativeFunc>(NativeFunc{
        "pbkdf2", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.size() < 2 || args.size() > 3 || !args[0].is_string() || !args[1].is_string())
                throw RuntimeError("pbkdf2(kalmat_ser, milh, dawarat) khasha 2-3 arguments", line);
            uint32_t iters = 10000;
            if (args.size() == 3) {
                if (!args[2].is_number()) throw RuntimeError("pbkdf2: dawarat khasha raqm", line);
                double d = std::get<double>(args[2].data);
                if (d < 1 || d > 1000000) throw RuntimeError("pbkdf2: dawarat bin 1 w 1000000", line);
                iters = static_cast<uint32_t>(d);
            }
            const auto& p = std::get<std::string>(args[0].data);
            const auto& s = std::get<std::string>(args[1].data);
            auto dk = pbkdf2_sha256_32(
                reinterpret_cast<const uint8_t*>(p.data()), p.size(),
                reinterpret_cast<const uint8_t*>(s.data()), s.size(), iters);
            return Value(to_hex(dk.data(), dk.size()));
        }
    }));

    // chaffer(nas, miftah) -> "LC1:<hex(salt16||nonce12||ct||tag16)>"
    globals.set("chaffer", std::make_shared<NativeFunc>(NativeFunc{
        "chaffer", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_string())
                throw RuntimeError("chaffer(nas, miftah) khasha nosus", line);
            const auto& pt = std::get<std::string>(args[0].data);
            const auto& pw = std::get<std::string>(args[1].data);

            uint8_t salt[16], nonce[12];
            csprng_fill(salt, sizeof(salt));
            csprng_fill(nonce, sizeof(nonce));

            auto key = pbkdf2_sha256_32(
                reinterpret_cast<const uint8_t*>(pw.data()), pw.size(),
                salt, sizeof(salt), 10000);

            Bytes ct(pt.size());
            chacha20_xor(key.data(), 1, nonce,
                         reinterpret_cast<const uint8_t*>(pt.data()), ct.data(), ct.size());

            const uint8_t aad[] = {'L', 'C', '1'};
            auto tag = aead_poly_tag(key.data(), nonce, aad, sizeof(aad), ct.data(), ct.size());

            Bytes blob;
            blob.reserve(16 + 12 + ct.size() + 16);
            blob.insert(blob.end(), salt, salt + 16);
            blob.insert(blob.end(), nonce, nonce + 12);
            blob.insert(blob.end(), ct.begin(), ct.end());
            blob.insert(blob.end(), tag.begin(), tag.end());
            return Value(std::string("LC1:") + to_hex(blob.data(), blob.size()));
        }
    }));

    // fekk_chifra(chifra, miftah) -> plaintext (throws on wrong key or tampered data)
    globals.set("fekk_chifra", std::make_shared<NativeFunc>(NativeFunc{
        "fekk_chifra", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_string())
                throw RuntimeError("fekk_chifra(chifra, miftah) khasha nosus", line);
            const auto& enc = std::get<std::string>(args[0].data);
            const auto& pw = std::get<std::string>(args[1].data);
            if (enc.rfind("LC1:", 0) != 0)
                throw RuntimeError("fekk_chifra: sighat chifra ghalta", line);

            Bytes blob;
            if (!from_hex(enc.substr(4), blob) || blob.size() < 44)
                throw RuntimeError("fekk_chifra: data naqsa wla mkhsora", line);

            const uint8_t* salt = blob.data();
            const uint8_t* nonce = blob.data() + 16;
            const uint8_t* ct = blob.data() + 28;
            size_t ct_len = blob.size() - 44;
            const uint8_t* tag = blob.data() + 28 + ct_len;

            auto key = pbkdf2_sha256_32(
                reinterpret_cast<const uint8_t*>(pw.data()), pw.size(),
                salt, 16, 10000);

            const uint8_t aad[] = {'L', 'C', '1'};
            auto expected = aead_poly_tag(key.data(), nonce, aad, sizeof(aad), ct, ct_len);
            if (!ct_equal(expected.data(), tag, 16))
                throw RuntimeError("fekk_chifra: miftah ghalat wla l-malaf tbeddel", line);

            Bytes pt(ct_len);
            chacha20_xor(key.data(), 1, nonce, ct, pt.data(), ct_len);
            return Value(std::string(reinterpret_cast<const char*>(pt.data()), pt.size()));
        }
    }));

    // constant_eq(a, b) -> bool (constant-time equality check)
    globals.set("constant_eq", std::make_shared<NativeFunc>(NativeFunc{
        "constant_eq", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_string())
                throw RuntimeError("constant_eq(a, b) khasha nosus", line);
            const auto& a = std::get<std::string>(args[0].data);
            const auto& b = std::get<std::string>(args[1].data);
            if (a.size() != b.size()) return Value(false);
            return Value(ct_equal(
                reinterpret_cast<const uint8_t*>(a.data()),
                reinterpret_cast<const uint8_t*>(b.data()), a.size()));
        }
    }));
}

}  // namespace lailang