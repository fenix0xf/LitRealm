#include "pch.hpp"

#include "test_framework.hpp"

#include "inpx/zip_reader.hpp"

namespace
{
    std::filesystem::path write_zip(const std::string& name, const std::string& member, const std::string& data)
    {
        const auto dir = std::filesystem::temp_directory_path() / "litrealm_tests";

        std::error_code ec;
        std::filesystem::create_directories(dir, ec);

        const auto path = dir / name;

        mzip::zip_file zip;
        const auto     written = zip.writestr(member, data);
        tests::expect(written.has_value(), "write archive member");

        const auto saved = zip.save(path);
        tests::expect(saved.has_value(), "save archive");

        return path;
    }

    tests::test_adder zip_reader_member{"zip_reader.member", []
    {
        const auto path = write_zip("zip_reader_ok.zip", "book.fb2", "<FictionBook/>");

        {
            litrealm::zip_reader reader;
            const auto           opened = reader.open(path);

            tests::expect(opened.has_value(), "open archive");

            if (opened)
            {
                const auto data = reader.read_member("book.fb2");

                tests::expect(data.has_value(), "read member");

                if (data)
                {
                    const std::string_view text{reinterpret_cast<const char*>(data->data()), data->size()};

                    tests::expect(text == "<FictionBook/>", "member content");
                }
            }
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder zip_reader_member_too_large{"zip_reader.member_too_large", []
    {
        const auto path = write_zip("zip_reader_large.zip", "book.fb2", "<FictionBook/>");

        std::fstream stream{path, std::ios::in | std::ios::out | std::ios::binary};
        tests::expect(stream.is_open(), "open archive for patching");

        if (stream.is_open())
        {
            stream.seekg(0, std::ios::end);
            const auto size = static_cast<size_t>(stream.tellg());

            std::vector<unsigned char> bytes(size);
            stream.seekg(0);
            stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));

            // The end-of-central-directory record is the last structure; its central directory offset is
            // at +16. The first central directory header's uncompressed size is at +24.
            size_t eocd = std::string::npos;

            for (size_t i = size >= 4 ? size - 4 : 0;; --i)
            {
                if (bytes[i] == 0x50 && bytes[i + 1] == 0x4b && bytes[i + 2] == 0x05 && bytes[i + 3] == 0x06)
                {
                    eocd = i;
                    break;
                }

                if (i == 0)
                {
                    break;
                }
            }

            tests::expect(eocd != std::string::npos, "end of central directory found");

            if (eocd != std::string::npos)
            {
                const auto directory_offset = static_cast<size_t>(bytes[eocd + 16]) | (static_cast<size_t>(bytes[eocd + 17]) << 8)
                                            | (static_cast<size_t>(bytes[eocd + 18]) << 16) | (static_cast<size_t>(bytes[eocd + 19]) << 24);

                tests::expect(directory_offset + 28 <= size, "central directory offset is inside the file");
                tests::expect(bytes[directory_offset] == 0x50 && bytes[directory_offset + 1] == 0x4b
                                  && bytes[directory_offset + 2] == 0x01 && bytes[directory_offset + 3] == 0x02,
                              "central directory header found");

                // Declare 4 GiB, above the 512 MiB member limit, without storing the data.
                bytes[directory_offset + 24] = 0xFF;
                bytes[directory_offset + 25] = 0xFF;
                bytes[directory_offset + 26] = 0xFF;
                bytes[directory_offset + 27] = 0xFF;

                stream.seekp(0);
                stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(size));
            }
        }

        stream.close();

        {
            litrealm::zip_reader reader;
            const auto           opened = reader.open(path);

            tests::expect(opened.has_value(), "open the patched archive");

            if (opened)
            {
                const auto data = reader.read_member("book.fb2");

                tests::expect(!data.has_value(), "a member declaring 4 GiB is rejected");

                if (!data)
                {
                    tests::expect(data.error().find("too large") != std::string::npos, "the error names the size limit");
                }
            }
        }

        std::filesystem::remove(path);
    }};
}
