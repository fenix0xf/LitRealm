#include "convert/zip_writer.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <limits>
#include <new>
#include <utility>

namespace litrealm::convert
{
    namespace
    {
        struct mem_read_source
        {
            const std::byte* data{};
            size_t           size{};
        };

        size_t vector_write_callback(void* opaque, const mz_uint64 file_ofs, const void* buf, const size_t n) noexcept
        {
            if (n == 0)
            {
                return 0;
            }

            if (file_ofs > std::numeric_limits<size_t>::max() - n)
            {
                return 0;
            }

            auto* out = static_cast<std::vector<std::byte>*>(opaque);

            try
            {
                const size_t end_ofs = static_cast<size_t>(file_ofs) + n;
                if (end_ofs > out->size())
                {
                    out->resize(end_ofs);
                }

                std::memcpy(out->data() + static_cast<size_t>(file_ofs), buf, n);
                return n;
            }
            catch (const std::bad_alloc&)
            {
                return 0;
            }
            catch (...)
            {
                return 0;
            }
        }

        size_t mem_read_callback(void* opaque, const mz_uint64 file_ofs, void* buf, const size_t n) noexcept
        {
            const auto* src = static_cast<const mem_read_source*>(opaque);
            if (!src || file_ofs >= src->size || n == 0)
            {
                return 0;
            }

            const size_t avail   = src->size - static_cast<size_t>(file_ofs);
            const size_t to_copy = std::min(avail, n);

            if (to_copy > 0)
            {
                std::memcpy(buf, src->data + static_cast<size_t>(file_ofs), to_copy);
            }

            return to_copy;
        }

        std::span<const std::byte> as_bytes_view(const std::string_view text) noexcept
        {
            return {reinterpret_cast<const std::byte*>(text.data()), text.size()};
        }
    }

    zip_writer::~zip_writer()
    {
        abort_archive();
    }

    void zip_writer::abort_archive() noexcept
    {
        if (m_open)
        {
            mz_zip_writer_end(&m_archive);
            m_open = false;
        }
    }

    std::expected<void, std::string> zip_writer::begin()
    {
        abort_archive();
        m_buffer.clear();
        m_archive = {};

        m_archive.m_pWrite     = &vector_write_callback;
        m_archive.m_pIO_opaque = &m_buffer;

        if (!mz_zip_writer_init(&m_archive, 0))
        {
            const auto err = mz_zip_get_last_error(&m_archive);
            return std::unexpected{std::format("zip_writer init failed: {}", mz_zip_get_error_string(err))};
        }

        m_open = true;
        return {};
    }

    std::expected<void, std::string> zip_writer::add_stored(const std::string_view name,
                                                            const std::string_view text,
                                                            const bool             ascii_filename)
    {
        mz_uint flags = static_cast<mz_uint>(MZ_NO_COMPRESSION) | static_cast<mz_uint>(MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE);
        if (ascii_filename)
        {
            flags |= static_cast<mz_uint>(MZ_ZIP_FLAG_ASCII_FILENAME);
        }

        return add_entry(name, as_bytes_view(text), flags);
    }

    std::expected<void, std::string> zip_writer::add_deflated(const std::string_view           name,
                                                              const std::span<const std::byte> data,
                                                              const bool                       ascii_filename)
    {
        // Use MZ_DEFAULT_LEVEL (6), not MZ_DEFAULT_COMPRESSION (-1): miniz treats negative
        // level_and_flags as "reset entire flags to MZ_DEFAULT_LEVEL", wiping out all bit flags.
        mz_uint flags = static_cast<mz_uint>(MZ_DEFAULT_LEVEL) | static_cast<mz_uint>(MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE);
        if (ascii_filename)
        {
            flags |= static_cast<mz_uint>(MZ_ZIP_FLAG_ASCII_FILENAME);
        }

        return add_entry(name, data, flags);
    }

    std::expected<void, std::string> zip_writer::add_deflated(const std::string_view name,
                                                              const std::string_view text,
                                                              const bool             ascii_filename)
    {
        return add_deflated(name, as_bytes_view(text), ascii_filename);
    }

    std::expected<void, std::string> zip_writer::add_entry(const std::string_view           name,
                                                           const std::span<const std::byte> data,
                                                           const mz_uint                    level_and_flags)
    {
        if (!m_open)
        {
            return std::unexpected{"zip_writer is not open"};
        }

        if (name.empty())
        {
            return std::unexpected{"zip entry name is empty"};
        }

        const std::string name_str{name};
        mem_read_source   source{data.data(), data.size()};

        const mz_bool ok = mz_zip_writer_add_read_buf_callback(&m_archive,
                                                               name_str.c_str(),
                                                               &mem_read_callback,
                                                               &source,
                                                               static_cast<mz_uint64>(data.size()),
                                                               nullptr, // pFile_time = nullptr avoids localtime() race
                                                               nullptr,
                                                               0,
                                                               level_and_flags,
                                                               nullptr,
                                                               0,
                                                               nullptr,
                                                               0);

        if (!ok)
        {
            const auto err = mz_zip_get_last_error(&m_archive);
            return std::unexpected{std::format("zip_writer add '{}' failed: {}", name, mz_zip_get_error_string(err))};
        }

        return {};
    }

    std::expected<std::vector<std::byte>, std::string> zip_writer::finish()
    {
        if (!m_open)
        {
            return std::unexpected{"zip_writer is not open"};
        }

        if (!mz_zip_writer_finalize_archive(&m_archive))
        {
            const auto err = mz_zip_get_last_error(&m_archive);
            abort_archive();
            return std::unexpected{std::format("zip_writer finalize failed: {}", mz_zip_get_error_string(err))};
        }

        const mz_bool ended = mz_zip_writer_end(&m_archive);
        m_open              = false;

        if (!ended)
        {
            const auto err = mz_zip_get_last_error(&m_archive);
            return std::unexpected{std::format("zip_writer end failed: {}", mz_zip_get_error_string(err))};
        }

        return std::move(m_buffer);
    }
}
