#pragma once

#ifndef MZIP_USE_PCH
#define MZIP_USE_PCH   0
#endif

#if MZIP_USE_PCH
#include "pch.hpp"
#else
#include <span>
#include <array>
#include <chrono>
#include <format>
#include <limits>
#include <string>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <istream>
#include <ostream>
#include <utility>
#include <expected>
#include <iostream>
#include <optional>
#include <algorithm>
#include <filesystem>
#include <string_view>
#include <system_error>
#endif

#include "miniz.h"

namespace mzip
{
    struct zip_error
    {
        zip_error() = delete;

        explicit zip_error(mz_zip_error error_code) :
                                                    zip_error_code{error_code}
                                                  , zip_error_string{mz_zip_get_error_string(error_code)} {}

        explicit zip_error(const mz_zip_archive& zip_archive) :
                                                              zip_error_code{zip_archive.m_last_error}
                                                            , zip_error_string{mz_zip_get_error_string(zip_archive.m_last_error)} {}

        explicit zip_error(const std::string_view& error, mz_zip_error error_code = MZ_ZIP_UNDEFINED_ERROR) :
            zip_error_code{error_code}
          , zip_error_string{error} {}

        mz_zip_error zip_error_code;
        std::string  zip_error_string;
    };

    struct zip_info
    {
        std::string                             filename;
        std::optional<std::chrono::sys_seconds> last_write_time;
        std::string                             comment;
        std::string                             extra;
        std::uint16_t                           create_system   = 0;
        std::uint16_t                           create_version  = 0;
        std::uint16_t                           extract_version = 0;
        std::uint16_t                           flag_bits       = 0;
        std::uint32_t                           volume          = 0;
        std::uint32_t                           internal_attr   = 0;
        std::uint32_t                           external_attr   = 0;
        std::uint64_t                           header_offset   = 0;
        std::uint32_t                           crc             = 0;
        std::uint64_t                           compress_size   = 0;
        std::uint64_t                           file_size       = 0;
        std::uint16_t                           method          = 0;
        std::uint32_t                           index           = 0;
    };

    class zip_file
    {
    public:
        zip_file() noexcept
        {
            std::memset(&m_archive, 0, sizeof(m_archive));
        }

        zip_file(const zip_file&)            = delete;
        zip_file& operator=(const zip_file&) = delete;
        zip_file(zip_file&&)                 = delete;
        zip_file& operator=(zip_file&&)      = delete;

        ~zip_file()
        {
            close_noexcept();
        }

        [[nodiscard]] std::expected<void, zip_error> load(const std::filesystem::path& path)
        {
            reset_state();
            m_path = path;

            std::ifstream stream(path, std::ios::binary | std::ios::ate);
            if (!stream)
            {
                return std::unexpected(zip_error{"no such file or directory"});
            }

            const auto size = stream.tellg();
            if (size < 0)
            {
                return std::unexpected(zip_error{"io error on load"});
            }

            m_buffer.resize(static_cast<size_t>(size));
            stream.seekg(0, std::ios::beg);

            if (!stream.read(reinterpret_cast<char*>(m_buffer.data()), static_cast<std::streamsize>(m_buffer.size())))
            {
                return std::unexpected(zip_error{"io error on load"});
            }

            if (auto comment_result = remove_archive_comment(); !comment_result)
            {
                return std::unexpected(comment_result.error());
            }

            return start_read();
        }

        [[nodiscard]] std::expected<void, zip_error> load(std::istream& stream)
        {
            reset_state();

            auto buffer = read_stream(stream);
            if (!buffer)
            {
                return std::unexpected(buffer.error());
            }

            m_buffer = std::move(*buffer);

            if (auto comment_result = remove_archive_comment(); !comment_result)
            {
                return std::unexpected(comment_result.error());
            }

            return start_read();
        }

        [[nodiscard]] std::expected<void, zip_error> load(std::span<const std::byte> bytes)
        {
            reset_state();
            m_buffer.assign(bytes.begin(), bytes.end());

            if (auto comment_result = remove_archive_comment(); !comment_result)
            {
                return std::unexpected(comment_result.error());
            }

            return start_read();
        }

        [[nodiscard]] std::expected<void, zip_error> save(const std::filesystem::path& path)
        {
            std::ofstream stream(path, std::ios::binary | std::ios::trunc);
            if (!stream)
            {
                return std::unexpected(zip_error{"io error on save"});
            }

            return save(stream);
        }

        [[nodiscard]] std::expected<void, zip_error> save(std::ostream& stream)
        {
            auto finalized = finalize_for_output();
            if (!finalized)
            {
                return std::unexpected(finalized.error());
            }

            auto write_result = write_buffer_with_comment(stream);
            if (!write_result)
            {
                return std::unexpected(write_result.error());
            }

            return {};
        }

        [[nodiscard]] std::expected<std::vector<std::byte>, zip_error> save_to_bytes()
        {
            auto finalized = finalize_for_output();
            if (!finalized)
            {
                return std::unexpected(finalized.error());
            }

            if (m_comment.empty())
            {
                return m_buffer;
            }

            auto comment_offset = find_comment_length_offset();
            if (!comment_offset)
            {
                return std::unexpected(zip_error{MZ_ZIP_INVALID_HEADER_OR_CORRUPTED});
            }

            if (*comment_offset + 2 > m_buffer.size())
            {
                return std::unexpected(zip_error{MZ_ZIP_INVALID_HEADER_OR_CORRUPTED});
            }

            if (m_comment.size() > std::numeric_limits<std::uint16_t>::max())
            {
                return std::unexpected(zip_error{MZ_ZIP_INVALID_HEADER_OR_CORRUPTED});
            }

            std::vector<std::byte> out;
            out.resize(m_buffer.size() + m_comment.size());
            std::memcpy(out.data(), m_buffer.data(), m_buffer.size());

            const auto len           = static_cast<std::uint16_t>(m_comment.size());
            out[*comment_offset]     = static_cast<std::byte>(len & 0xFFu);
            out[*comment_offset + 1] = static_cast<std::byte>((len >> 8) & 0xFFu);

            std::memcpy(out.data() + m_buffer.size(), m_comment.data(), m_comment.size());
            return out;
        }

        [[nodiscard]] std::span<const std::byte> bytes() const noexcept
        {
            return m_buffer;
        }

        [[nodiscard]] std::expected<void, zip_error> reset()
        {
            reset_state();
            m_buffer.clear();
            m_comment.clear();
            m_path.clear();

            return create_empty_archive();
        }

        [[nodiscard]] std::expected<bool, zip_error> has_file(std::string_view name)
        {
            auto ready = start_read();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            std::string name_storage{name};
            mz_uint32   index = 0;
            if (!mz_zip_reader_locate_file_v2(&m_archive, name_storage.c_str(), nullptr, 0, &index))
            {
                if (m_archive.m_last_error == MZ_ZIP_FILE_NOT_FOUND)
                {
                    return false;
                }
                return std::unexpected(zip_error{m_archive});
            }

            return true;
        }

        [[nodiscard]] std::expected<bool, zip_error> has_file(const zip_info& info)
        {
            return has_file(info.filename);
        }

        [[nodiscard]] std::expected<zip_info, zip_error> getinfo(std::string_view name)
        {
            auto ready = start_read();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            std::string name_storage{name};
            mz_uint32   index = 0;
            if (!mz_zip_reader_locate_file_v2(&m_archive, name_storage.c_str(), nullptr, 0, &index))
            {
                return std::unexpected(zip_error{m_archive});
            }

            return getinfo(index);
        }

        [[nodiscard]] std::expected<zip_info, zip_error> getinfo(std::uint32_t index)
        {
            auto ready = start_read();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            mz_zip_archive_file_stat stat{};
            if (!mz_zip_reader_file_stat(&m_archive, static_cast<mz_uint>(index), &stat))
            {
                return std::unexpected(zip_error{m_archive});
            }

            zip_info result;
            result.filename        = stat.m_filename;
            result.comment         = stat.m_comment;
            result.compress_size   = static_cast<std::uint64_t>(stat.m_comp_size);
            result.file_size       = static_cast<std::uint64_t>(stat.m_uncomp_size);
            result.header_offset   = static_cast<std::uint64_t>(stat.m_local_header_ofs);
            result.crc             = stat.m_crc32;
            result.flag_bits       = stat.m_bit_flag;
            result.internal_attr   = stat.m_internal_attr;
            result.external_attr   = stat.m_external_attr;
            result.extract_version = stat.m_version_needed;
            result.create_version  = static_cast<std::uint16_t>(stat.m_version_made_by & 0xFFu);
            result.create_system   = static_cast<std::uint16_t>((stat.m_version_made_by >> 8) & 0xFFu);
            result.volume          = stat.m_file_index;
            result.method          = stat.m_method;
            result.index           = stat.m_file_index;

#ifndef MINIZ_NO_TIME
            auto tp                = std::chrono::system_clock::from_time_t(stat.m_time);
            result.last_write_time = std::chrono::floor<std::chrono::seconds>(tp);
#endif
            return result;
        }

        [[nodiscard]] std::expected<std::vector<zip_info>, zip_error> infolist()
        {
            auto ready = start_read();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            const auto            num_files = mz_zip_reader_get_num_files(&m_archive);
            std::vector<zip_info> entries;
            entries.reserve(num_files);

            for (mz_uint i = 0; i < num_files; ++i)
            {
                auto info = getinfo(static_cast<std::uint32_t>(i));
                if (!info)
                {
                    return std::unexpected(info.error());
                }

                entries.emplace_back(std::move(*info));
            }

            return entries;
        }

        [[nodiscard]] std::expected<std::vector<std::string>, zip_error> namelist(const std::optional<std::string_view>& filter_ext = std::nullopt)
        {
            auto ready = start_read();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            const auto               num_files = mz_zip_reader_get_num_files(&m_archive);
            std::vector<std::string> names;

            names.reserve(num_files);

            for (mz_uint i = 0; i < num_files; ++i)
            {
                mz_zip_archive_file_stat stat{};
                if (!mz_zip_reader_file_stat(&m_archive, i, &stat))
                {
                    return std::unexpected(zip_error{m_archive});
                }

                std::string_view fn{stat.m_filename};

                if (filter_ext && !fn.ends_with(*filter_ext))
                {
                    continue;
                }

                names.emplace_back(fn);
            }

            return names;
        }

        [[nodiscard]] std::expected<std::string, zip_error> open(std::string_view name)
        {
            return read(name);
        }

        [[nodiscard]] std::expected<std::string, zip_error> open(const zip_info& info)
        {
            return read(info);
        }

        [[nodiscard]] std::expected<void, zip_error> extract(std::string_view member, const std::filesystem::path& path)
        {
            auto info = getinfo(member);
            if (!info)
            {
                return std::unexpected(info.error());
            }

            return extract(*info, path);
        }

        [[nodiscard]] std::expected<void, zip_error> extract(const zip_info& member, const std::filesystem::path& path)
        {
            auto ready = start_read();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            auto relative = sanitize_relative_path(std::filesystem::path(member.filename));
            auto target   = path / relative;

            std::error_code ec;
            if (auto parent = target.parent_path(); !parent.empty())
            {
                std::filesystem::create_directories(parent, ec);
                if (ec)
                {
                    return std::unexpected(zip_error{"create_directories error"});
                }
            }

            const auto target_str = target.string();
            if (!mz_zip_reader_extract_to_file(&m_archive, member.index, target_str.c_str(), 0))
            {
                return std::unexpected(zip_error{m_archive});
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> extractall(const std::filesystem::path& path)
        {
            auto entries = infolist();
            if (!entries)
            {
                return std::unexpected(entries.error());
            }

            return extractall(path, *entries);
        }

        [[nodiscard]] std::expected<void, zip_error> extractall(const std::filesystem::path& path, const std::vector<std::string>& members)
        {
            for (const auto& member : members)
            {
                auto result = extract(member, path);
                if (!result)
                {
                    return std::unexpected(result.error());
                }
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> extractall(const std::filesystem::path& path, const std::vector<zip_info>& members)
        {
            for (const auto& member : members)
            {
                auto result = extract(member, path);
                if (!result)
                {
                    return std::unexpected(result.error());
                }
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> printdir()
        {
            return printdir(std::cout);
        }

        [[nodiscard]] std::expected<void, zip_error> printdir(std::ostream& stream)
        {
            auto entries = infolist();
            if (!entries)
            {
                return std::unexpected(entries.error());
            }

            stream << "  Length   Date       Time     Name\n";
            stream << "---------  ---------- -----    ----\n";

            std::uint64_t total_size = 0;
            std::uint64_t file_count = 0;

            for (const auto& member : *entries)
            {
                total_size += member.file_size;
                ++file_count;

                std::string date_time = "--/--/---- --:--";
                if (member.last_write_time)
                {
                    auto                        days = std::chrono::floor<std::chrono::days>(*member.last_write_time);
                    std::chrono::year_month_day ymd{days};
                    std::chrono::hh_mm_ss       tod{*member.last_write_time - days};
                    date_time = std::format("{:02}/{:02}/{:04} {:02}:{:02}",
                                            unsigned(ymd.month()),
                                            unsigned(ymd.day()),
                                            int(ymd.year()),
                                            int(tod.hours().count()),
                                            int(tod.minutes().count()));
                }

                stream << std::format("{:>9}  {}   {}\n", member.file_size, date_time, member.filename);
            }

            stream << "---------                     -------\n";
            stream << std::format("{:>9}                     {} {}\n", total_size, file_count, file_count == 1 ? "file" : "files");

            return {};
        }

        [[nodiscard]] std::expected<std::string, zip_error> read(const zip_info& info)
        {
            auto ready = start_read();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            std::string output;
            output.resize(static_cast<size_t>(info.file_size));

            if (!mz_zip_reader_extract_to_mem(&m_archive, static_cast<mz_uint>(info.index), output.data(), output.size(), 0))
            {
                return std::unexpected(zip_error{m_archive});
            }

            return output;
        }

        [[nodiscard]] std::expected<std::string, zip_error> read(std::string_view name)
        {
            auto info = getinfo(name);
            if (!info)
            {
                return std::unexpected(info.error());
            }

            return read(*info);
        }

        [[nodiscard]] std::expected<void, zip_error> testzip()
        {
            auto entries = infolist();
            if (!entries)
            {
                return std::unexpected(entries.error());
            }

            for (const auto& file : *entries)
            {
                crc_state state{};
                if (!mz_zip_reader_extract_to_callback(&m_archive, static_cast<mz_uint>(file.index), &zip_file::crc_callback, &state, 0))
                {
                    return std::unexpected(zip_error{m_archive});
                }

                if (static_cast<std::uint32_t>(state.crc) != file.crc)
                {
                    return std::unexpected(zip_error{MZ_ZIP_CRC_CHECK_FAILED});
                }
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> write(const std::filesystem::path& filename)
        {
            const auto archive_name = archive_name_from_path(filename);
            return write(filename, archive_name);
        }

        [[nodiscard]] std::expected<void, zip_error> write(const std::filesystem::path& filename, std::string_view arcname)
        {
            auto ready = start_write();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            std::string arcname_storage{arcname};
            const auto  filename_str = filename.string();

            if (!mz_zip_writer_add_file(&m_archive, arcname_storage.c_str(), filename_str.c_str(), nullptr, 0, MZ_BEST_COMPRESSION))
            {
                return std::unexpected(zip_error{m_archive});
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> writestr(std::string_view                        arcname,
                                                              std::span<const std::byte>              bytes,
                                                              std::string_view                        comment         = {},
                                                              std::optional<std::chrono::sys_seconds> last_write_time = std::nullopt)
        {
            if (comment.size() > std::numeric_limits<std::uint16_t>::max())
            {
                return std::unexpected(zip_error{MZ_ZIP_INVALID_PARAMETER});
            }

            auto ready = start_write();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            std::string arcname_storage{arcname};

            MZ_TIME_T  time_value{};
            MZ_TIME_T* time_ptr = nullptr;

            if (last_write_time)
            {
                const auto min_time = std::chrono::sys_days{std::chrono::year{1980} / 1 / 1};
                if (*last_write_time < min_time)
                {
                    return std::unexpected(zip_error{MZ_ZIP_INVALID_PARAMETER});
                }

                auto system_tp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(*last_write_time);
                time_value     = std::chrono::system_clock::to_time_t(system_tp);
                time_ptr       = &time_value;
            }

            const auto crc = mz_crc32(0, reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());

            if (!mz_zip_writer_add_mem_ex_v2(&m_archive,
                                             arcname_storage.c_str(),
                                             bytes.data(),
                                             bytes.size(),
                                             comment.data(),
                                             static_cast<mz_uint16>(comment.size()),
                                             MZ_BEST_COMPRESSION,
                                             static_cast<mz_uint64>(bytes.size()),
                                             static_cast<mz_uint32>(crc),
                                             time_ptr,
                                             nullptr,
                                             0,
                                             nullptr,
                                             0))
            {
                return std::unexpected(zip_error{m_archive});
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> writestr(std::string_view                        arcname,
                                                              std::string_view                        bytes,
                                                              std::string_view                        comment         = {},
                                                              std::optional<std::chrono::sys_seconds> last_write_time = std::nullopt)
        {
            auto span_bytes = std::as_bytes(std::span{bytes.data(), bytes.size()});
            return writestr(arcname, span_bytes, comment, last_write_time);
        }

        [[nodiscard]] std::expected<void, zip_error> writestr(const zip_info& info, std::span<const std::byte> bytes)
        {
            if (info.filename.empty())
            {
                return std::unexpected(zip_error{MZ_ZIP_INVALID_PARAMETER});
            }

            return writestr(info.filename, bytes, info.comment, info.last_write_time);
        }

        [[nodiscard]] std::expected<void, zip_error> writestr(const zip_info& info, std::string_view bytes)
        {
            auto span_bytes = std::as_bytes(std::span{bytes.data(), bytes.size()});
            return writestr(info, span_bytes);
        }

        [[nodiscard]] const std::filesystem::path& get_path() const noexcept
        {
            return m_path;
        }

        void set_comment(std::string_view value)
        {
            m_comment.assign(value.data(), value.size());
        }

        [[nodiscard]] std::string_view comment() const noexcept
        {
            return m_comment;
        }

    private:
        struct crc_state
        {
            mz_ulong crc = mz_crc32(0, nullptr, 0);
        };

        static size_t write_callback(void* opaque, mz_uint64 file_ofs, const void* pBuf, size_t n)
        {
            auto buffer = static_cast<std::vector<std::byte>*>(opaque);

            if (file_ofs > std::numeric_limits<size_t>::max() || n > std::numeric_limits<size_t>::max())
            {
                return 0;
            }

            if (file_ofs + n > std::numeric_limits<size_t>::max())
            {
                return 0;
            }

            const auto new_size = static_cast<size_t>(file_ofs + n);
            if (new_size > buffer->size())
            {
                buffer->resize(new_size);
            }

            std::memcpy(buffer->data() + static_cast<size_t>(file_ofs), pBuf, n);
            return n;
        }

        static size_t crc_callback(void* opaque, mz_uint64 /*file_ofs*/, const void* pBuf, size_t n)
        {
            auto state = static_cast<crc_state*>(opaque);
            state->crc = mz_crc32(state->crc, reinterpret_cast<const unsigned char*>(pBuf), n);
            return n;
        }

        void reset_state() noexcept
        {
            close_noexcept();
            std::memset(&m_archive, 0, sizeof(m_archive));
        }

        void close_noexcept() noexcept
        {
            switch (m_archive.m_zip_mode)
            {
            case MZ_ZIP_MODE_READING:
                mz_zip_reader_end(&m_archive);
                break;
            case MZ_ZIP_MODE_WRITING:
                mz_zip_writer_finalize_archive(&m_archive);
                mz_zip_writer_end(&m_archive);
                break;
            case MZ_ZIP_MODE_WRITING_HAS_BEEN_FINALIZED:
                mz_zip_writer_end(&m_archive);
                break;
            case MZ_ZIP_MODE_INVALID:
                break;
            }
        }

        [[nodiscard]] std::expected<void, zip_error> finalize_for_output()
        {
            if (m_archive.m_zip_mode == MZ_ZIP_MODE_WRITING)
            {
                if (!mz_zip_writer_finalize_archive(&m_archive))
                {
                    return std::unexpected(zip_error(m_archive.m_last_error));
                }
            }

            if (m_archive.m_zip_mode == MZ_ZIP_MODE_WRITING_HAS_BEEN_FINALIZED)
            {
                if (!mz_zip_writer_end(&m_archive))
                {
                    return std::unexpected(zip_error{m_archive});
                }
            }

            if (m_archive.m_zip_mode == MZ_ZIP_MODE_INVALID && m_buffer.empty())
            {
                return std::unexpected(zip_error{MZ_ZIP_INTERNAL_ERROR});
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> start_read()
        {
            if (m_archive.m_zip_mode == MZ_ZIP_MODE_READING)
            {
                return {};
            }

            if (m_archive.m_zip_mode == MZ_ZIP_MODE_WRITING)
            {
                if (!mz_zip_writer_finalize_archive(&m_archive))
                {
                    return std::unexpected(zip_error{m_archive});
                }
            }

            if (m_archive.m_zip_mode == MZ_ZIP_MODE_WRITING_HAS_BEEN_FINALIZED)
            {
                if (!mz_zip_writer_end(&m_archive))
                {
                    return std::unexpected(zip_error{m_archive});
                }
            }

            if (m_buffer.empty())
            {
                return std::unexpected(zip_error{MZ_ZIP_INTERNAL_ERROR});
            }

            if (!mz_zip_reader_init_mem(&m_archive, m_buffer.data(), m_buffer.size(), 0))
            {
                return std::unexpected(zip_error{m_archive});
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> start_write()
        {
            if (m_archive.m_zip_mode == MZ_ZIP_MODE_WRITING)
            {
                return {};
            }

            if (m_archive.m_zip_mode == MZ_ZIP_MODE_READING)
            {
                mz_zip_archive archive_copy{};
                auto           source = std::move(m_buffer);
                m_buffer.clear();

                if (!mz_zip_reader_init_mem(&archive_copy, source.data(), source.size(), 0))
                {
                    return std::unexpected(zip_error{m_archive});
                }

                mz_zip_reader_end(&m_archive);
                std::memset(&m_archive, 0, sizeof(m_archive));

                m_archive.m_pWrite     = &zip_file::write_callback;
                m_archive.m_pIO_opaque = &m_buffer;

                if (!mz_zip_writer_init(&m_archive, 0))
                {
                    mz_zip_reader_end(&archive_copy);
                    return std::unexpected(zip_error{m_archive});
                }

                for (mz_uint i = 0; i < archive_copy.m_total_files; ++i)
                {
                    if (!mz_zip_writer_add_from_zip_reader(&m_archive, &archive_copy, i))
                    {
                        mz_zip_reader_end(&archive_copy);
                        return std::unexpected(zip_error{m_archive});
                    }
                }

                mz_zip_reader_end(&archive_copy);
                return {};
            }

            if (m_archive.m_zip_mode == MZ_ZIP_MODE_WRITING_HAS_BEEN_FINALIZED)
            {
                if (!mz_zip_writer_end(&m_archive))
                {
                    return std::unexpected(zip_error{m_archive});
                }
            }

            if (m_archive.m_zip_mode == MZ_ZIP_MODE_INVALID)
            {
                std::memset(&m_archive, 0, sizeof(m_archive));
            }

            m_archive.m_pWrite     = &zip_file::write_callback;
            m_archive.m_pIO_opaque = &m_buffer;

            if (!mz_zip_writer_init(&m_archive, 0))
            {
                return std::unexpected(zip_error{m_archive});
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> create_empty_archive()
        {
            auto ready = start_write();
            if (!ready)
            {
                return std::unexpected(ready.error());
            }

            if (!mz_zip_writer_finalize_archive(&m_archive))
            {
                return std::unexpected(zip_error{m_archive});
            }

            if (!mz_zip_writer_end(&m_archive))
            {
                return std::unexpected(zip_error{m_archive});
            }

            return {};
        }

        [[nodiscard]] static std::filesystem::path sanitize_relative_path(const std::filesystem::path& path)
        {
            std::filesystem::path out;
            for (const auto& part : path)
            {
                if (part == "." || part.native().empty())
                {
                    continue;
                }
                if (part == "..")
                {
                    if (!out.empty())
                    {
                        out = out.parent_path();
                    }
                    continue;
                }
                out /= part;
            }
            return out;
        }

        [[nodiscard]] static std::string archive_name_from_path(const std::filesystem::path& path)
        {
            if (path.empty())
            {
                return {};
            }

            if (path.is_absolute())
            {
                return path.relative_path().generic_string();
            }

            std::filesystem::path out;
            auto                  it = path.begin();

            if (it != path.end())
            {
                ++it;
            }

            for (; it != path.end(); ++it)
            {
                out /= *it;
            }

            if (out.empty())
            {
                out = path.filename();
            }

            return out.generic_string();
        }

        [[nodiscard]] static std::expected<std::vector<std::byte>, zip_error> read_stream(std::istream& stream)
        {
            std::vector<std::byte>      buffer;
            std::array<char, 64 * 1024> chunk{};

            while (stream)
            {
                stream.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
                const auto count = stream.gcount();
                if (count > 0)
                {
                    const auto old_size = buffer.size();
                    buffer.resize(old_size + static_cast<size_t>(count));
                    std::memcpy(buffer.data() + old_size, chunk.data(), static_cast<size_t>(count));
                }
            }

            if (!stream.eof())
            {
                return std::unexpected(zip_error{"io error on stream.eof"});
            }

            return buffer;
        }

        [[nodiscard]] std::optional<size_t> find_comment_length_offset() const
        {
            if (m_buffer.size() < MZ_ZIP_END_OF_CENTRAL_DIR_HEADER_SIZE)
            {
                return std::nullopt;
            }

            const std::byte sig0 = static_cast<std::byte>('P');
            const std::byte sig1 = static_cast<std::byte>('K');
            const std::byte sig2 = static_cast<std::byte>(0x05);
            const std::byte sig3 = static_cast<std::byte>(0x06);

            for (size_t i = m_buffer.size() - 4; /* handled below */; --i)
            {
                if (m_buffer[i] == sig0 && m_buffer[i + 1] == sig1 && m_buffer[i + 2] == sig2 && m_buffer[i + 3] == sig3)
                {
                    return i + 20;
                }

                if (i == 0)
                {
                    break;
                }
            }

            return std::nullopt;
        }

        [[nodiscard]] std::expected<void, zip_error> remove_archive_comment()
        {
            auto comment_offset = find_comment_length_offset();
            if (!comment_offset)
            {
                return {};
            }

            if (*comment_offset + 2 > m_buffer.size())
            {
                return std::unexpected(zip_error{MZ_ZIP_INTERNAL_ERROR});
            }

            const auto len = static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(m_buffer[*comment_offset])) | (static_cast<
                std::uint16_t>(std::to_integer<std::uint8_t>(m_buffer[*comment_offset + 1])) << 8);

            const auto comment_pos = *comment_offset + 2;
            if (comment_pos + len > m_buffer.size())
            {
                return std::unexpected(zip_error{MZ_ZIP_INTERNAL_ERROR});
            }

            if (len > 0)
            {
                m_comment.assign(reinterpret_cast<const char*>(m_buffer.data() + comment_pos), len);
                m_buffer.resize(m_buffer.size() - len);
                m_buffer[*comment_offset]     = std::byte{0};
                m_buffer[*comment_offset + 1] = std::byte{0};
            }
            else
            {
                m_comment.clear();
            }

            return {};
        }

        [[nodiscard]] std::expected<void, zip_error> write_buffer_with_comment(std::ostream& stream) const
        {
            if (m_buffer.empty())
            {
                return std::unexpected(zip_error{MZ_ZIP_INTERNAL_ERROR});
            }

            if (m_comment.empty())
            {
                stream.write(reinterpret_cast<const char*>(m_buffer.data()), static_cast<std::streamsize>(m_buffer.size()));
                if (!stream)
                {
                    return std::unexpected(zip_error{"io error"});
                }
                return {};
            }

            if (m_comment.size() > std::numeric_limits<std::uint16_t>::max())
            {
                return std::unexpected(zip_error{MZ_ZIP_INVALID_PARAMETER});
            }

            auto comment_offset = find_comment_length_offset();
            if (!comment_offset)
            {
                return std::unexpected(zip_error{MZ_ZIP_INTERNAL_ERROR});
            }

            if (*comment_offset + 2 > m_buffer.size())
            {
                return std::unexpected(zip_error{MZ_ZIP_INTERNAL_ERROR});
            }

            const auto               len       = static_cast<std::uint16_t>(m_comment.size());
            std::array<std::byte, 2> len_bytes = {static_cast<std::byte>(len & 0xFFu), static_cast<std::byte>((len >> 8) & 0xFFu)};

            stream.write(reinterpret_cast<const char*>(m_buffer.data()), static_cast<std::streamsize>(*comment_offset));
            stream.write(reinterpret_cast<const char*>(len_bytes.data()), static_cast<std::streamsize>(len_bytes.size()));
            stream.write(reinterpret_cast<const char*>(m_buffer.data() + *comment_offset + 2),
                         static_cast<std::streamsize>(m_buffer.size() - *comment_offset - 2));
            stream.write(m_comment.data(), static_cast<std::streamsize>(m_comment.size()));

            if (!stream)
            {
                return std::unexpected(zip_error{"io error"});
            }

            return {};
        }

        mz_zip_archive         m_archive{};
        std::vector<std::byte> m_buffer;
        std::filesystem::path  m_path;
        std::string            m_comment;
    };
}
