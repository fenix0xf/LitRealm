#include "pch.hpp"

#include "opds/qr_code.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdlib>

namespace litrealm::opds
{
    namespace
    {
        struct qr_version_params
        {
            int version;
            int size;
            int data_codewords;
            int ecc_codewords;
            int max_byte_payload;
            int align_center; // 0 for v1; single alignment center (p, p) for v2-v4
        };

        // ISO/IEC 18004 Table 7 & Table 9 (ECC Level L, Versions 1..4 — all strictly 1 RS block).
        constexpr std::array<qr_version_params, 4> version_table{{
            {1, 21, 19, 7, 17, 0},
            {2, 25, 34, 10, 32, 18},
            {3, 29, 55, 15, 53, 22},
            {4, 33, 80, 20, 78, 26},
        }};

        // GF(256) multiplication modulo x^8 + x^4 + x^3 + x^2 + 1 (0x11D).
        constexpr uint8_t gf_mul(uint8_t a, uint8_t b) noexcept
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

        // Computes Reed-Solomon ECC remainder bytes of length `ecc_len` for 1-block QR code.
        std::vector<uint8_t> rs_compute_ecc(const std::vector<uint8_t>& data, const int ecc_len)
        {
            // Generator polynomial: prod_{i=0..ecc_len-1} (x - alpha^i), stored without leading 1.
            std::vector<uint8_t> gen(static_cast<size_t>(ecc_len), 0);
            gen.back() = 1;
            uint8_t root = 1;
            for (int i = 0; i < ecc_len; ++i)
            {
                for (int j = 0; j < ecc_len; ++j)
                {
                    gen[static_cast<size_t>(j)] = gf_mul(gen[static_cast<size_t>(j)], root);
                    if (j + 1 < ecc_len)
                    {
                        gen[static_cast<size_t>(j)] ^= gen[static_cast<size_t>(j + 1)];
                    }
                }
                root = gf_mul(root, 0x02u);
            }

            std::vector<uint8_t> rem(static_cast<size_t>(ecc_len), 0);
            for (const uint8_t byte : data)
            {
                const uint8_t factor = static_cast<uint8_t>(byte ^ rem[0]);
                for (int j = 0; j + 1 < ecc_len; ++j)
                {
                    rem[static_cast<size_t>(j)] = rem[static_cast<size_t>(j + 1)];
                }
                rem.back() = 0;
                for (int j = 0; j < ecc_len; ++j)
                {
                    rem[static_cast<size_t>(j)] ^= gf_mul(gen[static_cast<size_t>(j)], factor);
                }
            }
            return rem;
        }

        // 15-bit BCH(15, 5) format information for ECC-L (2-bit indicator `01`) and mask (0..7).
        constexpr uint32_t format_bits_ecc_l(const int mask) noexcept
        {
            const uint32_t data = (0x01u << 3) | static_cast<uint32_t>(mask & 7); // ECC-L = 01
            uint32_t       rem  = data;
            for (int i = 0; i < 10; ++i)
            {
                rem = (rem << 1) ^ ((rem >> 9) * 0x537u);
            }
            return ((data << 10) | rem) ^ 0x5412u;
        }

        bool mask_condition(const int mask, const int x, const int y) noexcept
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

        void write_format_bits(std::vector<uint8_t>& grid, const int size, const int mask)
        {
            const uint32_t bits = format_bits_ecc_l(mask);
            auto set = [&](const int x, const int y, const bool dark)
            {
                grid[static_cast<size_t>(y * size + x)] = dark ? 1u : 0u;
            };

            // First copy: around top-left finder.
            for (int i = 0; i <= 5; ++i)  set(8, i, ((bits >> i) & 1u) != 0);
            set(8, 7, ((bits >> 6) & 1u) != 0);
            set(8, 8, ((bits >> 7) & 1u) != 0);
            set(7, 8, ((bits >> 8) & 1u) != 0);
            for (int i = 9; i < 15; ++i)  set(14 - i, 8, ((bits >> i) & 1u) != 0);

            // Second copy: bottom-left vertical & top-right horizontal.
            for (int i = 0; i < 8; ++i)   set(size - 1 - i, 8, ((bits >> i) & 1u) != 0);
            for (int i = 8; i < 15; ++i)  set(8, size - 15 + i, ((bits >> i) & 1u) != 0);
            // Fixed dark module at (8, size - 8).
            set(8, size - 8, true);
        }

        int compute_penalty(const std::vector<uint8_t>& grid, const int size)
        {
            auto at = [&](const int x, const int y) noexcept -> uint8_t
            {
                return grid[static_cast<size_t>(y * size + x)];
            };

            int penalty = 0;

            // Rule 1: 5+ consecutive same-color modules in rows and columns.
            for (int y = 0; y < size; ++y)
            {
                int run_color = at(0, y);
                int run_len   = 1;
                for (int x = 1; x < size; ++x)
                {
                    if (at(x, y) == run_color)
                    {
                        ++run_len;
                    }
                    else
                    {
                        if (run_len >= 5) penalty += 3 + (run_len - 5);
                        run_color = at(x, y);
                        run_len   = 1;
                    }
                }
                if (run_len >= 5) penalty += 3 + (run_len - 5);
            }

            for (int x = 0; x < size; ++x)
            {
                int run_color = at(x, 0);
                int run_len   = 1;
                for (int y = 1; y < size; ++y)
                {
                    if (at(x, y) == run_color)
                    {
                        ++run_len;
                    }
                    else
                    {
                        if (run_len >= 5) penalty += 3 + (run_len - 5);
                        run_color = at(x, y);
                        run_len   = 1;
                    }
                }
                if (run_len >= 5) penalty += 3 + (run_len - 5);
            }

            // Rule 2: 2x2 blocks of same color.
            for (int y = 0; y + 1 < size; ++y)
            {
                for (int x = 0; x + 1 < size; ++x)
                {
                    const uint8_t c = at(x, y);
                    if (c == at(x + 1, y) && c == at(x, y + 1) && c == at(x + 1, y + 1))
                    {
                        penalty += 3;
                    }
                }
            }

            // Rule 3: finder-like 1:1:3:1:1 with 4 light modules on either side (11-module window).
            constexpr std::array<uint8_t, 11> pat_a{1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0};
            constexpr std::array<uint8_t, 11> pat_b{0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1};
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x + 11 <= size; ++x)
                {
                    bool ma = true;
                    bool mb = true;
                    for (int k = 0; k < 11; ++k)
                    {
                        const uint8_t v = at(x + k, y);
                        if (v != pat_a[static_cast<size_t>(k)]) ma = false;
                        if (v != pat_b[static_cast<size_t>(k)]) mb = false;
                    }
                    if (ma || mb) penalty += 40;
                }
            }
            for (int x = 0; x < size; ++x)
            {
                for (int y = 0; y + 11 <= size; ++y)
                {
                    bool ma = true;
                    bool mb = true;
                    for (int k = 0; k < 11; ++k)
                    {
                        const uint8_t v = at(x, y + k);
                        if (v != pat_a[static_cast<size_t>(k)]) ma = false;
                        if (v != pat_b[static_cast<size_t>(k)]) mb = false;
                    }
                    if (ma || mb) penalty += 40;
                }
            }

            // Rule 4: balance of dark vs light modules.
            int dark = 0;
            for (const uint8_t v : grid)
            {
                if (v) ++dark;
            }
            const int total = size * size;
            // ISO/IEC 18004 Rule 4: floor(|100 * dark / total - 50| / 5) * 10 == floor(|20 * dark - 10 * total| / total) * 10.
            const int k     = std::abs(dark * 20 - total * 10) / total;
            penalty += k * 10;

            return penalty;
        }
    }

    std::expected<qr_matrix, std::string> encode_qr_v1_v4_l(const std::string_view payload)
    {
        const qr_version_params* vp = nullptr;
        for (const auto& entry : version_table)
        {
            if (payload.size() <= static_cast<size_t>(entry.max_byte_payload))
            {
                vp = &entry;
                break;
            }
        }
        if (!vp)
        {
            return std::unexpected{"payload exceeds QR v1-v4 ECC-L capacity (78 bytes)"};
        }

        // 1. Build bit stream: Byte mode (0100) + 8-bit char count + payload + terminator + pad bytes.
        std::vector<uint8_t> bits;
        bits.reserve(static_cast<size_t>(vp->data_codewords) * 8);
        auto push_bits = [&](const uint32_t value, const int count)
        {
            for (int i = count - 1; i >= 0; --i)
            {
                bits.push_back(static_cast<uint8_t>((value >> i) & 1u));
            }
        };

        push_bits(0x4u, 4); // Byte mode
        push_bits(static_cast<uint32_t>(payload.size()), 8);
        for (const unsigned char c : payload)
        {
            push_bits(c, 8);
        }

        const size_t capacity_bits = static_cast<size_t>(vp->data_codewords) * 8;
        const size_t term_bits     = std::min<size_t>(4, capacity_bits - bits.size());
        push_bits(0, static_cast<int>(term_bits));
        while ((bits.size() % 8) != 0)
        {
            bits.push_back(0);
        }

        std::vector<uint8_t> codewords;
        codewords.reserve(static_cast<size_t>(vp->data_codewords + vp->ecc_codewords));
        for (size_t i = 0; i < bits.size(); i += 8)
        {
            uint8_t b = 0;
            for (size_t j = 0; j < 8; ++j)
            {
                b = static_cast<uint8_t>((b << 1) | bits[i + j]);
            }
            codewords.push_back(b);
        }

        constexpr std::array<uint8_t, 2> pad_bytes{0xECu, 0x11u};
        for (size_t pi = 0; codewords.size() < static_cast<size_t>(vp->data_codewords); ++pi)
        {
            codewords.push_back(pad_bytes[pi & 1u]);
        }

        // 2. Append Reed-Solomon ECC codewords (1 block for all v1-v4 ECC-L).
        const auto ecc = rs_compute_ecc(codewords, vp->ecc_codewords);
        codewords.insert(codewords.end(), ecc.begin(), ecc.end());

        // 3. Place function patterns on base grid.
        const int            size    = vp->size;
        const size_t         usize   = static_cast<size_t>(size);
        const size_t         grid_sz = usize * usize;
        std::vector<uint8_t> base(grid_sz, 0);
        std::vector<uint8_t> is_func(grid_sz, 0);

        auto set_func = [&](const int x, const int y, const bool dark)
        {
            if (x < 0 || y < 0 || x >= size || y >= size) return;
            const size_t idx = static_cast<size_t>(y) * usize + static_cast<size_t>(x);
            if (idx >= grid_sz) return;
            base[idx]    = dark ? 1u : 0u;
            is_func[idx] = 1u;
        };

        auto draw_finder = [&](const int cx, const int cy)
        {
            for (int dy = -4; dy <= 4; ++dy)
            {
                for (int dx = -4; dx <= 4; ++dx)
                {
                    const int dist = std::max(std::abs(dx), std::abs(dy));
                    const bool dark = (dist != 2 && dist != 4);
                    set_func(cx + dx, cy + dy, dark);
                }
            }
        };

        // Timing patterns first (overwritten cleanly by finders where they meet).
        for (int i = 0; i < size; ++i)
        {
            set_func(6, i, (i % 2) == 0);
            set_func(i, 6, (i % 2) == 0);
        }

        // Three finder patterns centered at (3,3), (size-4,3), (3,size-4).
        draw_finder(3, 3);
        draw_finder(size - 4, 3);
        draw_finder(3, size - 4);

        // Alignment pattern for versions 2..4 at (p, p).
        if (vp->align_center > 0)
        {
            const int p = vp->align_center;
            for (int dy = -2; dy <= 2; ++dy)
            {
                for (int dx = -2; dx <= 2; ++dx)
                {
                    const int dist = std::max(std::abs(dx), std::abs(dy));
                    set_func(p + dx, p + dy, dist != 1);
                }
            }
        }

        // Reserve format info strips + fixed dark module.
        for (int i = 0; i <= 8; ++i)
        {
            if (i != 6)
            {
                set_func(8, i, false);
                set_func(i, 8, false);
            }
        }
        for (int i = 0; i < 8; ++i)
        {
            set_func(size - 1 - i, 8, false);
            set_func(8, size - 1 - i, false);
        }
        set_func(8, size - 8, true);

        // 4. Zigzag data placement (2-column strips right-to-left, skipping col 6).
        size_t bit_idx = 0;
        const size_t total_bits = codewords.size() * 8;
        bool upward = true;

        for (int right = size - 1; right >= 1; right -= 2)
        {
            if (right == 6) right = 5;
            for (int vert = 0; vert < size; ++vert)
            {
                const int y = upward ? (size - 1 - vert) : vert;
                for (int j = 0; j < 2; ++j)
                {
                    const int x = right - j;
                    if (is_func[static_cast<size_t>(y * size + x)])
                    {
                        continue;
                    }
                    bool dark = false;
                    if (bit_idx < total_bits)
                    {
                        dark = ((codewords[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1u) != 0;
                        ++bit_idx;
                    }
                    base[static_cast<size_t>(y * size + x)] = dark ? 1u : 0u;
                }
            }
            upward = !upward;
        }

        // 5. Evaluate all 8 masks and choose the one with minimal ISO/IEC 18004 penalty.
        int                  best_mask    = 0;
        int                  best_penalty = INT_MAX;
        std::vector<uint8_t> best_grid;

        for (int mask = 0; mask < 8; ++mask)
        {
            std::vector<uint8_t> candidate = base;
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const size_t idx = static_cast<size_t>(y * size + x);
                    if (!is_func[idx] && mask_condition(mask, x, y))
                    {
                        candidate[idx] ^= 1u;
                    }
                }
            }
            write_format_bits(candidate, size, mask);

            const int penalty = compute_penalty(candidate, size);
            if (penalty < best_penalty)
            {
                best_penalty = penalty;
                best_mask    = mask;
                best_grid    = std::move(candidate);
            }
        }

        return qr_matrix{
            .version = vp->version,
            .size    = size,
            .mask    = best_mask,
            .modules = std::move(best_grid),
        };
    }
}
