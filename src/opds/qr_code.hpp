#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace litrealm::opds
{
    struct qr_matrix
    {
        int                  version{}; // 1..4
        int                  size{};    // 21, 25, 29, 33
        int                  mask{};    // 0..7
        std::vector<uint8_t> modules;   // row-major size*size; 1 = dark, 0 = light

        [[nodiscard]] bool at(const int x, const int y) const noexcept
        {
            if (x < 0 || y < 0 || x >= size || y >= size) return false;
            return modules[static_cast<size_t>(y * size + x)] != 0;
        }
    };

    // Pure C++23 ISO/IEC 18004 Byte-mode QR Code encoder for Versions 1-4, ECC-L (up to 78 UTF-8 bytes).
    [[nodiscard]] std::expected<qr_matrix, std::string> encode_qr_v1_v4_l(std::string_view payload);
}
