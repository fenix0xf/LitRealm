#include "pch.hpp"

#include "books_export.hpp"

#include "inpx/book_source.hpp"
#include "inpx/zip_reader.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <climits>

namespace litrealm
{
    namespace
    {
        // Most file systems cap a name at 255 bytes, and one codepoint can take four of them, so both
        // limits are needed: the byte limit keeps the UTF-8 name valid, the codepoint limit keeps a
        // four-byte name from filling the filesystem limit.
        constexpr size_t max_filename_codepoints = 120;
        constexpr size_t max_filename_bytes      = 200;
        constexpr size_t max_extension_bytes     = 32;

        constexpr char to_ascii_upper(const unsigned char c) noexcept
        {
            return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : static_cast<char>(c);
        }

        constexpr bool is_ascii_alnum(const unsigned char c) noexcept
        {
            return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        }

        // Creates the file exclusively, so an existing path, a symlink or a hard link is never
        // truncated or written through. On failure the platform error code goes to `error`.
        int create_exclusive(const std::filesystem::path& path, int& error)
        {
#ifdef _WIN32
            int fd = -1;

            error = ::_wsopen_s(&fd, path.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT, _SH_DENYNO, _S_IREAD | _S_IWRITE);

            return error == 0 ? fd : -1;
#else
            const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);

            error = fd < 0 ? errno : 0;

            return fd;
#endif
        }

        bool write_all(const int fd, const std::span<const std::byte> data)
        {
            const auto* ptr  = reinterpret_cast<const char*>(data.data());
            size_t      left = data.size();

            while (left > 0)
            {
#ifdef _WIN32
                const auto written = ::_write(fd, ptr, static_cast<unsigned>(std::min<size_t>(left, 1u << 30)));
#else
                const auto written = ::write(fd, ptr, std::min<size_t>(left, static_cast<size_t>(SSIZE_MAX)));

                if (written < 0 && errno == EINTR)
                {
                    continue;
                }
#endif
                if (written <= 0)
                {
                    return false;
                }

                ptr += written;
                left -= static_cast<size_t>(written);
            }

            return true;
        }

        bool close_file(const int fd)
        {
#ifdef _WIN32
            return ::_close(fd) == 0;
#else
            return ::close(fd) == 0;
#endif
        }

        constexpr std::array<filename_variable, 9> variables{{
            // TRANSLATORS: Descriptions of the file name template variables shown in the Settings dialog.
            {"{author}", wxTRANSLATE("First author: last, first, and middle name")},
            {"{authors}", wxTRANSLATE("All authors separated by a comma")},
            {"{title}", wxTRANSLATE("Book title")},
            {"{series}", wxTRANSLATE("Series name")},
            {"{serno}", wxTRANSLATE("Number in the series")},
            {"{libid}", wxTRANSLATE("Library book id (recommended for unique file names)")},
            {"{year}", wxTRANSLATE("Publication year")},
            {"{lang}", wxTRANSLATE("Language code")},
            {"{genre}", wxTRANSLATE("First genre code")},
        }};

        bool is_known_variable(std::string_view name)
        {
            return std::ranges::any_of(variables, [name](const auto& variable) { return variable.name == name; });
        }

        std::string first_author(const book_item& book)
        {
            return book.authors.empty() ? std::string{"Unknown author"} : book.authors.front().full_name();
        }

        std::string all_authors(const book_item& book)
        {
            if (book.authors.empty())
            {
                return "Unknown author";
            }

            std::string result;

            for (const auto& author : book.authors)
            {
                if (!result.empty())
                {
                    result.append(", ");
                }

                result.append(author.full_name());
            }

            return result;
        }

        std::string variable_value(const book_item& book, std::string_view name)
        {
            if (name == "{author}")
            {
                return first_author(book);
            }

            if (name == "{authors}")
            {
                return all_authors(book);
            }

            if (name == "{title}")
            {
                return book.title;
            }

            if (name == "{series}")
            {
                return book.series.name;
            }

            if (name == "{serno}")
            {
                return (book.series.name.empty() || book.series.num_in_series == 0)
                           ? std::string{}
                           : std::to_string(book.series.num_in_series);
            }

            if (name == "{libid}")
            {
                return std::to_string(book.unique_id);
            }

            if (name == "{year}")
            {
                if (!book.date.is_valid())
                {
                    return {};
                }

                return std::format("{}", static_cast<int>(book.date.get().year()));
            }

            if (name == "{lang}")
            {
                return book.lang;
            }

            if (name == "{genre}")
            {
                return book.genres.empty() ? std::string{} : book.genres.front();
            }

            return {};
        }

        // The caller validates the template first, so every '{' has a closing brace and the name is a
        // known variable; an unclosed '{' would take the rest of the template as a name and expand to
        // nothing, which validation already prevents.
        std::string expand_template(const book_item& book, std::string_view filename_template)
        {
            std::string result;
            result.reserve(filename_template.size() + 64);

            for (size_t pos = 0; pos < filename_template.size(); ++pos)
            {
                if (filename_template[pos] != '{')
                {
                    result.push_back(filename_template[pos]);
                    continue;
                }

                const auto end = filename_template.find('}', pos + 1);

                const auto name = filename_template.substr(pos, end - pos + 1);
                result.append(variable_value(book, name));
                pos = end;
            }

            return result;
        }

        bool is_forbidden_filename_char(const unsigned char c)
        {
            return c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?'
                || c == '*';
        }

        bool is_reserved_windows_name(std::string_view stem)
        {
            const auto dot  = stem.find('.');
            auto       base = dot == std::string_view::npos ? stem : stem.substr(0, dot);

            while (!base.empty() && base.back() == ' ')
            {
                base.remove_suffix(1);
            }

            std::string upper;
            upper.reserve(base.size());

            for (unsigned char c : base)
            {
                upper.push_back(to_ascii_upper(c));
            }

            if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL")
            {
                return true;
            }

            if (upper.size() == 4 && (upper.starts_with("COM") || upper.starts_with("LPT")) && upper[3] >= '1' && upper[3] <= '9')
            {
                return true;
            }

            return false;
        }

        std::string sanitize_utf8(std::string_view text)
        {
            std::string out;
            out.reserve(text.size());

            auto       u8data = reinterpret_cast<const utf8proc_uint8_t*>(text.data());
            const auto size   = static_cast<utf8proc_ssize_t>(text.size());

            for (utf8proc_ssize_t pos = 0; pos < size;)
            {
                utf8proc_int32_t codepoint{-1};
                const auto       step = utf8proc_iterate(u8data + pos, size - pos, &codepoint);

                if (step <= 0 || codepoint < 0)
                {
                    out.push_back('_');
                    ++pos;
                    continue;
                }

                out.append(text.data() + pos, static_cast<size_t>(step));
                pos += step;
            }

            return out;
        }

        std::string trim_filename(std::string value)
        {
            const auto first = value.find_first_not_of(" .");

            if (first == std::string::npos)
            {
                return {};
            }

            value.erase(0, first);

            while (!value.empty() && (value.back() == ' ' || value.back() == '.'))
            {
                value.pop_back();
            }

            return value;
        }

        std::string sanitize_stem(std::string stem)
        {
            stem = sanitize_utf8(stem);

            for (char& c : stem)
            {
                if (is_forbidden_filename_char(static_cast<unsigned char>(c)))
                {
                    c = '_';
                }
            }

            stem = trim_filename(std::move(stem));

            if (stem.empty())
            {
                return {};
            }

            if (is_reserved_windows_name(stem))
            {
                stem.insert(stem.begin(), '_');
            }

            return stem;
        }

        std::string normalize_extension(std::string_view extension)
        {
            while (!extension.empty() && extension.front() == '.')
            {
                extension.remove_prefix(1);
            }

            while (!extension.empty() && extension.back() == '.')
            {
                extension.remove_suffix(1);
            }

            if (extension.empty() || extension.size() > max_extension_bytes)
            {
                return "fb2";
            }

            std::string result{extension};

            for (unsigned char c : result)
            {
                if (!is_ascii_alnum(c) && c != '.' && c != '-' && c != '_')
                {
                    return "fb2";
                }
            }

            return result;
        }

        size_t utf8_prefix_bytes(std::string_view text, size_t max_codepoints)
        {
            auto       u8data = reinterpret_cast<const utf8proc_uint8_t*>(text.data());
            const auto size   = static_cast<utf8proc_ssize_t>(text.size());
            size_t     count{};
            size_t     pos{};

            while (pos < text.size() && count < max_codepoints)
            {
                utf8proc_int32_t codepoint{-1};
                const auto       step = utf8proc_iterate(u8data + pos, size - static_cast<utf8proc_ssize_t>(pos), &codepoint);

                if (step <= 0)
                {
                    ++pos;
                    ++count;
                    continue;
                }

                pos += static_cast<size_t>(step);
                ++count;
            }

            return pos;
        }

        void pop_back_utf8(std::string& text)
        {
            while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80)
            {
                text.pop_back();
            }

            if (!text.empty())
            {
                text.pop_back();
            }
        }

        std::string finalize_stem(std::string stem, size_t extension_codepoints, size_t extension_bytes)
        {
            if (stem.empty())
            {
                stem = "book";
            }

            const size_t max_codepoints_for_stem =
                max_filename_codepoints > extension_codepoints + 1 ? max_filename_codepoints - extension_codepoints - 1 : 1;

            stem.resize(utf8_prefix_bytes(stem, max_codepoints_for_stem));
            stem = trim_filename(std::move(stem));

            while (!stem.empty() && stem.size() + extension_bytes + 1 > max_filename_bytes)
            {
                pop_back_utf8(stem);
                stem = trim_filename(std::move(stem));
            }

            if (stem.empty())
            {
                stem = "book";
            }

            if (is_reserved_windows_name(stem))
            {
                stem.insert(stem.begin(), '_');
            }

            return stem;
        }
    }

    std::span<const filename_variable> filename_variables()
    {
        return variables;
    }

    std::expected<void, std::string> validate_filename_template(std::string_view filename_template)
    {
        if (filename_template.empty())
        {
            return std::unexpected{to_utf8(_("filename template is empty"))};
        }

        for (size_t pos = 0; pos < filename_template.size(); ++pos)
        {
            if (filename_template[pos] == '}')
            {
                return std::unexpected{to_utf8(_("filename template has an unexpected '}'"))};
            }

            if (filename_template[pos] != '{')
            {
                continue;
            }

            const auto end = filename_template.find('}', pos + 1);

            if (end == std::string_view::npos)
            {
                return std::unexpected{to_utf8(_("filename template has an unclosed variable"))};
            }

            const auto name = filename_template.substr(pos, end - pos + 1);

            if (!is_known_variable(name))
            {
                return std::unexpected{to_utf8(wxString::Format(_("unknown filename variable: %s"),
                                                                wxString::FromUTF8(name.data(), name.size())))};
            }

            pos = end;
        }

        return {};
    }

    std::expected<std::string, std::string> make_export_filename(const book_item& book, std::string_view filename_template)
    {
        if (filename_template.empty())
        {
            filename_template = default_filename_template;
        }

        if (const auto valid = validate_filename_template(filename_template); !valid)
        {
            return std::unexpected{valid.error()};
        }

        const auto extension = normalize_extension(book.file.ext);
        auto       stem      = sanitize_stem(expand_template(book, filename_template));

        if (stem.empty() && filename_template != default_filename_template)
        {
            stem = sanitize_stem(expand_template(book, default_filename_template));
        }

        stem = finalize_stem(std::move(stem), book_index::codepoint_count(extension), extension.size());

        return std::format("{}.{}", stem, extension);
    }

    std::expected<std::filesystem::path, std::string> export_book(const book_collection&       collection,
                                                                  const book_item&             book,
                                                                  const std::filesystem::path& output_dir,
                                                                  std::string_view             filename_template)
    {
        if (filename_template.empty())
        {
            filename_template = default_filename_template;
        }

        const auto filename = make_export_filename(book, filename_template);

        if (!filename)
        {
            return std::unexpected{filename.error()};
        }

        std::error_code ec;

        if (!std::filesystem::exists(output_dir, ec) || !std::filesystem::is_directory(output_dir, ec))
        {
            return std::unexpected{to_utf8(wxString::Format(_("output directory does not exist: \"%s\""),
                                                            wxString::FromUTF8(path_to_utf8(output_dir))))};
        }

        const auto archive_path = book_archive_path(collection, book);

        if (!archive_path)
        {
            return std::unexpected{archive_path.error()};
        }

        if (!std::filesystem::exists(*archive_path, ec))
        {
            return std::unexpected{to_utf8(wxString::Format(_("source archive does not exist: \"%s\""),
                                                            wxString::FromUTF8(path_to_utf8(*archive_path))))};
        }

        const auto member = book_member_name(book);

        if (!member)
        {
            return std::unexpected{member.error()};
        }

        zip_reader reader;

        if (const auto opened = reader.open(*archive_path); !opened)
        {
            return std::unexpected{opened.error()};
        }

        auto data = reader.read_member(*member);

        if (!data)
        {
            return std::unexpected{std::format("{}: {}", path_to_utf8(*archive_path), data.error())};
        }

        const auto target = output_dir / path_from_utf8(*filename);
        auto       temp   = target;
        temp += ".part";

        int       error{};
        const int fd = create_exclusive(temp, error);

        if (fd < 0)
        {
            const wxString reason = error == EEXIST
                                        ? _("the temporary file already exists")
                                        : error_message_to_wx(std::error_code{error, std::generic_category()}.message());

            return std::unexpected{to_utf8(wxString::Format(_("can not create file \"%s\": %s"),
                                                            wxString::FromUTF8(path_to_utf8(temp)),
                                                            reason))};
        }

        const bool written = write_all(fd, *data);
        const bool closed  = close_file(fd);

        if (!written || !closed)
        {
            std::filesystem::remove(temp, ec);
            return std::unexpected{to_utf8(wxString::Format(_("can not write file: \"%s\""),
                                                            wxString::FromUTF8(path_to_utf8(temp))))};
        }

        std::filesystem::rename(temp, target, ec);

        std::error_code target_ec;
        const auto      target_type =
            ec ? std::filesystem::symlink_status(target, target_ec).type() : std::filesystem::file_type::none;

        // The fallback moves the target aside, which is safe only for a regular file: a directory or a
        // link would disappear from its name.
        if (ec && target_type == std::filesystem::file_type::regular)
        {
            // Some platforms refuse to replace an existing file, so move the old file aside in the
            // temporary namespace of the export, retry, and put it back when the retry fails.
            auto            backup = temp;
            std::error_code backup_ec;
            backup += ".bak";

            // An existing backup is left untouched: it may be the only copy an earlier run kept.
            // A missing path is not an error, although libstdc++ still reports ENOENT through ec.
            const auto backup_status = std::filesystem::symlink_status(backup, backup_ec);

            const bool backup_is_absent =
                backup_status.type() == std::filesystem::file_type::not_found
                && (!backup_ec || backup_ec == std::errc::no_such_file_or_directory);

            if (!backup_is_absent)
            {
                std::filesystem::remove(temp, backup_ec);
                return std::unexpected{to_utf8(wxString::Format(
                    _("can not replace file \"%s\": \"%s\" already exists or can not be checked"),
                    wxString::FromUTF8(path_to_utf8(target)),
                    wxString::FromUTF8(path_to_utf8(backup))))};
            }

            std::filesystem::rename(target, backup, backup_ec);

            if (backup_ec)
            {
                // Report why the existing file could not be moved aside instead of the first error.
                ec = backup_ec;
            }
            else
            {
                std::filesystem::rename(temp, target, ec);

                if (ec)
                {
                    std::error_code restore_ec;

                    if (std::filesystem::rename(backup, target, restore_ec); restore_ec)
                    {
                        // A separate code for the cleanup: reuse would replace the restore error in the message.
                        const auto      restore_error = restore_ec.message();
                        std::error_code cleanup_ec;

                        std::filesystem::remove(temp, cleanup_ec);
                        return std::unexpected{to_utf8(wxString::Format(
                            _("can not replace file \"%s\": %s; restoring the previous file failed (%s), it is kept as \"%s\""),
                            wxString::FromUTF8(path_to_utf8(target)),
                            error_message_to_wx(ec.message()),
                            error_message_to_wx(restore_error),
                            wxString::FromUTF8(path_to_utf8(backup))))};
                    }
                }
                else if (std::filesystem::remove(backup, backup_ec); backup_ec)
                {
                    std::println("Can not remove backup \"{}\": {}", path_to_utf8(backup), backup_ec.message());
                }
            }
        }

        if (ec)
        {
            const auto error = ec.message();
            std::filesystem::remove(temp, ec);
            return std::unexpected{to_utf8(wxString::Format(_("can not replace file \"%s\": %s"),
                                                            wxString::FromUTF8(path_to_utf8(target)),
                                                            error_message_to_wx(error)))};
        }

        return target;
    }
}
