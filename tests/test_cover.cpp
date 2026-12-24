#include "pch.hpp"

#include "test_framework.hpp"
#include "test_support.hpp"

#include "books_cover.hpp"
#include "inpx/inpx_loader.hpp"

#include <wx/strconv.h>

namespace
{
    constexpr std::string_view png_base64 =
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=";

    std::string make_fb2(std::string_view encoding, bool coverpage, bool image, std::string_view image_id = "cover.png")
    {
        std::string xml = std::format(R"(<?xml version="1.0" encoding="{}"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
<description><title-info><book-title>Test</book-title>)",
                                      encoding);

        if (coverpage)
        {
            xml.append(std::format(R"(<coverpage><image l:href="#{}"/></coverpage>)", image_id));
        }

        xml.append("</title-info></description><body><section><p>Текст книги</p></section></body>");

        if (image)
        {
            xml.append(std::format(R"(<binary id="{}" content-type="image/png">{}</binary>)", image_id, png_base64));
        }

        xml.append("</FictionBook>");

        return xml;
    }

    std::expected<litrealm::book_collection, std::string> load_fb2_book(std::string_view name,
                                                                        std::string_view book_id,
                                                                        std::string_view fb2)
    {
        const std::string inp_name = std::format("{}.inp", name);

        const auto inpx_path = tests::write_temp_inpx(std::string{name},
        {
            {inp_name, tests::make_inp_line(tests::make_default_fields(book_id, "Cover book")) + "\n"},
        });

        auto zip_path = inpx_path.parent_path() / std::filesystem::path{inp_name}.replace_extension(".zip");

        mzip::zip_file zip;
        const auto     written = zip.writestr("f1.fb2", fb2);
        tests::expect(written.has_value(), std::format("write FB2: {}", written ? "" : written.error().estring));

        const auto saved = zip.save(zip_path);
        tests::expect(saved.has_value(), std::format("save archive: {}", saved ? "" : saved.error().estring));

        litrealm::inpx_loader loader;
        return loader.load(inpx_path);
    }

    bool is_png(const std::vector<std::byte>& data)
    {
        static constexpr std::array<unsigned char, 8> signature{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

        return data.size() >= signature.size() && std::memcmp(data.data(), signature.data(), signature.size()) == 0;
    }

    tests::test_adder cover_utf8{"cover.utf8", []
    {
        auto collection = load_fb2_book("cover_utf8.inpx", "5001", make_fb2("utf-8", true, true));

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5001);
            tests::expect(it != collection->data.end(), "book 5001 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);

                tests::expect(cover.has_value(), "UTF-8 cover extraction must succeed");
                tests::expect(cover && is_png(*cover), "UTF-8 cover is decoded as PNG");
            }
        }
    }};

    tests::test_adder cover_cp1251{"cover.cp1251", []
    {
        const std::string utf8_fb2 = make_fb2("windows-1251", true, true);
        const wxString    text     = wxString::FromUTF8(utf8_fb2.data(), utf8_fb2.size());
        const wxCSConv    conv{wxT("windows-1251")};
        const auto        encoded = text.mb_str(conv);

        tests::expect(encoded.length() > 0, "test FB2 must convert to windows-1251");

        const std::string cp1251_fb2{encoded.data(), encoded.length()};

        auto collection = load_fb2_book("cover_cp1251.inpx", "5002", cp1251_fb2);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5002);
            tests::expect(it != collection->data.end(), "book 5002 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);

                tests::expect(cover.has_value(), "windows-1251 cover extraction must succeed");
                tests::expect(cover && is_png(*cover), "windows-1251 cover is decoded as PNG");
            }
        }
    }};

    tests::test_adder cover_none{"cover.none", []
    {
        auto collection = load_fb2_book("cover_none.inpx", "5003", make_fb2("utf-8", false, false));

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5003);
            tests::expect(it != collection->data.end(), "book 5003 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);

                tests::expect(cover.has_value(), "missing cover is not an error");
                tests::expect(cover && cover->empty(), "missing cover returns empty bytes");
            }
        }
    }};

    tests::test_adder cover_fallback{"cover.fallback", []
    {
        auto collection = load_fb2_book("cover_fallback.inpx", "5004", make_fb2("utf-8", false, true));

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5004);
            tests::expect(it != collection->data.end(), "book 5004 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);

                tests::expect(cover.has_value(), "fallback image extraction must succeed");
                tests::expect(cover && is_png(*cover), "fallback image is decoded as PNG");
            }
        }
    }};

    tests::test_adder cover_missing_reference{"cover.missing_reference", []
    {
        auto collection = load_fb2_book("cover_missing_ref.inpx", "5005", make_fb2("utf-8", true, true, "missing.png"));

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5005);
            tests::expect(it != collection->data.end(), "book 5005 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);

                tests::expect(cover.has_value(), "missing cover reference falls back to the first image");
                tests::expect(cover && is_png(*cover), "fallback image is decoded as PNG");
            }
        }
    }};

    tests::test_adder cover_fb2_zip{"cover.fb2_zip", []
    {
        // A fb2.zip book stores the FB2 file inside a second archive.
        mzip::zip_file inner;
        const auto     inner_written = inner.writestr("book.fb2", make_fb2("utf-8", true, true));

        tests::expect(inner_written.has_value(), "write the inner FB2");

        auto inner_bytes = inner.save_to_bytes();
        tests::expect(inner_bytes.has_value(), "build the inner archive");

        if (!inner_bytes)
        {
            return;
        }

        auto fields = tests::make_default_fields("5008", "Zip cover");
        fields[5]   = "f1";      // FILE
        fields[9]   = "fb2.zip"; // EXT

        const auto inpx_path = tests::write_temp_inpx("cover_fb2_zip.inpx",
        {
            {"a.inp", tests::make_inp_line(fields) + "\n"},
        });
        const auto zip_path = inpx_path.parent_path() / "a.zip";

        mzip::zip_file outer;
        const auto     outer_written = outer.writestr("f1.fb2.zip", std::span<const std::byte>{*inner_bytes});

        tests::expect(outer_written.has_value(), "write the fb2.zip member");
        tests::expect(outer.save(zip_path).has_value(), "save the collection archive");

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(inpx_path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5008);
            tests::expect(it != collection->data.end(), "book 5008 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);

                tests::expect(cover.has_value(), "fb2.zip cover extraction must succeed");
                tests::expect(cover && is_png(*cover), "fb2.zip cover is decoded as PNG");
            }
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};

    tests::test_adder cover_fb2_in_zip_ext{"cover.fb2_in_zip_ext", []
    {
        // INPX records with FILE="f1.fb2" and EXT="zip" must also extract FB2 covers.
        mzip::zip_file inner;
        tests::expect(inner.writestr("book.fb2", make_fb2("utf-8", true, true)).has_value(), "write inner FB2");
        auto inner_bytes = inner.save_to_bytes();
        tests::expect(inner_bytes.has_value(), "build inner zip");
        if (!inner_bytes) return;

        auto fields = tests::make_default_fields("5009", "Nested zip cover");
        fields[5]   = "f1.fb2";
        fields[9]   = "zip";

        const auto inpx_path = tests::write_temp_inpx("cover_fb2_in_zip_ext.inpx",
        {
            {"a.inp", tests::make_inp_line(fields) + "\n"},
        });
        const auto zip_path = inpx_path.parent_path() / "a.zip";

        mzip::zip_file outer;
        tests::expect(outer.writestr("f1.fb2.zip", std::span<const std::byte>{*inner_bytes}).has_value(), "write outer member");
        tests::expect(outer.save(zip_path).has_value(), "save outer zip");

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(inpx_path);
        tests::expect(collection.has_value(), "load must succeed");
        if (collection)
        {
            const auto it = collection->data.find(5009);
            tests::expect(it != collection->data.end(), "book 5009 present");
            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);
                tests::expect(cover.has_value() && is_png(*cover), "FILE=*.fb2 EXT=zip cover is decoded as PNG");
            }
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};

    tests::test_adder cover_broken_only{"cover.broken_only", []
    {
        // Without a cover page and with the only image broken, the book has no cover and the reason matters.
        const std::string fb2 = R"(<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
<description><title-info><book-title>Test</book-title></title-info></description>
<body><section><p>Текст книги</p></section></body>
<binary id="empty.png" content-type="image/png"></binary>
</FictionBook>)";

        auto collection = load_fb2_book("cover_broken_only.inpx", "5007", fb2);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5007);
            tests::expect(it != collection->data.end(), "book 5007 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);

                tests::expect(!cover.has_value(), "a book with only a broken image reports the reason");
                tests::expect(!cover && cover.error() == "cover image is empty", "the decoding error is passed through");
            }
        }
    }};

    tests::test_adder cover_broken_reference{"cover.broken_reference", []
    {
        // The cover page points at an empty binary, but the book still carries a usable image.
        const std::string fb2 = std::format(R"(<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
<description><title-info><book-title>Test</book-title><coverpage><image l:href="#empty.png"/></coverpage></title-info></description>
<body><section><p>Текст книги</p></section></body>
<binary id="empty.png" content-type="image/png"></binary>
<binary id="other.png" content-type="image/png">{}</binary>
</FictionBook>)",
                                              png_base64);

        auto collection = load_fb2_book("cover_broken_ref.inpx", "5006", fb2);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5006);
            tests::expect(it != collection->data.end(), "book 5006 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);

                tests::expect(cover.has_value(), "an undecodable cover page falls back to another image");
                tests::expect(cover && is_png(*cover), "the fallback image is decoded as PNG");
            }
        }
    }};

    tests::test_adder cover_non_fb2_and_cdata{"cover.non_fb2_and_cdata", []
    {
        // Non-FB2 extensions return empty bytes without touching any archive.
        litrealm::book_collection empty_collection;
        empty_collection.inpx_path = std::filesystem::temp_directory_path() / "missing.inpx";
        empty_collection.source_archives.emplace_back("nonexistent.zip");

        litrealm::book_item pdf_book;
        pdf_book.unique_id = 5010;
        pdf_book.file.name = "doc";
        pdf_book.file.ext  = "pdf";

        const auto pdf_cover = litrealm::extract_cover(empty_collection, pdf_book);
        tests::expect(pdf_cover.has_value() && pdf_cover->empty(), "pdf book skips cover extraction");

        pdf_book.file.ext = "EPUB";
        const auto epub_cover = litrealm::extract_cover(empty_collection, pdf_book);
        tests::expect(epub_cover.has_value() && epub_cover->empty(), "epub book skips cover extraction");

        // Whitespace around CDATA inside <binary> still decodes.
        const std::string fb2 = std::format(R"(<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
<description><title-info><book-title>Test</book-title><coverpage><image l:href="#cover.png"/></coverpage></title-info></description>
<body><section><p>Текст книги</p></section></body>
<binary id="cover.png" content-type="image/png">
  <![CDATA[{}]]>
</binary>
</FictionBook>)",
                                            png_base64);

        auto collection = load_fb2_book("cover_cdata_ws.inpx", "5011", fb2);
        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5011);
            tests::expect(it != collection->data.end(), "book 5011 present");

            if (it != collection->data.end())
            {
                const auto cover = litrealm::extract_cover(*collection, it->second);
                tests::expect(cover.has_value() && is_png(*cover), "whitespace-padded CDATA cover decodes as PNG");
            }
        }
    }};

    tests::test_adder cover_annotation_and_partial{"cover.annotation_and_partial", []
    {
        // UTF-8 annotation with XML entities, HTML-injection attempt, and broken cover binary.
        const std::string fb2 = R"(<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
<description><title-info><book-title>Test</book-title>
<annotation><p>Цитата &quot;Привет&quot; &#x2014; &lt;script&gt;alert(1)&lt;/script&gt;</p><p><emphasis>Курсив</emphasis></p></annotation>
<coverpage><image l:href="#broken.png"/></coverpage>
</title-info></description>
<body><section><p>Текст</p></section></body>
<binary id="broken.png" content-type="image/png"></binary>
</FictionBook>)";

        auto collection = load_fb2_book("cover_annot_utf8.inpx", "5020", fb2);
        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(5020);
            tests::expect(it != collection->data.end(), "book 5020 present");

            if (it != collection->data.end())
            {
                const auto preview = litrealm::extract_preview(*collection, it->second);
                tests::expect(preview.has_value(), "extract_preview succeeds with partial result");

                if (preview)
                {
                    tests::expect(!preview->cover_error.empty(), "broken cover error is preserved");
                    tests::expect(preview->annotation_html.find("&quot;Привет&quot;") != std::string::npos,
                                  "XML entities decoded and re-escaped cleanly");
                    tests::expect(preview->annotation_html.find("—") != std::string::npos,
                                  "hex numeric entity decoded to UTF-8");
                    tests::expect(preview->annotation_html.find("&lt;script&gt;") != std::string::npos,
                                  "HTML injection inside XML entity is escaped");
                    tests::expect(preview->annotation_html.find("<i>Курсив</i>") != std::string::npos,
                                  "FB2 emphasis tag converted to italic HTML");
                }
            }
        }

        // windows-1251 encoded annotation.
        const std::string utf8_cp = R"(<?xml version="1.0" encoding="windows-1251"?>
<FictionBook><description><title-info><annotation><p>Описание книги</p></annotation></title-info></description></FictionBook>)";
        const wxString    wx_cp   = wxString::FromUTF8(utf8_cp.data(), utf8_cp.size());
        const wxCSConv    conv{wxFONTENCODING_CP1251};
        const auto        encoded = wx_cp.mb_str(conv);
        const std::string cp1251{encoded.data(), encoded.length()};

        auto cp_col = load_fb2_book("cover_annot_cp1251.inpx", "5021", cp1251);
        tests::expect(cp_col.has_value(), "cp1251 load must succeed");

        if (cp_col)
        {
            const auto it = cp_col->data.find(5021);
            if (it != cp_col->data.end())
            {
                const auto preview = litrealm::extract_preview(*cp_col, it->second);
                tests::expect(preview.has_value()
                                  && preview->annotation_html.find("Описание книги") != std::string::npos,
                              "windows-1251 annotation converts to UTF-8");
            }
        }
    }};
}
