#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace litrealm
{
    class zip_reader
    {
    public:
        zip_reader() = default;

        zip_reader(const zip_reader&)            = delete;
        zip_reader& operator=(const zip_reader&) = delete;

        ~zip_reader()
        {
            close();
        }

        std::expected<void, std::string> open(const std::filesystem::path& path)
        {
            close();

            std::error_code ec;
            const auto      file_size = std::filesystem::file_size(path, ec);

            if (ec)
            {
                return std::unexpected{to_utf8(wxString::Format(_("can not stat archive \"%s\": %s"),
                                                                wxString::FromUTF8(path.string()),
                                                                wxString::FromUTF8(ec.message())))};
            }

#ifdef _WIN32
            std::FILE* file = ::_wfopen(path.c_str(), L"rb");
#else
            std::FILE* file = std::fopen(path.c_str(), "rb");
#endif

            if (!file)
            {
                return std::unexpected{to_utf8(wxString::Format(_("can not open archive \"%s\""),
                                                                wxString::FromUTF8(path.string())))};
            }

            if (!mz_zip_reader_init_cfile(&m_archive, file, static_cast<mz_uint64>(file_size), 0))
            {
                const auto error = last_error();
                std::fclose(file);
                std::memset(&m_archive, 0, sizeof(m_archive));
                return std::unexpected{to_utf8(wxString::Format(_("can not read archive \"%s\": %s"),
                                                                wxString::FromUTF8(path.string()),
                                                                wxString::FromUTF8(error)))};
            }

            m_file = file;
            m_open = true;

            return {};
        }

        // The buffer must outlive the reader: miniz reads from it directly.
        std::expected<void, std::string> open_memory(const std::span<const std::byte> bytes)
        {
            close();

            if (bytes.empty())
            {
                return std::unexpected{to_utf8(_("archive is empty"))};
            }

            if (!mz_zip_reader_init_mem(&m_archive, bytes.data(), bytes.size(), 0))
            {
                const auto error = last_error();
                std::memset(&m_archive, 0, sizeof(m_archive));
                return std::unexpected{to_utf8(wxString::Format(_("can not read archive from memory: %s"),
                                                                wxString::FromUTF8(error)))};
            }

            m_open = true;

            return {};
        }

        [[nodiscard]] std::vector<std::string> namelist()
        {
            std::vector<std::string> names;

            const auto count = mz_zip_reader_get_num_files(&m_archive);

            for (mz_uint index = 0; index < count; ++index)
            {
                mz_zip_archive_file_stat stat{};

                if (mz_zip_reader_file_stat(&m_archive, index, &stat))
                {
                    names.emplace_back(stat.m_filename);
                }
            }

            return names;
        }

        std::expected<std::vector<std::byte>, std::string> read_member(std::string_view name)
        {
            if (!m_open)
            {
                return std::unexpected{to_utf8(_("archive is not open"))};
            }

            const std::string member_name{name};
            const int         index = mz_zip_reader_locate_file(&m_archive, member_name.c_str(), nullptr, 0);

            if (index < 0)
            {
                return std::unexpected{to_utf8(wxString::Format(_("member not found: \"%s\""),
                                                                wxString::FromUTF8(name.data(), name.size())))};
            }

            mz_zip_archive_file_stat stat{};

            if (!mz_zip_reader_file_stat(&m_archive, static_cast<mz_uint>(index), &stat))
            {
                return std::unexpected{last_error()};
            }

            if (stat.m_uncomp_size > max_member_bytes)
            {
                return std::unexpected{to_utf8(wxString::Format(_("member is too large: \"%s\""),
                                                                wxString::FromUTF8(name.data(), name.size())))};
            }

            std::vector<std::byte> data(static_cast<size_t>(stat.m_uncomp_size));

            if (data.empty())
            {
                return data;
            }

            if (!mz_zip_reader_extract_to_mem(&m_archive, static_cast<mz_uint>(index), data.data(), data.size(), 0))
            {
                return std::unexpected{last_error()};
            }

            return data;
        }

    private:
        // A member declaring more than this is treated as corrupt instead of allocating it; an FB2 book
        // or an INPX .inp file is far below it.
        static constexpr mz_uint64 max_member_bytes = 512ull * 1024 * 1024;

        std::string last_error()
        {
            const auto  code = mz_zip_get_last_error(&m_archive);
            const char* text = mz_zip_get_error_string(code);

            return text ? text : "unknown ZIP error";
        }

        void close() noexcept
        {
            if (m_open)
            {
                mz_zip_reader_end(&m_archive);
                m_open = false;
            }

            if (m_file)
            {
                std::fclose(m_file);
                m_file = nullptr;
            }
        }

        mz_zip_archive m_archive{};
        std::FILE*             m_file{};
        bool                   m_open{};
    };
}
