#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "lib/miniz/miniz.h"

namespace litrealm::convert
{
    // In-memory ZIP builder over miniz using mz_zip_writer_add_read_buf_callback.
    // Avoids miniz's non-thread-safe localtime() call (pFile_time = nullptr) and writes
    // exact Local File Header CRC/sizes without a Data Descriptor (required by EPUB OCF
    // for the uncompressed entry 0 "mimetype").
    class zip_writer
    {
    public:
        zip_writer() = default;
        ~zip_writer();

        zip_writer(const zip_writer&)            = delete;
        zip_writer& operator=(const zip_writer&) = delete;

        std::expected<void, std::string> begin();

        // Adds an entry stored uncompressed (MZ_NO_COMPRESSION) with ASCII filename flag
        // when `ascii_filename` is true.
        std::expected<void, std::string> add_stored(std::string_view name,
                                                    std::string_view text,
                                                    bool             ascii_filename = false);

        // Adds a deflated entry (MZ_DEFAULT_LEVEL).
        std::expected<void, std::string> add_deflated(std::string_view           name,
                                                      std::span<const std::byte> data,
                                                      bool                       ascii_filename = false);

        std::expected<void, std::string> add_deflated(std::string_view name,
                                                      std::string_view text,
                                                      bool             ascii_filename = false);

        std::expected<std::vector<std::byte>, std::string> finish();

    private:
        std::expected<void, std::string> add_entry(std::string_view           name,
                                                   std::span<const std::byte> data,
                                                   mz_uint                    level_and_flags);

        void abort_archive() noexcept;

        mz_zip_archive         m_archive{};
        std::vector<std::byte> m_buffer;
        bool                   m_open{};
    };
}
