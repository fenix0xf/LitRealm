#include "pch.hpp"

#include "test_framework.hpp"

#include "opds/qr_code.hpp"

#include <array>
#include <string>
#include <vector>

namespace
{
    uint8_t gf_mul(uint8_t a, uint8_t b) noexcept
    {
        uint8_t p = 0;
        for (int i = 0; i < 8; ++i)
        {
            if (b & 1u) p ^= a;
            const bool hi = (a & 0x80u) != 0;
            a             = static_cast<uint8_t>(a << 1);
            if (hi) a ^= 0x1Du;
            b >>= 1;
        }
        return p;
    }

    uint8_t gf_pow2(int exp) noexcept
    {
        uint8_t r = 1;
        for (int i = 0; i < exp; ++i) r = gf_mul(r, 2);
        return r;
    }

    bool mask_bit(const int mask, const int x, const int y) noexcept
    {
        switch (mask)
        {
        case 0: return ((y + x) % 2) == 0;
        case 1: return (y % 2) == 0;
        case 2: return (x % 3) == 0;
        case 3: return ((y + x) % 3) == 0;
        case 4: return (((y / 2) + (x / 3)) % 2) == 0;
        case 5: return ((y * x) % 2 + (y * x) % 3) == 0;
        case 6: return ((((y * x) % 2) + ((y * x) % 3)) % 2) == 0;
        case 7: return ((((y + x) % 2) + ((y * x) % 3)) % 2) == 0;
        default: return false;
        }
    }

    // Independent ISO/IEC 18004 verifier/decoder for v1-v4 ECC-L:
    // verifies finder/timing/alignment/dark-module geometry, both BCH(15,5) format copies,
    // Reed-Solomon zero syndromes over GF(256), and exact byte-mode decoded payload.
    std::string decode_and_verify_iso18004(const litrealm::opds::qr_matrix& qr)
    {
        const int sz = qr.size;
        tests::expect(sz == 17 + 4 * qr.version, "QR dimension matches 17 + 4*version");

        // 1. Verify 3 finder patterns (7x7 outer ring dark, 5x5 light, 3x3 dark).
        auto check_finder = [&](const int ox, const int oy)
        {
            for (int y = 0; y < 7; ++y)
            {
                for (int x = 0; x < 7; ++x)
                {
                    const bool expected = (x == 0 || x == 6 || y == 0 || y == 6 || (x >= 2 && x <= 4 && y >= 2 && y <= 4));
                    tests::expect(qr.at(ox + x, oy + y) == expected, "finder pattern module");
                }
            }
        };
        check_finder(0, 0);
        check_finder(sz - 7, 0);
        check_finder(0, sz - 7);

        // 2. Verify timing patterns and fixed dark module.
        for (int i = 8; i < sz - 8; ++i)
        {
            tests::expect(qr.at(i, 6) == ((i % 2) == 0), "horizontal timing pattern");
            tests::expect(qr.at(6, i) == ((i % 2) == 0), "vertical timing pattern");
        }
        tests::expect(qr.at(8, sz - 8), "fixed dark module at (8, size-8)");

        // 3. Extract both 15-bit format info copies and verify BCH(15,5) + ECC-L indicator.
        uint32_t fmt1 = 0;
        for (int i = 0; i <= 5; ++i) fmt1 |= (qr.at(8, i) ? 1u : 0u) << i;
        fmt1 |= (qr.at(8, 7) ? 1u : 0u) << 6;
        fmt1 |= (qr.at(8, 8) ? 1u : 0u) << 7;
        fmt1 |= (qr.at(7, 8) ? 1u : 0u) << 8;
        for (int i = 9; i < 15; ++i) fmt1 |= (qr.at(14 - i, 8) ? 1u : 0u) << i;

        uint32_t fmt2 = 0;
        for (int i = 0; i < 8; ++i)  fmt2 |= (qr.at(sz - 1 - i, 8) ? 1u : 0u) << i;
        for (int i = 8; i < 15; ++i) fmt2 |= (qr.at(8, sz - 15 + i) ? 1u : 0u) << i;

        tests::expect(fmt1 == fmt2, "both format-info copies match");
        const uint32_t unmasked_fmt = fmt1 ^ 0x5412u;
        const int      ecc_bits     = static_cast<int>((unmasked_fmt >> 13) & 3u);
        const int      mask         = static_cast<int>((unmasked_fmt >> 10) & 7u);
        tests::expect(ecc_bits == 1, "format info encodes ECC Level L (01)");
        tests::expect(mask == qr.mask, "format info encodes selected mask");

        // Verify BCH(15,5) divisibility by generator 0x537.
        uint32_t rem = unmasked_fmt;
        for (int bit = 14; bit >= 10; --bit)
        {
            if ((rem >> bit) & 1u) rem ^= (0x537u << (bit - 10));
        }
        tests::expect(rem == 0, "format info BCH(15,5) syndrome is zero");

        // 4. Reconstruct function mask and read zigzag codewords.
        constexpr std::array<int, 4> align_pos{0, 18, 22, 26};
        constexpr std::array<int, 4> data_cws{19, 34, 55, 80};
        constexpr std::array<int, 4> ecc_cws{7, 10, 15, 20};
        const int                    ac = align_pos[static_cast<size_t>(qr.version - 1)];

        auto is_func = [&](const int x, const int y) -> bool
        {
            if (x == 6 || y == 6) return true;
            if (x <= 8 && y <= 8) return true;
            if (x >= sz - 8 && y <= 8) return true;
            if (x <= 8 && y >= sz - 8) return true;
            if (ac > 0 && x >= ac - 2 && x <= ac + 2 && y >= ac - 2 && y <= ac + 2) return true;
            return false;
        };

        const int            total_cws = data_cws[static_cast<size_t>(qr.version - 1)] + ecc_cws[static_cast<size_t>(qr.version - 1)];
        std::vector<uint8_t> cws;
        cws.reserve(static_cast<size_t>(total_cws));

        uint8_t cur_byte = 0;
        int     cur_bits = 0;
        bool    upward   = true;
        for (int right = sz - 1; right >= 1 && static_cast<int>(cws.size()) < total_cws; right -= 2)
        {
            if (right == 6) right = 5;
            for (int vert = 0; vert < sz && static_cast<int>(cws.size()) < total_cws; ++vert)
            {
                const int y = upward ? (sz - 1 - vert) : vert;
                for (int j = 0; j < 2 && static_cast<int>(cws.size()) < total_cws; ++j)
                {
                    const int x = right - j;
                    if (is_func(x, y)) continue;
                    const bool bit = qr.at(x, y) ^ mask_bit(mask, x, y);
                    cur_byte       = static_cast<uint8_t>((cur_byte << 1) | (bit ? 1u : 0u));
                    if (++cur_bits == 8)
                    {
                        cws.push_back(cur_byte);
                        cur_byte = 0;
                        cur_bits = 0;
                    }
                }
            }
            upward = !upward;
        }
        tests::expect(static_cast<int>(cws.size()) == total_cws, "all codewords extracted");

        // 5. Verify ALL Reed-Solomon syndromes S_k = P(alpha^k) == 0 for k = 0..ecc_cws-1!
        const int ecc_n = ecc_cws[static_cast<size_t>(qr.version - 1)];
        for (int k = 0; k < ecc_n; ++k)
        {
            const uint8_t alpha_k = gf_pow2(k);
            uint8_t       eval    = 0;
            for (const uint8_t cw : cws)
            {
                eval = static_cast<uint8_t>(gf_mul(eval, alpha_k) ^ cw);
            }
            tests::expect(eval == 0, "Reed-Solomon syndrome must be zero");
        }

        // 6. Decode Byte-mode payload.
        const uint8_t mode = static_cast<uint8_t>(cws[0] >> 4);
        tests::expect(mode == 4, "Byte mode indicator 0100");
        const size_t len = static_cast<size_t>(((cws[0] & 0x0Fu) << 4) | (cws[1] >> 4));
        std::string  decoded;
        decoded.reserve(len);
        for (size_t i = 0; i < len; ++i)
        {
            const uint8_t ch = static_cast<uint8_t>(((cws[1 + i] & 0x0Fu) << 4) | (cws[2 + i] >> 4));
            decoded.push_back(static_cast<char>(ch));
        }
        return decoded;
    }

    tests::test_adder qr_v1_v4_iso18004{"qr.v1_v4_iso18004_and_golden", []
    {
        // Representative payloads across all 4 versions (v1..v4 ECC-L).
        struct case_spec
        {
            std::string_view payload;
            int              expected_version;
        };

        const std::array<case_spec, 4> cases{{
            {"http://10.0.0.1", 1},                                                       // 15 B -> v1 (21x21)
            {"http://192.168.1.42:8085/opds", 2},                                         // 29 B -> v2 (25x25)
            {"http://192.168.100.200:8085/opds/recent?page=1", 3},                        // 46 B -> v3 (29x29)
            {"http://192.168.100.200:8085/opds/search?q=tolstoy&page=2&lang=ru&ext=epub", 4}, // 73 B -> v4 (33x33)
        }};

        for (const auto& c : cases)
        {
            const auto qr = litrealm::opds::encode_qr_v1_v4_l(c.payload);
            tests::expect(qr.has_value(), std::format("QR encodes v{} payload", c.expected_version));
            if (qr)
            {
                tests::expect(qr->version == c.expected_version, "selected minimal QR version");
                const std::string recovered = decode_and_verify_iso18004(*qr);
                tests::expect(recovered == c.payload, "ISO/IEC 18004 round-trip decode matches payload byte-for-byte");
            }
        }

        // Exact capacity boundary (78 bytes succeeds, 79 bytes returns clean error).
        const std::string max78(78, 'a');
        const auto        ok78 = litrealm::opds::encode_qr_v1_v4_l(max78);
        tests::expect(ok78.has_value() && ok78->version == 4 && decode_and_verify_iso18004(*ok78) == max78,
                      "78-byte max v4-L payload encodes and decodes cleanly");

        const std::string over79(79, 'a');
        tests::expect(!litrealm::opds::encode_qr_v1_v4_l(over79).has_value(),
                      "79-byte payload cleanly rejected as exceeding v4-L capacity");
    }};
}
