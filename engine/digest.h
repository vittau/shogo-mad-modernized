// MD5 and SHA-1, for checking what GOG's installer unpacks (RFC 1321, RFC 3174).
#ifndef SHOGO_ENGINE_DIGEST_H
#define SHOGO_ENGINE_DIGEST_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace shogo {

// What the two share: 64-byte blocks, and the message's length at its end.
template <class Hash, bool BigEndian> class BlockDigest {
public:
    void update(const void *data, size_t n)
    {
        const uint8_t *p = static_cast<const uint8_t *>(data);
        m_length += n;
        while (n) {
            const size_t take = std::min(n, sizeof m_block - m_used);
            memcpy(m_block + m_used, p, take);
            m_used += take, p += take, n -= take;
            if (m_used == sizeof m_block) {
                static_cast<Hash *>(this)->block(m_block);
                m_used = 0;
            }
        }
    }

protected:
    void finish(uint32_t *state, int words, uint8_t *out)
    {
        const uint64_t bits = m_length * 8;
        const uint8_t one = 0x80, zero = 0;
        update(&one, 1);
        while (m_used != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = uint8_t(bits >> (BigEndian ? 56 - 8 * i : 8 * i));
        update(len, 8);
        for (int i = 0; i < words * 4; ++i) out[i] = uint8_t(state[i / 4] >> (BigEndian ? 24 - 8 * (i % 4) : 8 * (i % 4)));
    }
    static uint32_t rotl(uint32_t v, int n) { return v << n | v >> (32 - n); }

private:
    uint8_t m_block[64];
    size_t m_used = 0;
    uint64_t m_length = 0;
};

class Md5 : public BlockDigest<Md5, false> {
public:
    static constexpr int kSize = 16;
    void final(uint8_t out[kSize]) { finish(m, 4, out); }
    void block(const uint8_t *p)
    {
        static const int shift[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
        static const struct Table {
            uint32_t k[64];
            Table() { for (int i = 0; i < 64; ++i) k[i] = uint32_t(std::floor(std::fabs(std::sin(double(i + 1))) * 4294967296.0)); }
        } table;
        uint32_t w[16], a = m[0], b = m[1], c = m[2], d = m[3];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(p[i * 4]) | uint32_t(p[i * 4 + 1]) << 8 | uint32_t(p[i * 4 + 2]) << 16 | uint32_t(p[i * 4 + 3]) << 24;
        for (int i = 0; i < 64; ++i) {
            uint32_t f;
            int g;
            if (i < 16) f = (b & c) | (~b & d), g = i;
            else if (i < 32) f = (d & b) | (~d & c), g = (5 * i + 1) % 16;
            else if (i < 48) f = b ^ c ^ d, g = (3 * i + 5) % 16;
            else f = c ^ (b | ~d), g = (7 * i) % 16;
            const uint32_t next = b + rotl(a + f + table.k[i] + w[g], shift[i / 16][i % 4]);
            a = d, d = c, c = b, b = next;
        }
        m[0] += a, m[1] += b, m[2] += c, m[3] += d;
    }

private:
    uint32_t m[4] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476};
};

class Sha1 : public BlockDigest<Sha1, true> {
public:
    static constexpr int kSize = 20;
    void final(uint8_t out[kSize]) { finish(m, 5, out); }
    void block(const uint8_t *p)
    {
        uint32_t w[80], a = m[0], b = m[1], c = m[2], d = m[3], e = m[4];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | uint32_t(p[i * 4 + 3]);
        for (int i = 16; i < 80; ++i) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) f = (b & c) | (~b & d), k = 0x5A827999;
            else if (i < 40) f = b ^ c ^ d, k = 0x6ED9EBA1;
            else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
            else f = b ^ c ^ d, k = 0xCA62C1D6;
            const uint32_t next = rotl(a, 5) + f + e + k + w[i];
            e = d, d = c, c = rotl(b, 30), b = a, a = next;
        }
        m[0] += a, m[1] += b, m[2] += c, m[3] += d, m[4] += e;
    }

private:
    uint32_t m[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
};

}  // namespace shogo

#endif
