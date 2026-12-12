#include "pch.hpp"

#include "inpx/index_cache.hpp"

#include "lib/miniz/miniz.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace litrealm
{
    namespace
    {
        constexpr std::array<char, 8> cache_magic{'L', 'R', 'I', 'D', 'X', '0', '0', '1'};
        constexpr uint32_t            cache_version         = 1;
        constexpr int32_t             invalid_date_sentinel = std::numeric_limits<int32_t>::min();

        struct cache_header
        {
            std::array<char, 8> magic{};
            uint32_t            version{};
            uint32_t            payload_crc32{};
            uint64_t            inpx_size{};
            int64_t             inpx_mtime_ns{};
            uint64_t            payload_size{};
        };

        static_assert(sizeof(cache_header) == 40);

        struct file_fingerprint
        {
            uint64_t size{};
            int64_t  mtime_ns{};
        };

        std::expected<file_fingerprint, std::string> stat_inpx(const std::filesystem::path& inpx_path)
        {
            std::error_code ec;
            const auto      size = std::filesystem::file_size(inpx_path, ec);

            if (ec)
            {
                return std::unexpected{ec.message()};
            }

            const auto mtime = std::filesystem::last_write_time(inpx_path, ec);

            if (ec)
            {
                return std::unexpected{ec.message()};
            }

            // Convert to system_clock (Unix 1970 epoch) so nanoseconds fit in int64_t on Windows MSVC too.
            const auto sys_time = std::chrono::clock_cast<std::chrono::system_clock>(mtime);
            const auto ns       = std::chrono::duration_cast<std::chrono::nanoseconds>(sys_time.time_since_epoch()).count();

            return file_fingerprint{static_cast<uint64_t>(size), static_cast<int64_t>(ns)};
        }

        class byte_writer
        {
        public:
            void reserve(const size_t n)
            {
                m_buf.reserve(n);
            }

            template <typename T>
            requires std::is_trivially_copyable_v<T>
            void write_pod(const T& v)
            {
                const auto* p = reinterpret_cast<const char*>(&v);
                m_buf.insert(m_buf.end(), p, p + sizeof(T));
            }

            void write_bytes(const char* data, const size_t len)
            {
                m_buf.insert(m_buf.end(), data, data + len);
            }

            void write_string(const std::string_view s)
            {
                const auto len = static_cast<uint32_t>(s.size());
                write_pod(len);
                if (len > 0)
                {
                    write_bytes(s.data(), len);
                }
            }

            [[nodiscard]] const std::vector<char>& buffer() const noexcept
            {
                return m_buf;
            }

        private:
            std::vector<char> m_buf;
        };

        class byte_reader
        {
        public:
            byte_reader(const char* data, const size_t size) : m_data{data}, m_size{size} {}

            template <typename T>
            requires std::is_trivially_copyable_v<T>
            bool read_pod(T& v)
            {
                if (m_pos + sizeof(T) > m_size)
                {
                    return false;
                }

                std::memcpy(&v, m_data + m_pos, sizeof(T));
                m_pos += sizeof(T);
                return true;
            }

            bool read_string(std::string& out)
            {
                uint32_t len{};
                if (!read_pod(len) || m_pos + len > m_size)
                {
                    return false;
                }

                out.assign(m_data + m_pos, len);
                m_pos += len;
                return true;
            }

            bool read_slice(const size_t len, const char*& ptr)
            {
                if (m_pos + len > m_size)
                {
                    return false;
                }

                ptr = m_data + m_pos;
                m_pos += len;
                return true;
            }

            [[nodiscard]] size_t remaining() const noexcept
            {
                return m_size - m_pos;
            }

        private:
            const char* m_data{};
            size_t      m_size{};
            size_t      m_pos{};
        };

        std::expected<void, std::string> atomic_replace(const std::filesystem::path& tmp, const std::filesystem::path& target)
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

        uint64_t current_pid() noexcept
        {
#ifdef _WIN32
            return static_cast<uint64_t>(::GetCurrentProcessId());
#else
            return static_cast<uint64_t>(::getpid());
#endif
        }
    }

    std::filesystem::path index_cache_path(const std::filesystem::path& inpx_path,
                                           const std::filesystem::path& cache_dir)
    {
        std::error_code ec;
        auto            canonical = std::filesystem::weakly_canonical(inpx_path, ec);
        const auto      key       = path_to_utf8(ec ? inpx_path : canonical);
        const uint64_t  hash      = ankerl::unordered_dense::detail::wyhash::hash(key.data(), key.size());

        return cache_dir / std::format("{:016x}.lrcache", hash);
    }

    std::expected<void, std::string> save_index_cache(const book_collection&       collection,
                                                      const std::filesystem::path& cache_path,
                                                      const std::atomic<bool>*     cancel)
    {
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return std::unexpected{"cancelled"};
        }

        const auto fp = stat_inpx(collection.inpx_path);
        if (!fp)
        {
            return std::unexpected{fp.error()};
        }

        std::error_code ec;
        std::filesystem::create_directories(cache_path.parent_path(), ec);
        if (ec)
        {
            return std::unexpected{ec.message()};
        }

        byte_writer w;
        w.reserve(collection.data.size() * 128 + collection.index.entries().size() * 32);

        w.write_string(collection.collection_name);
        w.write_string(collection.version);

        w.write_pod(static_cast<uint32_t>(collection.source_archives.size()));
        for (const auto& arch : collection.source_archives)
        {
            w.write_string(path_to_utf8(arch));
        }

        w.write_pod(static_cast<uint32_t>(collection.failed_items.size()));
        for (const auto& item : collection.failed_items)
        {
            w.write_string(item);
        }

        w.write_pod(static_cast<uint32_t>(collection.data.size()));
        size_t written_books = 0;

        for (const auto& [id, book] : collection.data)
        {
            if (((++written_books & 0xFFFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }

            const int32_t date_days =
                book.date.is_valid() ? static_cast<int32_t>(book.date.sys_days().time_since_epoch().count()) : invalid_date_sentinel;

            w.write_pod(book.unique_id);
            w.write_pod(book.source);
            w.write_pod(static_cast<uint8_t>(book.is_deleted ? 1 : 0));
            w.write_pod(book.rate);
            w.write_pod(date_days);
            w.write_pod(book.series.num_in_series);
            w.write_pod(book.file.size);

            w.write_string(book.title);
            w.write_string(book.series.name);
            w.write_string(book.file.name);
            w.write_string(book.file.ext);
            w.write_string(book.lang);

            w.write_pod(static_cast<uint32_t>(book.authors.size()));
            for (const auto& author : book.authors)
            {
                w.write_string(author.last_name);
                w.write_string(author.first_name);
                w.write_string(author.middle_name);
            }

            w.write_pod(static_cast<uint32_t>(book.genres.size()));
            for (const auto& genre : book.genres)
            {
                w.write_string(genre);
            }

            w.write_pod(static_cast<uint32_t>(book.keywords.size()));
            for (const auto& kw : book.keywords)
            {
                w.write_string(kw);
            }
        }

        const auto& trigrams = collection.index.entries();
        w.write_pod(static_cast<uint32_t>(trigrams.size()));

        std::vector<char> roaring_buf;
        size_t            written_tg = 0;

        for (const auto& [tg, roaring] : trigrams)
        {
            if (((++written_tg & 0xFFFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }

            const size_t expected = roaring.getSizeInBytes(true);
            roaring_buf.resize(expected);
            const size_t actual = roaring.write(roaring_buf.data(), true);

            w.write_pod(tg.u64());
            w.write_pod(static_cast<uint32_t>(actual));
            w.write_bytes(roaring_buf.data(), actual);
        }

        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return std::unexpected{"cancelled"};
        }

        const auto& payload = w.buffer();
        const auto  crc =
            static_cast<uint32_t>(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(payload.data()), payload.size()));

        cache_header header{
            .magic         = cache_magic,
            .version       = cache_version,
            .payload_crc32 = crc,
            .inpx_size     = fp->size,
            .inpx_mtime_ns = fp->mtime_ns,
            .payload_size  = static_cast<uint64_t>(payload.size()),
        };

        auto tmp = cache_path;
        tmp += std::format(".tmp.{}", current_pid());

#ifdef _WIN32
        std::FILE* file = ::_wfopen(tmp.c_str(), L"wb");
#else
        std::FILE* file = std::fopen(tmp.c_str(), "wb");
#endif
        if (!file)
        {
            return std::unexpected{"can not create cache temp file"};
        }

        const bool ok_hdr = std::fwrite(&header, sizeof(header), 1, file) == 1;
        const bool ok_pay = payload.empty() || std::fwrite(payload.data(), 1, payload.size(), file) == payload.size();
        const bool ok_cls = std::fclose(file) == 0;

        if (!ok_hdr || !ok_pay || !ok_cls)
        {
            std::error_code rm_ec;
            std::filesystem::remove(tmp, rm_ec);
            return std::unexpected{"can not write cache temp file"};
        }

        return atomic_replace(tmp, cache_path);
    }

    std::expected<book_collection, std::string> load_index_cache(const std::filesystem::path& inpx_path,
                                                                 const std::filesystem::path& cache_path,
                                                                 const std::atomic<bool>*     cancel)
    {
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return std::unexpected{"cancelled"};
        }

        const auto fp = stat_inpx(inpx_path);
        if (!fp)
        {
            return std::unexpected{fp.error()};
        }

        std::error_code ec;
        const auto      file_size = std::filesystem::file_size(cache_path, ec);
        if (ec || file_size < sizeof(cache_header))
        {
            return std::unexpected{"cache missing or truncated"};
        }

#ifdef _WIN32
        std::FILE* file = ::_wfopen(cache_path.c_str(), L"rb");
#else
        std::FILE* file = std::fopen(cache_path.c_str(), "rb");
#endif
        if (!file)
        {
            return std::unexpected{"can not open cache file"};
        }

        cache_header header{};
        if (std::fread(&header, sizeof(header), 1, file) != 1)
        {
            std::fclose(file);
            return std::unexpected{"can not read cache header"};
        }

        if (header.magic != cache_magic || header.version != cache_version || header.inpx_size != fp->size
            || header.inpx_mtime_ns != fp->mtime_ns || header.payload_size != file_size - sizeof(cache_header))
        {
            std::fclose(file);
            return std::unexpected{"cache header mismatch"};
        }

        std::vector<char> payload(static_cast<size_t>(header.payload_size));
        const size_t      read_bytes = payload.empty() ? 0 : std::fread(payload.data(), 1, payload.size(), file);
        std::fclose(file);

        if (read_bytes != payload.size())
        {
            return std::unexpected{"can not read cache payload"};
        }

        const auto crc =
            static_cast<uint32_t>(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(payload.data()), payload.size()));

        if (crc != header.payload_crc32)
        {
            return std::unexpected{"cache CRC32 mismatch"};
        }

        byte_reader     r{payload.data(), payload.size()};
        book_collection collection;
        collection.inpx_path = inpx_path;

        if (!r.read_string(collection.collection_name) || !r.read_string(collection.version))
        {
            return std::unexpected{"corrupt cache metadata"};
        }

        uint32_t source_count{};
        if (!r.read_pod(source_count))
        {
            return std::unexpected{"corrupt source_archives count"};
        }

        collection.source_archives.reserve(source_count);
        for (uint32_t i = 0; i < source_count; ++i)
        {
            std::string s;
            if (!r.read_string(s))
            {
                return std::unexpected{"corrupt source_archives entry"};
            }
            collection.source_archives.emplace_back(path_from_utf8(s));
        }

        uint32_t failed_count{};
        if (!r.read_pod(failed_count))
        {
            return std::unexpected{"corrupt failed_items count"};
        }

        collection.failed_items.reserve(failed_count);
        for (uint32_t i = 0; i < failed_count; ++i)
        {
            std::string s;
            if (!r.read_string(s))
            {
                return std::unexpected{"corrupt failed_items entry"};
            }
            collection.failed_items.push_back(std::move(s));
        }

        uint32_t book_count{};
        if (!r.read_pod(book_count))
        {
            return std::unexpected{"corrupt book count"};
        }

        collection.data.reserve(book_count);

        for (uint32_t i = 0; i < book_count; ++i)
        {
            if (((i & 0xFFFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }

            book_item item;
            uint8_t   deleted{};
            int32_t   days{};

            if (!r.read_pod(item.unique_id) || !r.read_pod(item.source) || !r.read_pod(deleted)
                || !r.read_pod(item.rate) || !r.read_pod(days) || !r.read_pod(item.series.num_in_series)
                || !r.read_pod(item.file.size))
            {
                return std::unexpected{"corrupt book header"};
            }

            item.is_deleted = deleted != 0;
            if (days != invalid_date_sentinel)
            {
                item.date = book_date::from_sys_days(std::chrono::sys_days{std::chrono::days{days}});
            }

            if (!r.read_string(item.title) || !r.read_string(item.series.name) || !r.read_string(item.file.name)
                || !r.read_string(item.file.ext) || !r.read_string(item.lang))
            {
                return std::unexpected{"corrupt book strings"};
            }

            uint32_t author_count{};
            if (!r.read_pod(author_count))
            {
                return std::unexpected{"corrupt author count"};
            }
            item.authors.reserve(author_count);
            for (uint32_t a = 0; a < author_count; ++a)
            {
                std::string last, first, middle;
                if (!r.read_string(last) || !r.read_string(first) || !r.read_string(middle))
                {
                    return std::unexpected{"corrupt author entry"};
                }
                item.authors.emplace_back(std::move(last), std::move(first), std::move(middle));
            }

            uint32_t genre_count{};
            if (!r.read_pod(genre_count))
            {
                return std::unexpected{"corrupt genre count"};
            }
            item.genres.reserve(genre_count);
            for (uint32_t g = 0; g < genre_count; ++g)
            {
                std::string s;
                if (!r.read_string(s))
                {
                    return std::unexpected{"corrupt genre entry"};
                }
                item.genres.push_back(std::move(s));
            }

            uint32_t kw_count{};
            if (!r.read_pod(kw_count))
            {
                return std::unexpected{"corrupt keyword count"};
            }
            item.keywords.reserve(kw_count);
            for (uint32_t k = 0; k < kw_count; ++k)
            {
                std::string s;
                if (!r.read_string(s))
                {
                    return std::unexpected{"corrupt keyword entry"};
                }
                item.keywords.push_back(std::move(s));
            }

            collection.data.try_emplace(item.unique_id, std::move(item));
        }

        uint32_t trigram_count{};
        if (!r.read_pod(trigram_count))
        {
            return std::unexpected{"corrupt trigram count"};
        }

        collection.index.reserve_trigrams(trigram_count);

        for (uint32_t i = 0; i < trigram_count; ++i)
        {
            if (((i & 0xFFFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }

            uint64_t    tg_raw{};
            uint32_t    byte_len{};
            const char* slice{};

            if (!r.read_pod(tg_raw) || !r.read_pod(byte_len) || !r.read_slice(byte_len, slice))
            {
                return std::unexpected{"corrupt trigram entry"};
            }

            try
            {
                if (roaring::Roaring::serializedSizeInBytesSafe(slice, byte_len) != byte_len)
                {
                    return std::unexpected{"corrupt roaring bitmap size"};
                }

                auto bitmap = roaring::Roaring::readSafe(slice, byte_len);
                collection.index.emplace_trigram(u8trigram::from_u64(tg_raw), std::move(bitmap));
            }
            catch (const std::exception&)
            {
                return std::unexpected{"corrupt roaring bitmap"};
            }
        }

        if (r.remaining() != 0)
        {
            return std::unexpected{"trailing bytes in cache payload"};
        }

        return collection;
    }
}
