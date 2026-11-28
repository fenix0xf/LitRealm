#pragma once

#include "pch.hpp"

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
                return std::unexpected{std::format("can not stat archive \"{}\": {}", path.string(), ec.message())};
            }

#ifdef _WIN32
            std::FILE* file = ::_wfopen(path.c_str(), L"rb");
#else
            std::FILE* file = std::fopen(path.c_str(), "rb");
#endif

            if (!file)
            {
                return std::unexpected{std::format("can not open archive \"{}\"", path.string())};
            }

            if (!mz_zip_reader_init_cfile(&m_archive, file, static_cast<mz_uint64>(file_size), 0))
            {
                const auto error = last_error();
                std::fclose(file);
                std::memset(&m_archive, 0, sizeof(m_archive));
                return std::unexpected{std::format("can not read archive \"{}\": {}", path.string(), error)};
            }

            m_file = file;
            m_open = true;

            return {};
        }

        std::expected<std::vector<std::byte>, std::string> read_member(std::string_view name) const
        {
            if (!m_open)
            {
                return std::unexpected{std::string{"archive is not open"}};
            }

            const std::string member_name{name};
            const int         index = mz_zip_reader_locate_file(&m_archive, member_name.c_str(), nullptr, 0);

            if (index < 0)
            {
                return std::unexpected{std::format("member not found: \"{}\"", name)};
            }

            mz_zip_archive_file_stat stat{};

            if (!mz_zip_reader_file_stat(&m_archive, static_cast<mz_uint>(index), &stat))
            {
                return std::unexpected{last_error()};
            }

            if (stat.m_uncomp_size > std::numeric_limits<size_t>::max())
            {
                return std::unexpected{std::format("member is too large: \"{}\"", name)};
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
        std::string last_error() const
        {
            const auto  code = mz_zip_get_last_error(const_cast<mz_zip_archive*>(&m_archive));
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

        mutable mz_zip_archive m_archive{};
        std::FILE*             m_file{};
        bool                   m_open{};
    };
}
