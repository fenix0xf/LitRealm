#pragma once

#include "pch.hpp"

#ifdef _WIN32
    #include <windows.h>
#endif

namespace litrealm
{
    inline std::expected<void, std::string> atomic_replace(const std::filesystem::path& tmp,
                                                           const std::filesystem::path& target)
    {
#ifdef _WIN32
        if (!::MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            std::error_code rm_ec;
            std::filesystem::remove(tmp, rm_ec);
            return std::unexpected{std::format("MoveFileExW failed: {}", static_cast<unsigned long>(::GetLastError()))};
        }
        return {};
#else
        std::error_code ec;
        std::filesystem::rename(tmp, target, ec);
        if (ec)
        {
            std::error_code rm_ec;
            std::filesystem::remove(tmp, rm_ec);
            return std::unexpected{ec.message()};
        }
        return {};
#endif
    }
}
