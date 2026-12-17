#include "pch.hpp"

#include "test_framework.hpp"
#include "test_support.hpp"

#include "books_export.hpp"
#include "convert/epub_writer.hpp"
#include "convert/fb2_parser.hpp"
#include "convert/text_writer.hpp"
#include "convert/zip_writer.hpp"
#include "inpx/inpx_loader.hpp"
#include "inpx/zip_reader.hpp"
#include "lib/pugixml/pugixml.hpp"

#include <cstdint>
#include <cstring>
#include <unordered_set>

namespace
{
    uint16_t read_le16(const std::span<const std::byte> data, const size_t offset)
    {
        return static_cast<uint16_t>(std::to_integer<uint8_t>(data[offset])
                                     | (static_cast<uint16_t>(std::to_integer<uint8_t>(data[offset + 1])) << 8));
    }

    uint32_t read_le32(const std::span<const std::byte> data, const size_t offset)
    {
        return static_cast<uint32_t>(std::to_integer<uint8_t>(data[offset])
                                     | (static_cast<uint32_t>(std::to_integer<uint8_t>(data[offset + 1])) << 8)
                                     | (static_cast<uint32_t>(std::to_integer<uint8_t>(data[offset + 2])) << 16)
                                     | (static_cast<uint32_t>(std::to_integer<uint8_t>(data[offset + 3])) << 24));
    }

    litrealm::book_item make_sample_book(std::string ext = "fb2", std::string file_name = "book1")
    {
        litrealm::book_item book;
        book.unique_id = 1001;
        book.authors.emplace_back("Толстой,Лев,Николаевич", ',');
        book.title     = "Война и мир";
        book.file.name = std::move(file_name);
        book.file.ext  = std::move(ext);
        book.lang      = "ru";
        return book;
    }

    tests::test_adder convert_format_matrix{"convert.format_matrix", []
    {
        using enum litrealm::export_format;
        using enum litrealm::export_compatibility;

        tests::expect(litrealm::export_formats().size() == 8, "8 export formats registered");
        tests::expect(litrealm::parse_export_format("epub3") == epub3, "parse epub3");
        tests::expect(litrealm::parse_export_format("EPUB2") == epub2, "case-insensitive parse");
        tests::expect(litrealm::parse_export_format("kepub") == kepub2, "parse kepub");
        tests::expect(litrealm::parse_export_format("kepub3") == kepub3, "parse kepub3");
        tests::expect(litrealm::parse_export_format("fb2.zip") == fb2_zip, "parse fb2.zip");
        tests::expect(litrealm::parse_export_format("md") == markdown, "parse md");
        tests::expect(litrealm::parse_export_format("unknown-fmt") == original, "unknown key falls back to original");

        const auto fb2_book      = make_sample_book("fb2");
        const auto empty_ext     = make_sample_book("");
        const auto upper_fb2     = make_sample_book("FB2");
        const auto fb2_zip_book  = make_sample_book("fb2.zip");
        const auto fb2_split_zip = make_sample_book("zip", "12345.fb2");
        const auto kepub_split   = make_sample_book("epub", "12345.kepub");
        const auto epub_book     = make_sample_book("EPUB");
        const auto txt_book      = make_sample_book("txt");
        const auto md_book       = make_sample_book("markdown");
        const auto pdf_book      = make_sample_book("pdf");

        tests::expect(litrealm::classify_export(fb2_book, original) == passthrough, "fb2 -> original");
        tests::expect(litrealm::classify_export(fb2_book, fb2_zip) == convert_fb2, "fb2 -> fb2.zip");
        tests::expect(litrealm::classify_export(fb2_book, epub3) == convert_fb2, "fb2 -> epub3");
        tests::expect(litrealm::classify_export(empty_ext, epub2) == convert_fb2, "empty ext treated as fb2");
        tests::expect(litrealm::classify_export(upper_fb2, kepub3) == convert_fb2, "uppercase FB2 -> kepub3");

        tests::expect(litrealm::classify_export(fb2_zip_book, fb2_zip) == passthrough, "fb2.zip -> fb2.zip passthrough");
        tests::expect(litrealm::classify_export(fb2_zip_book, epub3) == convert_fb2, "fb2.zip -> epub3 convert");
        tests::expect(litrealm::classify_export(fb2_split_zip, fb2_zip) == passthrough, "FILE=*.fb2 EXT=zip passthrough");
        tests::expect(litrealm::classify_export(fb2_split_zip, txt) == convert_fb2, "FILE=*.fb2 EXT=zip -> txt convert");

        tests::expect(litrealm::classify_export(epub_book, epub2) == passthrough, "epub -> epub2 passthrough");
        tests::expect(litrealm::classify_export(epub_book, epub3) == passthrough, "epub -> epub3 passthrough");
        tests::expect(litrealm::classify_export(epub_book, kepub2) == unsupported, "epub -> kepub2 unsupported");
        tests::expect(litrealm::classify_export(kepub_split, kepub2) == passthrough, "FILE=*.kepub EXT=epub -> kepub2 passthrough");
        tests::expect(litrealm::classify_export(kepub_split, kepub3) == passthrough, "FILE=*.kepub EXT=epub -> kepub3 passthrough");
        tests::expect(litrealm::classify_export(txt_book, txt) == passthrough, "txt -> txt passthrough");
        tests::expect(litrealm::classify_export(md_book, markdown) == passthrough, "markdown -> md passthrough");
        tests::expect(litrealm::classify_export(pdf_book, original) == passthrough, "pdf -> original passthrough");
        tests::expect(litrealm::classify_export(pdf_book, epub3) == unsupported, "pdf -> epub3 unsupported");

        const auto pdf_epub_name = litrealm::make_export_filename(pdf_book, litrealm::default_filename_template, epub3);
        tests::expect(!pdf_epub_name.has_value(), "make_export_filename rejects unsupported pdf -> epub3");

        // Long Cyrillic title + .kepub.epub + ".part.bak" must stay well below 255 bytes.
        auto long_book = make_sample_book("fb2");
        long_book.title.clear();
        for (int i = 0; i < 60; ++i)
        {
            long_book.title += "ДлинноеНазваниеКниги";
        }
        const auto kepub_name = litrealm::make_export_filename(long_book, "{title}", kepub3);
        tests::expect(kepub_name.has_value(), "long kepub filename generated");
        if (kepub_name)
        {
            tests::expect(kepub_name->ends_with(".kepub.epub"), "ends with .kepub.epub");
            tests::expect(kepub_name->size() + std::string_view{".part.bak"}.size() <= 255, "fits 255-byte fs limit with .part.bak");
        }
    }};

    tests::test_adder convert_zip_writer_ocf_mimetype{"convert.zip_writer_ocf_mimetype", []
    {
        litrealm::convert::zip_writer zw;
        tests::expect(zw.begin().has_value(), "zip_writer begin");
        tests::expect(zw.add_stored("mimetype", "application/epub+zip", true).has_value(), "add stored mimetype");
        const std::string payload = "Hello EPUB world! Repeating text to ensure deflation works: Hello EPUB world!";
        tests::expect(zw.add_deflated("OEBPS/hello.txt", payload, true).has_value(), "add deflated content");

        const auto archive = zw.finish();
        tests::expect(archive.has_value(), "zip_writer finish");
        if (!archive)
        {
            return;
        }

        const auto bytes = std::span<const std::byte>{*archive};
        tests::expect(bytes.size() >= 100, "archive has entries");
        if (bytes.size() < 100)
        {
            return;
        }

        // Local File Header for entry 0 ("mimetype"):
        tests::expect(read_le32(bytes, 0) == 0x04034B50u, "LFH signature");
        tests::expect((read_le16(bytes, 6) & 0x0008u) == 0u, "no data descriptor bit (bit 3)");
        tests::expect((read_le16(bytes, 6) & 0x0800u) == 0u, "ASCII filename (no UTF-8 flag bit 11)");
        tests::expect(read_le16(bytes, 8) == 0u, "compression method is STORED (0)");
        tests::expect(read_le32(bytes, 14) == 0x2CAB616Fu, "exact CRC-32 of application/epub+zip");
        tests::expect(read_le32(bytes, 18) == 20u, "compressed size == 20");
        tests::expect(read_le32(bytes, 22) == 20u, "uncompressed size == 20");
        tests::expect(read_le16(bytes, 26) == 8u, "filename length == 8");
        tests::expect(read_le16(bytes, 28) == 0u, "extra length == 0");

        const std::string_view literal{reinterpret_cast<const char*>(bytes.data() + 30), 28};
        tests::expect(literal == "mimetypeapplication/epub+zip", "exact uncompressed OCF mimetype payload at offset 30");

        // Local File Header for entry 1 ("OEBPS/hello.txt", deflated, starts at offset 58):
        // Verifies MZ_DEFAULT_LEVEL preserves MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE and MZ_ZIP_FLAG_ASCII_FILENAME.
        tests::expect(read_le32(bytes, 58) == 0x04034B50u, "entry 1 LFH signature at offset 58");
        tests::expect((read_le16(bytes, 58 + 6) & 0x0008u) == 0u, "entry 1 has no data descriptor bit (bit 3)");
        tests::expect((read_le16(bytes, 58 + 6) & 0x0800u) == 0u, "entry 1 respects ASCII filename flag (bit 11 == 0)");
        tests::expect(read_le16(bytes, 58 + 8) == 8u, "entry 1 compression method is DEFLATED (8)");
        tests::expect(read_le32(bytes, 58 + 14) != 0u, "entry 1 non-zero CRC-32 in LFH");
        tests::expect(read_le32(bytes, 58 + 18) > 0u, "entry 1 non-zero compressed size in LFH");
        tests::expect(read_le32(bytes, 58 + 22) == static_cast<uint32_t>(payload.size()), "entry 1 exact uncompressed size in LFH");
    }};

    tests::test_adder convert_fb2_zip_roundtrip{"convert.fb2_zip_roundtrip", []
    {
        auto pdf_fields = tests::make_default_fields("8002", "PDF Book");
        pdf_fields[5]   = "p1";
        pdf_fields[9]   = "pdf";

        const auto inpx_path = tests::write_temp_inpx("convert_fb2_zip.inpx",
        {
            {"a.inp",
             tests::make_inp_line(tests::make_default_fields("8001", "Книга FB2")) + "\n"
                 + tests::make_inp_line(pdf_fields) + "\n"},
        });

        const std::string fb2_payload = "<?xml version=\"1.0\" encoding=\"utf-8\"?><FictionBook><body><section><p>Привет</p></section></body></FictionBook>";

        auto zip_path = inpx_path.parent_path() / "a.zip";
        {
            mzip::zip_file zip;
            tests::expect(zip.writestr("f1.fb2", fb2_payload).has_value(), "write f1.fb2");
            tests::expect(zip.save(zip_path).has_value(), "save a.zip");
        }

        litrealm::inpx_loader loader;
        const auto            collection = loader.load(inpx_path);
        tests::expect(collection.has_value(), "load inpx");

        const auto out_dir = std::filesystem::temp_directory_path() / "litrealm_tests" / "convert_fb2_zip_out";
        std::error_code ec;
        std::filesystem::remove_all(out_dir, ec);
        std::filesystem::create_directories(out_dir, ec);

        if (collection)
        {
            const auto& fb2_book = collection->data.at(8001);
            const auto  exported = litrealm::export_book(*collection, fb2_book, out_dir, "{title}-{libid}", litrealm::export_format::fb2_zip);
            tests::expect(exported.has_value(), "export to fb2.zip succeeds");

            if (exported)
            {
                tests::expect(exported->filename() == litrealm::path_from_utf8("Книга FB2-8001.fb2.zip"), "output filename");

                litrealm::zip_reader reader;
                tests::expect(reader.open(*exported).has_value(), "reopen exported fb2.zip");
                const auto member = reader.read_member("Книга FB2-8001.fb2");
                tests::expect(member.has_value(), "inner .fb2 member exists");
                if (member)
                {
                    const std::string_view text{reinterpret_cast<const char*>(member->data()), member->size()};
                    tests::expect(text == fb2_payload, "inner .fb2 matches original");
                }
            }

            // Unsupported conversion (pdf -> epub3) must fail before attempting to open missing member.
            const auto& pdf_book = collection->data.at(8002);
            const auto  bad      = litrealm::export_book(*collection, pdf_book, out_dir, "{title}", litrealm::export_format::epub3);
            tests::expect(!bad.has_value(), "pdf -> epub3 rejected");
        }

        std::filesystem::remove_all(out_dir, ec);
        std::filesystem::remove(zip_path, ec);
        std::filesystem::remove(inpx_path, ec);
    }};

    std::span<const std::byte> str_as_bytes(const std::string_view sv)
    {
        return {reinterpret_cast<const std::byte*>(sv.data()), sv.size()};
    }

    tests::test_adder convert_fb2_parser_encodings{"convert.fb2_parser_encodings", []
    {
        // 1. Windows-1251 ("Привет" = CF F0 E8 E2 E5 F2).
        const std::string cp1251_xml =
            "<?xml version=\"1.0\" encoding=\"windows-1251\"?>"
            "<FictionBook><description><title-info><book-title>\xCF\xF0\xE8\xE2\xE5\xF2</book-title></title-info></description>"
            "<body><section><p>\xCC\xE8\xF0</p></section></body></FictionBook>";
        const auto r1 = litrealm::convert::parse_fb2(str_as_bytes(cp1251_xml));
        tests::expect(r1.has_value(), "parse cp1251");
        if (r1)
        {
            tests::expect(r1->meta.title == "Привет", "cp1251 title decoded");
            tests::expect(!r1->bodies.empty() && !r1->bodies[0].sections.empty()
                              && litrealm::convert::plain_text_of(r1->bodies[0].sections[0].blocks[0].inlines) == "Мир",
                          "cp1251 body decoded");
        }

        // 2. Undeclared CP1251 fallback (no encoding="..." in prolog).
        const std::string undecl_cp1251 =
            "<?xml version=\"1.0\"?>"
            "<FictionBook><description><title-info><book-title>\xCF\xF0\xE8\xE2\xE5\xF2</book-title></title-info></description></FictionBook>";
        const auto r2 = litrealm::convert::parse_fb2(str_as_bytes(undecl_cp1251));
        tests::expect(r2.has_value() && r2->meta.title == "Привет", "undeclared cp1251 fallback");

        // 3. KOI8-R ("Привет" = F0 D2 C9 D7 C5 D4).
        const std::string koi8r_xml =
            "<?xml version=\"1.0\" encoding=\"koi8-r\"?>"
            "<FictionBook><description><title-info><book-title>\xF0\xD2\xC9\xD7\xC5\xD4</book-title></title-info></description></FictionBook>";
        const auto r3 = litrealm::convert::parse_fb2(str_as_bytes(koi8r_xml));
        tests::expect(r3.has_value() && r3->meta.title == "Привет", "koi8-r decoded");

        // 4. KOI8-U ("Київ" = EB C9 A7 D7).
        const std::string koi8u_xml =
            "<?xml version=\"1.0\" encoding=\"koi8-u\"?>"
            "<FictionBook><description><title-info><book-title>\xEB\xC9\xA7\xD7</book-title></title-info></description></FictionBook>";
        const auto r4 = litrealm::convert::parse_fb2(str_as_bytes(koi8u_xml));
        tests::expect(r4.has_value() && r4->meta.title == "Київ", "koi8-u decoded");

        // 5. ISO-8859-5 ("Мир" = BC D8 E0).
        const std::string iso5_xml =
            "<?xml version=\"1.0\" encoding=\"iso-8859-5\"?>"
            "<FictionBook><description><title-info><book-title>\xBC\xD8\xE0</book-title></title-info></description></FictionBook>";
        const auto r5 = litrealm::convert::parse_fb2(str_as_bytes(iso5_xml));
        tests::expect(r5.has_value() && r5->meta.title == "Мир", "iso-8859-5 decoded");

        // 6. UTF-16 LE with BOM and illegal control char (0x0001) that must be stripped AFTER UTF-16 decoding.
        const std::u16string u16 =
            u"<?xml version=\"1.0\" encoding=\"utf-16\"?>"
            u"<FictionBook><description><title-info><book-title>При\x0001вет</book-title></title-info></description></FictionBook>";
        std::vector<std::byte> u16le{std::byte{0xFF}, std::byte{0xFE}};
        std::vector<std::byte> u16be{std::byte{0xFE}, std::byte{0xFF}};
        for (const char16_t ch : u16)
        {
            u16le.push_back(static_cast<std::byte>(ch & 0xFF));
            u16le.push_back(static_cast<std::byte>((ch >> 8) & 0xFF));
            u16be.push_back(static_cast<std::byte>((ch >> 8) & 0xFF));
            u16be.push_back(static_cast<std::byte>(ch & 0xFF));
        }
        const auto r6 = litrealm::convert::parse_fb2(u16le);
        const auto r7 = litrealm::convert::parse_fb2(u16be);
        tests::expect(r6.has_value() && r6->meta.title == "Привет", "utf-16le decoded & control stripped");
        tests::expect(r7.has_value() && r7->meta.title == "Привет", "utf-16be decoded & control stripped");

        // 7. BOM-less UTF-16 LE.
        const auto r8 = litrealm::convert::parse_fb2(std::span<const std::byte>{u16le}.subspan(2));
        tests::expect(r8.has_value() && r8->meta.title == "Привет", "BOM-less utf-16le decoded");

        // 8. UTF-8 with BOM.
        const std::string utf8_bom =
            "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook><description><title-info><book-title>Бом</book-title></title-info></description></FictionBook>";
        const auto r9 = litrealm::convert::parse_fb2(str_as_bytes(utf8_bom));
        tests::expect(r9.has_value() && r9->meta.title == "Бом", "utf-8 BOM decoded");

        // 9. Windows-1252 (0x80 = €, 0xE9 = é) and ISO-8859-1 (0xE9 = é).
        const std::string cp1252_xml =
            "<?xml version=\"1.0\" encoding=\"windows-1252\"?>"
            "<FictionBook><description><title-info><book-title>Caf\xE9 5\x80</book-title></title-info></description></FictionBook>";
        const auto r10 = litrealm::convert::parse_fb2(str_as_bytes(cp1252_xml));
        tests::expect(r10.has_value() && r10->meta.title == "Café 5€", "cp1252 decoded");

        const std::string latin1_xml =
            "<?xml version=\"1.0\" encoding=\"iso-8859-1\"?>"
            "<FictionBook><description><title-info><book-title>Caf\xE9</book-title></title-info></description></FictionBook>";
        const auto r11 = litrealm::convert::parse_fb2(str_as_bytes(latin1_xml));
        tests::expect(r11.has_value() && r11->meta.title == "Café", "iso-8859-1 decoded");

        // 10. 8-bit UTF-8 file carrying a stale encoding="utf-16" prolog must NOT be corrupted by decode_utf16.
        const std::string stale_u16 =
            "<?xml version=\"1.0\" encoding=\"utf-16\"?>"
            "<FictionBook><description><title-info><book-title>Устаревший пролог</book-title></title-info></description></FictionBook>";
        const auto r12 = litrealm::convert::parse_fb2(str_as_bytes(stale_u16));
        tests::expect(r12.has_value() && r12->meta.title == "Устаревший пролог", "8-bit UTF-8 with stale utf-16 prolog decoded");

        // 11. Invalid non-FB2 XML fails cleanly.
        const auto r13 = litrealm::convert::parse_fb2(str_as_bytes("<not-fb2>oops"));
        tests::expect(!r13.has_value(), "non-FB2 XML rejected");
    }};

    tests::test_adder convert_fb2_parser_structure{"convert.fb2_parser_structure", []
    {
        // Minimal 1x1 PNG encoded in base64 inside whitespace-padded CDATA.
        const std::string xml =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\">"
            "<description>"
            "  <title-info>"
            "    <author><first-name>Иван</first-name><last-name>Петров</last-name></author>"
            "    <book-title>Тест &laquo;Книга&raquo;&mdash;1&#7;</book-title>"
            "    <sequence name=\"Цикл\" number=\"2\"/>"
            "    <lang>ru</lang>"
            "    <coverpage><image l:href=\"#cov.png\"/></coverpage>"
            "    <annotation><p>Аннотация&nbsp;книги.</p></annotation>"
            "  </title-info>"
            "  <document-info><id>doc-uuid-42</id></document-info>"
            "  <publish-info><isbn>978-5-00000-000-0</isbn></publish-info>"
            "</description>"
            "<body>"
            "  <title><p>Заголовок тела</p></title>"
            "  <epigraph><p>Эпиграф тела</p><text-author>Классик</text-author></epigraph>"
            "  <section id=\"sec1\">"
            "    <title><p>Глава 1</p></title>"
            "    <p><strong>Hello</strong> <emphasis>world</emphasis><a l:href=\"#n1\" type=\"note\">[1]</a></p>"
            "    <p><code> keep </code></p>"
            "    <poem><title><p>Стих</p></title><subtitle>Подзаголовок стиха</subtitle><stanza><v>Строка 1</v><v>Строка 2</v></stanza><text-author>Поэт</text-author><date>1830</date></poem>"
            "    <table><tr><th>A</th><th>B</th></tr><tr><td>1</td><td>2</td></tr></table>"
            "  </section>"
            "</body>"
            "<body name=\"appendix\"><section><title><p>Приложение</p></title><p>Текст приложения</p></section></body>"
            "<body name=\"notes\">"
            "  <section id=\"n1\"><title><p>1</p></title><p>Текст сноски</p></section>"
            "  <section><p id=\"pnote\">Сноска на параграфе</p></section>"
            "</body>"
            "<body name=\"comments\"><section id=\"n1\"><p>Дубликат n1</p></section></body>"
            "<binary id=\"cov.png\" content-type=\"application/octet-stream\">  \n<![CDATA["
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
            "]]>\n  </binary>"
            "</FictionBook>";

        // Also test via .fb2.zip wrapper!
        litrealm::convert::zip_writer zw;
        tests::expect(zw.begin().has_value(), "zw begin");
        tests::expect(zw.add_deflated("book.fb2", xml).has_value(), "zw add book.fb2");
        const auto zipped = zw.finish();
        tests::expect(zipped.has_value(), "zw finish");
        if (!zipped)
        {
            return;
        }

        const auto parsed = litrealm::convert::parse_fb2(*zipped);
        tests::expect(parsed.has_value(), "parse .fb2.zip succeeds");
        if (!parsed)
        {
            return;
        }

        tests::expect(parsed->meta.title == "Тест «Книга»—1", "HTML entities decoded & illegal &#7; stripped");
        tests::expect(parsed->meta.id == "doc-uuid-42", "document-info id parsed");
        tests::expect(parsed->meta.isbn == "978-5-00000-000-0", "publish-info isbn parsed");
        tests::expect(parsed->meta.series == "Цикл" && parsed->meta.series_index == "2", "series parsed");
        tests::expect(parsed->meta.cover_ids.size() == 1 && parsed->meta.cover_ids[0] == "cov.png", "coverpage parsed");
        tests::expect(parsed->bodies.size() == 2, "main body + appendix body parsed (notes separated)");
        tests::expect(parsed->bodies[0].preamble.size() == 1 && parsed->bodies[0].preamble[0].kind == litrealm::convert::block_kind::epigraph,
                      "body preamble epigraph parsed");

        // Inter-tag whitespace preserved in <p><strong>Hello</strong> <emphasis>world</emphasis>...</p>.
        const auto& p_inlines = parsed->bodies[0].sections[0].blocks[0].inlines;
        tests::expect(litrealm::convert::plain_text_of(p_inlines) == "Hello world[1]", "inter-tag whitespace preserved");
        tests::expect(p_inlines.size() == 4 && p_inlines[2].kind == litrealm::convert::inline_kind::emphasis, "<emphasis> parsed");
        tests::expect(p_inlines[3].kind == litrealm::convert::inline_kind::link && p_inlines[3].href == "#n1", "note link parsed");

        // Outer spaces inside <code> preserved by trim_outer_inline_ws.
        tests::expect(litrealm::convert::plain_text_of(parsed->bodies[0].sections[0].blocks[1].inlines) == " keep ",
                      "<code> outer spaces preserved");

        // <poem><subtitle> parsed.
        const auto& poem = parsed->bodies[0].sections[0].blocks[2];
        tests::expect(poem.kind == litrealm::convert::block_kind::poem && poem.poem_title.size() == 2
                          && poem.poem_title[1].kind == litrealm::convert::block_kind::subtitle,
                      "<poem><subtitle> parsed");

        // Notes deduplicated across notes/comments, plus wild <p id="pnote"> captured.
        tests::expect(parsed->notes.size() == 2, "duplicate note n1 deduplicated and pnote captured");
        tests::expect(parsed->note_index.contains("n1") && parsed->note_index.contains("pnote"), "note IDs indexed");

        // CDATA binary decoded + magic-byte PNG detected despite octet-stream attribute.
        const auto* bin = parsed->find_binary("#cov.png");
        tests::expect(bin != nullptr && bin->media_type == "image/png" && bin->data.size() > 20, "CDATA PNG decoded & detected");
    }};

    tests::test_adder convert_txt_and_markdown{"convert.txt_and_markdown", []
    {
        const std::string xml =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\">"
            "<description><title-info>"
            "  <author><first-name>Анна</first-name><last-name>Смирнова</last-name></author>"
            "  <book-title>Заголовок: \"Часть #1\" [тест\\ok]</book-title>"
            "  <sequence name=\"Мир: [1]\" number=\"3\"/>"
            "  <lang>ru</lang>"
            "  <annotation><p>Краткое описание.</p></annotation>"
            "</title-info></description>"
            "<body>"
            "  <section>"
            "    <title><p>Глава 1</p></title>"
            "    <epigraph><p>Слова мудрые</p><text-author>Иван <emphasis>Петров</emphasis></text-author></epigraph>"
            "    <p>Обычный <strong>жирный</strong> и <emphasis>курсив</emphasis> и ~тильда~ и <code>a`b</code><a l:href=\"#note.1\" type=\"note\">[1]</a> и <a l:href=\"#note.1\" type=\"note\">фраза</a>.</p>"
            "    <p># Не заголовок и <code> pad </code> и <a l:href=\"https://example.com/a (b)\">ссылка</a></p>"
            "    <image l:href=\"#pic1.jpg\" alt=\"Схема\"/>"
            "    <image l:href=\"#pic2.jpg\"/>"
            "    <poem><stanza><v>Строка первая</v><v>Строка вторая</v></stanza></poem>"
            "    <table><tr><td>Левая | ячейка</td><td>Правая</td></tr><tr><td>2</td><td>3</td></tr></table>"
            "  </section>"
            "</body>"
            "<body name=\"notes\">"
            "  <section id=\"note.1\"><title><p>1</p></title><p>Первый абзац сноски.</p><p>Второй абзац сноски.</p></section>"
            "</body>"
            "<body name=\"comments\">"
            "  <section id=\"note.1\"><p>Дубликат не должен появиться.</p></section>"
            "</body>"
            "</FictionBook>";

        const auto parsed = litrealm::convert::parse_fb2(str_as_bytes(xml));
        tests::expect(parsed.has_value(), "parse xml for txt/md");
        if (!parsed)
        {
            return;
        }

        const std::string txt = litrealm::convert::render_txt(*parsed);
        tests::expect(txt.find("Заголовок: \"Часть #1\" [тест\\ok]") != std::string::npos, "txt title");
        tests::expect(txt.find("Глава 1") != std::string::npos, "txt heading");
        tests::expect(txt.find("[Схема]") != std::string::npos, "txt alt image");
        tests::expect(txt.find("Первый абзац сноски.") != std::string::npos, "txt footnote");

        const std::string md = litrealm::convert::render_markdown(*parsed);
        tests::expect(md.starts_with("---\n"), "md starts with YAML front matter");
        tests::expect(md.find("title: \"Заголовок: \\\"Часть #1\\\" [тест\\\\ok]\"") != std::string::npos,
                      "YAML quotes & backslashes escaped");
        tests::expect(md.find("**жирный** и *курсив* и \\~тильда\\~ и ``a`b``[^note_1] и фраза[^note_1]") != std::string::npos,
                      "md inline strong/emphasis/tilde/code/footnote marker vs phrase");
        tests::expect(md.find("*— Иван Петров*") != std::string::npos, "text-author emphasis does not nest broken *");
        tests::expect(md.find("\\# Не заголовок и `  pad  ` и [ссылка](<https://example.com/a (b)>)") != std::string::npos,
                      "leading #, padded code, and URL with spaces/parens escaped");
        const auto first_fn_pos = md.find("[^note_1]:");
        tests::expect(first_fn_pos != std::string::npos && md.find("[^note_1]:", first_fn_pos + 1) == std::string::npos,
                      "duplicate note id produces single Markdown footnote definition");
        tests::expect(md.find("![](") == std::string::npos, "no dangling markdown image links");
        tests::expect(md.find("|  |  |\n| --- | --- |\n| Левая \\| ячейка | Правая |") != std::string::npos,
                      "headerless FB2 table gets GFM header/delimiter and pipe escaping");
        tests::expect(md.find("[^note_1]: Первый абзац сноски.\n\n    Второй абзац сноски.") != std::string::npos,
                      "multi-paragraph footnote uses 4-space continuation indentation");
        tests::expect(md.find("Строка первая  \nСтрока вторая") != std::string::npos, "poem hard line break");
    }};

    struct epub_inspector
    {
        std::unordered_map<std::string, std::string> entries;

        bool load(const std::span<const std::byte> zip_bytes)
        {
            mz_zip_archive zip{};
            if (!mz_zip_reader_init_mem(&zip, zip_bytes.data(), zip_bytes.size(), 0))
            {
                return false;
            }
            const mz_uint n = mz_zip_reader_get_num_files(&zip);
            for (mz_uint i = 0; i < n; ++i)
            {
                mz_zip_archive_file_stat st{};
                if (!mz_zip_reader_file_stat(&zip, i, &st))
                {
                    mz_zip_reader_end(&zip);
                    return false;
                }
                std::string content(static_cast<size_t>(st.m_uncomp_size), '\0');
                if (!content.empty() && !mz_zip_reader_extract_to_mem(&zip, i, content.data(), content.size(), 0))
                {
                    mz_zip_reader_end(&zip);
                    return false;
                }
                entries.emplace(st.m_filename, std::move(content));
            }
            mz_zip_reader_end(&zip);
            return true;
        }
    };

    void check_all_xml_and_unique_ids(const epub_inspector& insp, const std::string_view label)
    {
        std::unordered_map<std::string, std::unordered_set<std::string>> ids_by_entry;
        std::unordered_map<std::string, pugi::xml_document>              docs;

        for (const auto& [name, body] : insp.entries)
        {
            if (name.ends_with(".xhtml") || name.ends_with(".opf") || name.ends_with(".ncx") || name.ends_with(".xml"))
            {
                auto&      xdoc = docs[name];
                const auto res  = xdoc.load_buffer(body.data(), body.size(), pugi::parse_default, pugi::encoding_utf8);
                tests::expect(res.status == pugi::status_ok,
                              std::format("{} XML valid in {}: {}", label, name, res.description()));

                const bool is_xhtml = name.ends_with(".xhtml");
                auto&      seen_ids = ids_by_entry[name];
                auto       check_node = [&](auto&& self, const pugi::xml_node node, const bool inside_a) -> void
                {
                    const std::string_view tag{node.name()};
                    if (const auto id = node.attribute("id"); id && *id.value())
                    {
                        const std::string val = id.value();
                        const char        c0  = val.front();
                        bool              nc  = (c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z') || c0 == '_';
                        for (size_t i = 1; nc && i < val.size(); ++i)
                        {
                            const char c = val[i];
                            nc = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                                 || c == '_' || c == '-' || c == '.';
                        }
                        tests::expect(nc, std::format("{} valid NCName id '{}' in {}", label, val, name));
                        tests::expect(seen_ids.insert(val).second, std::format("{} unique id '{}' in {}", label, val, name));
                    }
                    if (is_xhtml && tag == "a")
                    {
                        tests::expect(!inside_a, std::format("{} no nested <a> in {}", label, name));
                    }
                    if (is_xhtml && tag == "blockquote")
                    {
                        bool has_elem_child = false;
                        for (const auto ch : node.children())
                        {
                            if (ch.type() == pugi::node_element)
                            {
                                has_elem_child = true;
                                break;
                            }
                        }
                        tests::expect(has_elem_child, std::format("{} non-empty <blockquote> in {}", label, name));
                    }
                    const bool next_inside_a = inside_a || (is_xhtml && tag == "a");
                    for (const auto ch : node.children())
                    {
                        if (ch.type() == pugi::node_element)
                        {
                            self(self, ch, next_inside_a);
                        }
                    }
                };
                check_node(check_node, xdoc, false);
            }
        }

        // Cross-file referential integrity: OPF manifest & spine, NCX content/@src, XHTML href/src.
        auto resolve_rel = [](const std::string_view base_entry, const std::string_view rel_path) -> std::string
        {
            const auto  slash = base_entry.rfind('/');
            std::string dir   = slash == std::string_view::npos ? std::string{} : std::string{base_entry.substr(0, slash)};
            std::string_view p = rel_path;
            while (p.starts_with("../"))
            {
                p.remove_prefix(3);
                const auto up = dir.rfind('/');
                dir           = up == std::string::npos ? std::string{} : dir.substr(0, up);
            }
            return dir.empty() ? std::string{p} : (dir + "/" + std::string{p});
        };

        if (const auto cont_it = docs.find("META-INF/container.xml"); cont_it != docs.end())
        {
            const auto rootfile = cont_it->second.child("container").child("rootfiles").child("rootfile");
            const std::string opf_path = rootfile.attribute("full-path").value();
            tests::expect(!opf_path.empty() && insp.entries.contains(opf_path),
                          std::format("{} container.xml rootfile exists: {}", label, opf_path));
        }
        else
        {
            tests::expect(false, std::format("{} META-INF/container.xml missing", label));
        }

        if (const auto opf_it = docs.find("OEBPS/content.opf"); opf_it != docs.end())
        {
            std::unordered_set<std::string> manifest_ids;
            const auto                      pkg = opf_it->second.child("package");
            for (const auto item : pkg.child("manifest").children("item"))
            {
                manifest_ids.insert(item.attribute("id").value());
                const std::string path = std::string{"OEBPS/"} + item.attribute("href").value();
                tests::expect(insp.entries.contains(path), std::format("{} manifest item exists: {}", label, path));
            }
            for (const auto ref : pkg.child("spine").children("itemref"))
            {
                const std::string idref = ref.attribute("idref").value();
                tests::expect(manifest_ids.contains(idref), std::format("{} spine idref in manifest: {}", label, idref));
            }
            for (const auto ref : pkg.child("guide").children("reference"))
            {
                const std::string_view href = ref.attribute("href").value();
                const auto             hash = href.find('#');
                const std::string      path = std::string{"OEBPS/"} + std::string{hash == std::string_view::npos ? href : href.substr(0, hash)};
                tests::expect(insp.entries.contains(path), std::format("{} guide href exists: {}", label, path));
            }
        }

        for (const auto& [name, xdoc] : docs)
        {
            if (!name.ends_with(".xhtml") && !name.ends_with(".ncx"))
            {
                continue;
            }
            auto check_links = [&](auto&& self, const pugi::xml_node node) -> void
            {
                auto verify_target = [&](const std::string_view ref)
                {
                    if (ref.empty() || ref.starts_with("http://") || ref.starts_with("https://") || ref.starts_with("mailto:"))
                    {
                        return;
                    }
                    const auto        hash = ref.find('#');
                    const std::string target_entry =
                        hash == 0 ? name : resolve_rel(name, hash == std::string_view::npos ? ref : ref.substr(0, hash));
                    tests::expect(insp.entries.contains(target_entry),
                                  std::format("{} link '{}' from {} resolves to {}", label, ref, name, target_entry));
                    if (hash != std::string_view::npos && hash + 1 < ref.size())
                    {
                        const std::string frag{ref.substr(hash + 1)};
                        tests::expect(ids_by_entry[target_entry].contains(frag),
                                      std::format("{} fragment '#{}' exists in {} (from {})", label, frag, target_entry, name));
                    }
                };

                if (const auto href = node.attribute("href"); href) verify_target(href.value());
                if (const auto src = node.attribute("src"); src) verify_target(src.value());
                for (const auto ch : node.children())
                {
                    if (ch.type() == pugi::node_element) self(self, ch);
                }
            };
            check_links(check_links, xdoc);
        }
    }

    tests::test_adder convert_epub2_and_epub3{"convert.epub2_and_epub3", []
    {
        // Minimal 1x1 PNG + minimal valid WEBP header ("RIFF....WEBP") to verify EPUB 2 skips WebP while EPUB 3 keeps it.
        const std::string fb2_xml =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\">"
            "<description>"
            "  <title-info>"
            "    <author><first-name>Лев</first-name><last-name>Толстой</last-name></author>"
            "    <book-title>Роман &amp; Эпопея</book-title>"
            "    <sequence name=\"Классика\" number=\"4\"/>"
            "    <lang>rus-cyrl-ru-variant1</lang>"
            "    <date>1972 г.</date>"
            "    <coverpage><image l:href=\"#cov.png\"/></coverpage>"
            "    <annotation><p id=\"ann1\">Аннотация романа.</p></annotation>"
            "  </title-info>"
            "  <document-info><id>urn:uuid:11111111-2222-3333-4444-555555555555</id></document-info>"
            "</description>"
            "<body>"
            "  <section>"
            "    <title><p>Книга целиком (обёртка)</p></title>"
            "    <section id=\"ch_one\">"
            "      <title><p id=\"ch_one_title\">Глава 1</p></title>"
            "      <p id=\"dup\">Смотри <a l:href=\"#p_target\">дальше</a>, <a l:href=\"#ann1\">аннотацию</a>, <a l:href=\"#ch_one_title\">заголовок</a> и сноску<a l:href=\"#1\" type=\"note\">[1]</a> и снова<a l:href=\"#1\" type=\"note\">[1]</a>.</p>"
            "      <p id=\"dup\">Повторный сырой ID в той же главе.</p>"
            "      <cite/>"
            "      <image l:href=\"#pic.webp\" alt=\"WebP pic\"/>"
            "    </section>"
            "    <section id=\"ch_two\">"
            "      <title><p>Глава 2</p></title>"
            "      <p id=\"p_target\">Целевой абзац во второй главе.</p>"
            "      <section id=\"ch_one\"><title><p>Подглава с коллизией ID</p></title><p>Текст.</p></section>"
            "      <section id=\"sub_dup\"><title><p>Подглава A</p></title><p>Текст A.</p></section>"
            "      <section id=\"sub_dup\"><title><p>Подглава B</p></title><p>Текст B.</p></section>"
            "    </section>"
            "    <section/>"
            "  </section>"
            "</body>"
            "<body name=\"notes\">"
            "  <section id=\"1\"><title><p>1</p></title><p id=\"1\">Пояснение к сноске.</p></section>"
            "</body>"
            "<binary id=\"cov.png\" content-type=\"image/png\">"
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
            "</binary>"
            "<binary id=\"pic.webp\" content-type=\"image/webp\">"
            "UklGRh4AAABXRUJQVlA4TBEAAAAvAAAAAAfQ//73v/+BiOh/AAA="
            "</binary>"
            "</FictionBook>";

        const auto doc = litrealm::convert::parse_fb2(str_as_bytes(fb2_xml));
        tests::expect(doc.has_value(), "parse fb2 for epub");
        if (!doc)
        {
            return;
        }

        // --- EPUB 2 ---
        const auto epub2 = litrealm::convert::build_epub(*doc, litrealm::convert::epub_variant::epub2);
        tests::expect(epub2.has_value(), "build epub2");
        if (epub2)
        {
            const auto bytes = std::span<const std::byte>{*epub2};
            tests::expect(bytes.size() >= 58 && read_le16(bytes, 8) == 0u && (read_le16(bytes, 6) & 0x0008u) == 0u
                              && read_le32(bytes, 14) == 0x2CAB616Fu
                              && std::string_view(reinterpret_cast<const char*>(bytes.data() + 30), 28) == "mimetypeapplication/epub+zip",
                          "epub2 raw OCF mimetype bytes");

            epub_inspector insp;
            tests::expect(insp.load(*epub2), "inspect epub2 zip");
            check_all_xml_and_unique_ids(insp, "epub2");

            tests::expect(insp.entries.contains("OEBPS/text/toc.xhtml"), "epub2 has HTML toc.xhtml");
            tests::expect(!insp.entries.contains("OEBPS/text/nav.xhtml"), "epub2 has no nav.xhtml");
            tests::expect(insp.entries.contains("OEBPS/text/ch003.xhtml"), "monolithic wrapper section split into multiple chapters");

            const auto& opf = insp.entries.at("OEBPS/content.opf");
            tests::expect(opf.find("version=\"2.0\"") != std::string::npos, "opf 2.0");
            tests::expect(opf.find("<dc:language>ru-cyrl-ru-variant1</dc:language>") != std::string::npos,
                          "rus-cyrl-ru-variant1 normalized without UAF/truncation");
            tests::expect(opf.find("<dc:date>1972</dc:date>") != std::string::npos, "free-form FB2 date normalized to YYYY");
            tests::expect(opf.find("href=\"text/toc.xhtml\"") != std::string::npos, "guide toc points to text/toc.xhtml");
            tests::expect(opf.find("image/webp") == std::string::npos, "epub2 skips non-core webp");
            tests::expect(opf.find("calibre:series") != std::string::npos, "calibre:series present");

            // Empty <cite/> omitted and empty <section/> chapter has non-empty <body> for XHTML 1.1.
            tests::expect(insp.entries.at("OEBPS/text/ch002.xhtml").find("<blockquote") == std::string::npos,
                          "empty <cite/> does not emit empty <blockquote>");
            tests::expect(insp.entries.at("OEBPS/text/ch004.xhtml").find("<p>&#160;</p>") != std::string::npos,
                          "empty <section/> chapter emits non-empty body");

            const auto& ncx = insp.entries.at("OEBPS/toc.ncx");
            tests::expect(ncx.find("urn:uuid:11111111-2222-3333-4444-555555555555") != std::string::npos, "ncx dtb:uid matches dc:identifier");

            // Cross-chapter link and distinct backlink IDs on repeated note reference.
            const auto& ch2 = insp.entries.at("OEBPS/text/ch002.xhtml");
            tests::expect(ch2.find("href=\"ch003.xhtml#id_p_target\"") != std::string::npos, "cross-chapter link rewritten");
            tests::expect(ch2.find("id=\"ref_1\"") != std::string::npos && ch2.find("id=\"ref_2\"") != std::string::npos,
                          "repeated footnote refs get unique backlink IDs");
            tests::expect(ch2.find("epub:type") == std::string::npos, "epub2 has no epub:type");

            const auto& notes = insp.entries.at("OEBPS/text/notes.xhtml");
            tests::expect(notes.find("id=\"fn_1\"") != std::string::npos, "numeric note id prefixed to NCName fn_1");
            tests::expect(notes.find("<aside") == std::string::npos, "epub2 notes do not use <aside>");
        }

        // --- EPUB 3 ---
        const auto epub3 = litrealm::convert::build_epub(*doc, litrealm::convert::epub_variant::epub3);
        tests::expect(epub3.has_value(), "build epub3");
        if (epub3)
        {
            epub_inspector insp;
            tests::expect(insp.load(*epub3), "inspect epub3 zip");
            check_all_xml_and_unique_ids(insp, "epub3");

            tests::expect(insp.entries.contains("OEBPS/text/nav.xhtml"), "epub3 has nav.xhtml");
            const auto& opf = insp.entries.at("OEBPS/content.opf");
            tests::expect(opf.find("version=\"3.0\"") != std::string::npos, "opf 3.0");
            tests::expect(opf.find("dcterms:modified") != std::string::npos, "dcterms:modified present");
            tests::expect(opf.find("properties=\"cover-image\"") != std::string::npos, "cover-image property present");
            tests::expect(opf.find("<meta name=\"cover\" content=\"cover-img\"/>") != std::string::npos, "Kindle cover meta present");
            tests::expect(opf.find("belongs-to-collection") != std::string::npos, "belongs-to-collection present");
            tests::expect(opf.find("image/webp") != std::string::npos, "epub3 includes webp");
            tests::expect(opf.find("<guide>") == std::string::npos, "epub3 omits deprecated <guide>");

            const auto& ch2 = insp.entries.at("OEBPS/text/ch002.xhtml");
            tests::expect(ch2.find("xmlns:epub=\"http://www.idpf.org/2007/ops\"") != std::string::npos, "xmlns:epub declared");
            tests::expect(ch2.find("epub:type=\"noteref\"") != std::string::npos, "epub:type=noteref present");

            const auto& notes = insp.entries.at("OEBPS/text/notes.xhtml");
            tests::expect(notes.find("<aside id=\"fn_1\" class=\"note\" epub:type=\"footnote\">") != std::string::npos,
                          "epub3 popup footnote <aside>");
        }

        // Edge cases: malformed BCP 47 subtag ("ru--ru"), invalid day date ("1972-00-00"), and control byte in fallback metadata.
        {
            const std::string min_fb2 =
                "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                "<FictionBook><description><title-info><lang>ru--ru</lang><date>1972-00-00</date></title-info></description></FictionBook>";
            litrealm::convert::fb2_fallback_metadata fb;
            fb.title = std::string{"Title\x07" "Clean"};
            const auto d2 = litrealm::convert::parse_fb2(str_as_bytes(min_fb2), fb);
            tests::expect(d2.has_value(), "parse minimal fb2");
            if (d2)
            {
                const auto e2 = litrealm::convert::build_epub(*d2, litrealm::convert::epub_variant::epub2);
                tests::expect(e2.has_value(), "build epub2 for fallback/malformed lang/date");
                if (e2)
                {
                    epub_inspector insp2;
                    tests::expect(insp2.load(*e2), "inspect minimal epub2");
                    check_all_xml_and_unique_ids(insp2, "epub2_edge");
                    const auto& opf2 = insp2.entries.at("OEBPS/content.opf");
                    tests::expect(opf2.find("<dc:language>ru</dc:language>") != std::string::npos, "ru--ru falls back to ru");
                    tests::expect(opf2.find("<dc:date>1972</dc:date>") != std::string::npos, "1972-00-00 normalized to 1972");
                    tests::expect(opf2.find("<dc:title>TitleClean</dc:title>") != std::string::npos, "control byte stripped in xml_escape");
                }
            }
        }
    }};

    tests::test_adder convert_kepub2_and_kepub3{"convert.kepub2_and_kepub3", []
    {
        const std::string fb2_xml =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\">"
            "<description><title-info>"
            "  <author><first-name>Иван</first-name><last-name>Тургенев</last-name></author>"
            "  <book-title>Записки охотника</book-title>"
            "  <lang>ru</lang>"
            "  <coverpage><image l:href=\"#cov.png\"/></coverpage>"
            "</title-info></description>"
            "<body>"
            "  <section>"
            "    <title><p>Глава первая</p></title>"
            "    <p>A <emphasis>B. C</emphasis> D. Второе предложение! Третье?</p>"
            "    <image l:href=\"#cov.png\" alt=\"Картинка\"/>"
            "    <p>Сноска<a l:href=\"#n1\" type=\"note\">[1]</a>.</p>"
            "  </section>"
            "</body>"
            "<body name=\"notes\">"
            "  <section id=\"n1\"><title><p>1</p></title><p>Примечание для Kobo.</p></section>"
            "</body>"
            "<binary id=\"cov.png\" content-type=\"image/png\">"
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
            "</binary>"
            "</FictionBook>";

        const auto doc = litrealm::convert::parse_fb2(str_as_bytes(fb2_xml));
        tests::expect(doc.has_value(), "parse fb2 for kepub");
        if (!doc)
        {
            return;
        }

        auto verify_kobo_spans = [](const std::string& xhtml, const std::string_view label, const size_t min_spans, const bool check_first_p)
        {
            pugi::xml_document xdoc;
            const auto         res = xdoc.load_buffer(xhtml.data(), xhtml.size(), pugi::parse_default | pugi::parse_ws_pcdata, pugi::encoding_utf8);
            tests::expect(res.status == pugi::status_ok, std::format("{} valid xhtml", label));

            std::unordered_set<std::string> ids;
            size_t                          span_count = 0;

            auto walk = [&](auto&& self, const pugi::xml_node node, const bool inside_kobo) -> void
            {
                const bool is_kobo = std::string_view{node.name()} == "span"
                                     && std::string_view{node.attribute("class").value()} == "koboSpan";
                if (is_kobo)
                {
                    tests::expect(!inside_kobo, std::format("{} no nested koboSpan", label));
                    const std::string id = node.attribute("id").value();
                    tests::expect(id.starts_with("kobo.") && !id.starts_with("kobo.0.") && id.find(".0") == std::string::npos,
                                  std::format("{} 1-based kobo id: {}", label, id));
                    tests::expect(ids.insert(id).second, std::format("{} unique koboSpan id: {}", label, id));
                    ++span_count;
                }
                for (const auto ch : node.children())
                {
                    if (ch.type() == pugi::node_element)
                    {
                        self(self, ch, inside_kobo || is_kobo);
                    }
                }
            };
            walk(walk, xdoc, false);
            tests::expect(span_count >= min_spans, std::format("{} emitted expected koboSpans", label));

            const auto body  = xdoc.child("html").child("body");
            const auto inner = body.child("div").child("div");
            tests::expect(std::string_view{body.child("div").attribute("id").value()} == "book-columns", "book-columns wrapper");
            tests::expect(std::string_view{inner.attribute("id").value()} == "book-inner", "book-inner wrapper");

            if (check_first_p)
            {
                const auto first_p = inner.child("p");
                std::string combined;
                auto collect = [&](auto&& self, const pugi::xml_node n) -> void
                {
                    for (const auto c : n.children())
                    {
                        if (c.type() == pugi::node_pcdata) combined.append(c.value());
                        else if (c.type() == pugi::node_element) self(self, c);
                    }
                };
                collect(collect, first_p);
                tests::expect(combined == "A B. C D. Второе предложение! Третье?",
                              std::format("{} exact whitespace preserved across tags: '{}'", label, combined));
            }
        };

        for (const auto variant : {litrealm::convert::epub_variant::kepub2, litrealm::convert::epub_variant::kepub3})
        {
            const bool is_v3 = variant == litrealm::convert::epub_variant::kepub3;
            const auto label = is_v3 ? "kepub3" : "kepub2";
            const auto data  = litrealm::convert::build_epub(*doc, variant);
            tests::expect(data.has_value(), std::format("build {}", label));
            if (!data) continue;

            epub_inspector insp;
            tests::expect(insp.load(*data), std::format("inspect {}", label));
            check_all_xml_and_unique_ids(insp, label);

            const auto& ch1 = insp.entries.at("OEBPS/text/ch001.xhtml");
            verify_kobo_spans(ch1, std::string{label} + "/ch001", 5, true);
            verify_kobo_spans(insp.entries.at("OEBPS/text/title.xhtml"), std::string{label} + "/title", 2, false);
            verify_kobo_spans(insp.entries.at("OEBPS/text/cover.xhtml"), std::string{label} + "/cover", 1, false);
            verify_kobo_spans(insp.entries.at("OEBPS/text/notes.xhtml"), std::string{label} + "/notes", 2, false);
            tests::expect(ch1.find("<div class=\"image-block\"><span class=\"koboSpan\" id=\"kobo.") != std::string::npos,
                          std::format("{} standalone <img> wrapped in koboSpan", label));

            // Navigation document must NOT contain book-columns or koboSpan.
            const auto& nav = insp.entries.at(is_v3 ? "OEBPS/text/nav.xhtml" : "OEBPS/text/toc.xhtml");
            tests::expect(nav.find("book-columns") == std::string::npos && nav.find("koboSpan") == std::string::npos,
                          std::format("{} nav/toc free of kobo markup", label));

            const auto& opf = insp.entries.at("OEBPS/content.opf");
            tests::expect(opf.find("properties=\"cover-image\"") != std::string::npos,
                          std::format("{} cover-image property present", label));

            if (is_v3)
            {
                const auto& notes = insp.entries.at("OEBPS/text/notes.xhtml");
                tests::expect(notes.find("epub:type=\"footnote\"") != std::string::npos, "kepub3 popup footnotes kept");
            }
        }
    }};

    tests::test_adder convert_review2_regressions{"convert.review2_regressions", []
    {
        // 1. Dangling fragment IDs (#1), cite with filtered WebP (#2), nested <a> (#3),
        //    inline subsection TOC anchor collisions (#7), duplicate binary (#11),
        //    multiline document-info id + dut->nl (#12).
        const std::string fb2_xml =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\">"
            "<description>"
            "  <title-info>"
            "    <book-title>A&#4294967296;B&#00000000000000000000;C&#x100000000;D</book-title>"
            "    <lang>dut</lang>"
            "    <coverpage><image l:href=\"#cov.png\"/></coverpage>"
            "  </title-info>"
            "  <document-info><id>urn:uuid:abc\n  def</id></document-info>"
            "</description>"
            "<body>"
            "  <section id=\"s1\">"
            "    <title><p>Глава</p></title>"
            "    <p id=\"p1\">Ссылки: <a l:href=\"#img_w\">img</a>, <a l:href=\"#img_in\">in</a>, "
            "      <a l:href=\"#t_empty\">tbl</a>, <a l:href=\"#ref_a\">ref</a>, "
            "      <a l:href=\"#bad_lnk\">bad</a>, <a l:href=\"#c_empty_id\">cite</a></p>"
            "    <p><a id=\"ref_a\" l:href=\"#1\" type=\"note\">[1]</a> и <a id=\"bad_lnk\" l:href=\"#missing\">нет</a></p>"
            "    <p><a l:href=\"#1\">outer <a l:href=\"https://example.com\">inner</a></a></p>"
            "    <image id=\"img_w\" l:href=\"#pic.webp\"/>"
            "    <p><image id=\"img_in\" l:href=\"#pic.webp\"/></p>"
            "    <table id=\"t_empty\"/>"
            "    <cite><image l:href=\"#pic.webp\"/></cite>"
            "    <cite id=\"c_empty_id\"><image l:href=\"#pic.webp\"/></cite>"
            "    <section id=\"s1\"><title><p>Подглава главы</p></title><p id=\"sub_clash\">Текст 1</p></section>"
            "    <section id=\"p1\"><title><p>Подглава абзаца</p></title><p>Текст 2</p></section>"
            "    <section id=\"sub_clash\"><title><p>Подглава соседа</p></title><p>Текст 3</p></section>"
            "  </section>"
            "  <section><title><p>Глава 2</p></title><p>Конец</p></section>"
            "</body>"
            "<body name=\"notes\">"
            "  <section id=\"1\"><title><p>1</p></title><p>Сноска</p></section>"
            "  <section id=\"notes_root\"><section><section id=\"n_deep\"><title><p>Глубокая</p></title><p>Текст</p></section></section></section>"
            "</body>"
            "<binary id=\"cov.png\" content-type=\"image/png\">"
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
            "</binary>"
            "<binary id=\"cov.png\" content-type=\"image/png\">"
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
            "</binary>"
            "<binary id=\"pic.webp\" content-type=\"image/webp\">"
            "UklGRh4AAABXRUJQVlA4TBEAAAAvAAAAAAfQ//73v/+BiOh/AAA="
            "</binary>"
            "</FictionBook>";

        const auto doc = litrealm::convert::parse_fb2(str_as_bytes(fb2_xml));
        tests::expect(doc.has_value(), "parse review2 fixture");
        if (doc)
        {
            tests::expect(doc->meta.title == "ABCD", "overflowing numeric entities stripped without NUL truncation");
            tests::expect(doc->meta.id == "urn:uuid:abc def", "document-info id whitespace collapsed");
            tests::expect(doc->binaries.size() == 2, "duplicate binary skipped without storing twice");
            tests::expect(doc->note_index.contains("notes_root") && doc->note_index.contains("n_deep"),
                          "nested ID'd notes inside un-ID'd wrapper sections indexed");

            for (const auto variant : {litrealm::convert::epub_variant::epub2, litrealm::convert::epub_variant::epub3})
            {
                const bool        is_v3 = variant == litrealm::convert::epub_variant::epub3;
                const std::string label = is_v3 ? "review2_epub3" : "review2_epub2";
                const auto        built = litrealm::convert::build_epub(*doc, variant);
                tests::expect(built.has_value(), std::format("build {}", label));
                if (!built) continue;

                epub_inspector insp;
                tests::expect(insp.load(*built), std::format("inspect {}", label));
                check_all_xml_and_unique_ids(insp, label);

                const auto& opf = insp.entries.at("OEBPS/content.opf");
                const auto& ncx = insp.entries.at("OEBPS/toc.ncx");
                tests::expect(opf.find("<dc:language>nl</dc:language>") != std::string::npos, "dut mapped to nl");
                tests::expect(opf.find("<dc:identifier id=\"BookId\">urn:uuid:abc def</dc:identifier>") != std::string::npos
                                  && ncx.find("content=\"urn:uuid:abc def\"") != std::string::npos,
                              "collapsed dc:identifier matches dtb:uid");

                const auto& ch1 = insp.entries.at("OEBPS/text/ch001.xhtml");
                if (!is_v3)
                {
                    tests::expect(ch1.find("<blockquote") == std::string::npos,
                                  "epub2 omits empty <blockquote> when children filtered");
                    tests::expect(ch1.find("href=\"#id_img_w\"") == std::string::npos
                                      && ch1.find("href=\"#id_img_in\"") == std::string::npos
                                      && ch1.find("href=\"#id_t_empty\"") == std::string::npos,
                                  "epub2 emits no dangling hrefs for skipped webp/empty table");
                }
                tests::expect(ch1.find("href=\"#id_ref_a\"") != std::string::npos
                                  && ch1.find("href=\"#id_bad_lnk\"") != std::string::npos
                                  && ch1.find("href=\"#id_c_empty_id\"") != std::string::npos,
                              "preserved target ids on note-ref, unresolved link, and empty cite");

                // Verify every subsection TOC navPoint points to the actual <h2> heading of that subsection.
                pugi::xml_document ncx_doc;
                pugi::xml_document ch_doc;
                tests::expect(ncx_doc.load_buffer(ncx.data(), ncx.size()).status == pugi::status_ok, "parse ncx");
                tests::expect(ch_doc.load_buffer(ch1.data(), ch1.size()).status == pugi::status_ok, "parse ch001");

                std::unordered_map<std::string, std::pair<std::string, std::string>> id_to_tag_text;
                auto collect_ids = [&](auto&& self, const pugi::xml_node node) -> void
                {
                    if (const auto id = node.attribute("id"); id && *id.value())
                    {
                        id_to_tag_text.emplace(id.value(), std::make_pair(std::string{node.name()}, std::string{node.text().as_string()}));
                    }
                    for (const auto c : node.children())
                    {
                        if (c.type() == pugi::node_element) self(self, c);
                    }
                };
                collect_ids(collect_ids, ch_doc);

                size_t matched_subs = 0;
                auto check_nav = [&](auto&& self, const pugi::xml_node np) -> void
                {
                    const std::string title = np.child("navLabel").child("text").text().as_string();
                    const std::string src   = np.child("content").attribute("src").value();
                    if (title.starts_with("Подглава "))
                    {
                        const auto hash = src.find('#');
                        tests::expect(hash != std::string::npos, std::format("{} sub TOC has fragment: {}", label, src));
                        if (hash != std::string::npos)
                        {
                            const std::string frag = src.substr(hash + 1);
                            const auto        it   = id_to_tag_text.find(frag);
                            tests::expect(it != id_to_tag_text.end() && it->second.first == "h2" && it->second.second == title,
                                          std::format("{} TOC '{}' points to <h2> (got {} '{}')", label, title,
                                                      it != id_to_tag_text.end() ? it->second.first : "<missing>",
                                                      it != id_to_tag_text.end() ? it->second.second : ""));
                            ++matched_subs;
                        }
                    }
                    for (const auto child_np : np.children("navPoint"))
                    {
                        self(self, child_np);
                    }
                };
                for (const auto root_np : ncx_doc.child("ncx").child("navMap").children("navPoint"))
                {
                    check_nav(check_nav, root_np);
                }
                tests::expect(matched_subs == 3, std::format("{} verified all 3 colliding subsection TOC anchors", label));
            }
        }

        // 2. Strict calendar & boundary date normalization (#4) + whitespace/control-only fallback title (#12).
        struct date_case
        {
            std::string_view input;
            std::string_view expected; // Empty means <dc:date> must be omitted.
        };
        const std::array<date_case, 6> date_cases{{
            {"2021-02-30", "2021"},
            {"2020-04-31", "2020"},
            {"2020-02-29", "2020-02-29"},
            {"1972-03-1975", "1972"},
            {"1972-1234", "1972"},
            {"12345", ""},
        }};
        for (const auto& dc : date_cases)
        {
            const std::string xml = std::format(
                "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                "<FictionBook><description><title-info><date>{}</date></title-info></description></FictionBook>",
                dc.input);
            litrealm::convert::fb2_fallback_metadata fb;
            fb.title = std::string{"\x07 \t\n "};
            const auto d = litrealm::convert::parse_fb2(str_as_bytes(xml), fb);
            tests::expect(d.has_value(), std::format("parse date case '{}'", dc.input));
            if (!d) continue;
            const auto e = litrealm::convert::build_epub(*d, litrealm::convert::epub_variant::epub3);
            tests::expect(e.has_value(), std::format("build epub3 date case '{}'", dc.input));
            if (!e) continue;
            epub_inspector insp;
            tests::expect(insp.load(*e), "inspect date epub3");
            const auto& opf = insp.entries.at("OEBPS/content.opf");
            tests::expect(opf.find("<dc:title>Untitled</dc:title>") != std::string::npos,
                          "whitespace/control-only fallback title becomes Untitled");
            if (dc.expected.empty())
            {
                tests::expect(opf.find("<dc:date>") == std::string::npos,
                              std::format("date '{}' omitted from OPF", dc.input));
            }
            else
            {
                const std::string needle = std::format("<dc:date>{}</dc:date>", dc.expected);
                tests::expect(opf.find(needle) != std::string::npos,
                              std::format("date '{}' normalized to '{}'", dc.input, dc.expected));
            }
        }

        // 3. __MACOSX/ and ._* AppleDouble entries skipped in .fb2.zip (#8).
        {
            litrealm::convert::zip_writer zw;
            tests::expect(zw.begin().has_value(), "macosx zw begin");
            tests::expect(zw.add_deflated("__MACOSX/._book.fb2", "garbage non-xml").has_value(), "add __MACOSX entry");
            tests::expect(zw.add_deflated("._book.fb2", "more garbage").has_value(), "add ._ AppleDouble entry");
            tests::expect(zw.add_deflated("book.fb2",
                                          "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                          "<FictionBook><description><title-info><book-title>Реальная книга</book-title></title-info></description></FictionBook>")
                              .has_value(),
                          "add real book.fb2");
            const auto zipped = zw.finish();
            tests::expect(zipped.has_value(), "macosx zw finish");
            if (zipped)
            {
                const auto parsed = litrealm::convert::parse_fb2(*zipped);
                tests::expect(parsed.has_value() && parsed->meta.title == "Реальная книга",
                              "__MACOSX and ._ AppleDouble entries skipped");
            }
        }

        // 4. Deeply nested inline XML inside <book-title> does not overflow stack in collect_text_all (#9).
        {
            std::string deep = "<?xml version=\"1.0\" encoding=\"utf-8\"?><FictionBook><description><title-info><book-title>";
            for (int i = 0; i < 200; ++i) deep.append("<emphasis>");
            deep.append("Глубокий");
            for (int i = 0; i < 200; ++i) deep.append("</emphasis>");
            deep.append("</book-title></title-info></description></FictionBook>");
            const auto parsed = litrealm::convert::parse_fb2(str_as_bytes(deep));
            tests::expect(parsed.has_value(), "deeply nested book-title parsed safely");
        }

        // 5. Markdown poem line escaping, trailing backslash URL, and 4-digit year note link (#10).
        {
            const std::string md_xml =
                "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\">"
                "<description><title-info><book-title>MD Edge</book-title></title-info></description>"
                "<body><section>"
                "  <poem><stanza><v>- строка с дефисом</v><v>===</v></stanza></poem>"
                "  <p><a l:href=\"https://example.com/path\\\">слэш</a> и год <a l:href=\"#n1\" type=\"note\">1984</a>.</p>"
                "</section></body>"
                "<body name=\"notes\"><section id=\"n1\"><p>Оруэлл</p></section></body>"
                "</FictionBook>";
            const auto parsed = litrealm::convert::parse_fb2(str_as_bytes(md_xml));
            tests::expect(parsed.has_value(), "parse md edge fixture");
            if (parsed)
            {
                const std::string md = litrealm::convert::render_markdown(*parsed);
                tests::expect(md.find("\\- строка с дефисом  \n\\===") != std::string::npos,
                              "poem verse lines escape list marker and setext underline");
                tests::expect(md.find("[слэш](<https://example.com/path\\\\>)") != std::string::npos,
                              "URL with backslash wrapped in angle brackets and escaped");
                tests::expect(md.find("год 1984[^n1].") != std::string::npos,
                              "4-digit year link text preserved before footnote ref");
            }
        }
    }};

    tests::test_adder convert_export_book_e2e{"convert.export_book_e2e", []
    {
        auto fb2_fields     = tests::make_default_fields("9101", "Тест Экспорта");
        auto fb2_zip_fields = tests::make_default_fields("9102", "Сжатый ФБ2");
        fb2_zip_fields[5]   = "f2.fb2";
        fb2_zip_fields[9]   = "zip";

        const auto inpx_path = tests::write_temp_inpx("convert_e2e.inpx",
        {
            {"a.inp",
             tests::make_inp_line(fb2_fields) + "\n" + tests::make_inp_line(fb2_zip_fields) + "\n"},
        });

        const std::string fb2_payload =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook><description><title-info><book-title>Заголовок FB2</book-title><lang>ru</lang></title-info></description>"
            "<body><section><title><p>Глава 1</p></title><p>Текст книги.</p></section></body></FictionBook>";

        litrealm::convert::zip_writer inner_zw;
        tests::expect(inner_zw.begin().has_value(), "inner fb2.zip begin");
        tests::expect(inner_zw.add_deflated("inner.fb2", fb2_payload).has_value(), "inner fb2.zip add");
        const auto inner_zip_bytes = inner_zw.finish();
        tests::expect(inner_zip_bytes.has_value(), "inner fb2.zip finish");

        const auto zip_path = inpx_path.parent_path() / "a.zip";
        if (inner_zip_bytes)
        {
            const std::string inner_zip_str{reinterpret_cast<const char*>(inner_zip_bytes->data()), inner_zip_bytes->size()};
            mzip::zip_file    zip;
            tests::expect(zip.writestr("f1.fb2", fb2_payload).has_value(), "write f1.fb2");
            tests::expect(zip.writestr("f2.fb2.zip", inner_zip_str).has_value(), "write f2.fb2.zip");
            tests::expect(zip.save(zip_path).has_value(), "save a.zip");
        }

        litrealm::inpx_loader loader;
        const auto            collection = loader.load(inpx_path);
        tests::expect(collection.has_value(), "load e2e inpx");

        const auto      out_dir = std::filesystem::temp_directory_path() / "litrealm_tests" / "convert_e2e_out";
        std::error_code ec;
        std::filesystem::remove_all(out_dir, ec);
        std::filesystem::create_directories(out_dir, ec);

        auto read_file_bytes = [](const std::filesystem::path& p) -> std::vector<std::byte>
        {
            std::ifstream in(p, std::ios::binary);
            std::string   s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            std::vector<std::byte> out(s.size());
            if (!s.empty()) std::memcpy(out.data(), s.data(), s.size());
            return out;
        };

        if (collection && inner_zip_bytes)
        {
            const auto& plain_book = collection->data.at(9101);
            const auto& zip_book   = collection->data.at(9102);

            // Plain fb2 -> txt & markdown
            const auto txt_out = litrealm::export_book(*collection, plain_book, out_dir, "{title}-{libid}", litrealm::export_format::txt);
            tests::expect(txt_out.has_value() && txt_out->filename() == litrealm::path_from_utf8("Тест Экспорта-9101.txt"),
                          "e2e fb2 -> txt");
            if (txt_out)
            {
                const auto        b = read_file_bytes(*txt_out);
                const std::string s{reinterpret_cast<const char*>(b.data()), b.size()};
                tests::expect(s.find("Заголовок FB2") != std::string::npos && s.find("Текст книги.") != std::string::npos,
                              "e2e txt content");
            }

            const auto md_out = litrealm::export_book(*collection, plain_book, out_dir, "{title}-{libid}", litrealm::export_format::markdown);
            tests::expect(md_out.has_value() && md_out->filename() == litrealm::path_from_utf8("Тест Экспорта-9101.md"),
                          "e2e fb2 -> md");
            if (md_out)
            {
                const auto        b = read_file_bytes(*md_out);
                const std::string s{reinterpret_cast<const char*>(b.data()), b.size()};
                tests::expect(s.starts_with("---\n") && s.find("# Глава 1") != std::string::npos, "e2e md content");
            }

            // .fb2.zip source -> fb2.zip passthrough (exact bytes preserved!)
            const auto passthrough_out = litrealm::export_book(*collection, zip_book, out_dir, "{title}-{libid}", litrealm::export_format::fb2_zip);
            tests::expect(passthrough_out.has_value() && passthrough_out->filename() == litrealm::path_from_utf8("Сжатый ФБ2-9102.fb2.zip"),
                          "e2e fb2.zip -> fb2.zip passthrough");
            if (passthrough_out)
            {
                tests::expect(read_file_bytes(*passthrough_out) == *inner_zip_bytes,
                              "e2e fb2.zip passthrough preserves exact bytes");
            }

            // .fb2.zip source -> epub3 & txt conversion
            const auto epub_out = litrealm::export_book(*collection, zip_book, out_dir, "{title}-{libid}", litrealm::export_format::epub3);
            tests::expect(epub_out.has_value() && epub_out->filename() == litrealm::path_from_utf8("Сжатый ФБ2-9102.epub"),
                          "e2e fb2.zip -> epub3");
            if (epub_out)
            {
                const auto     b = read_file_bytes(*epub_out);
                epub_inspector insp;
                tests::expect(insp.load(b), "e2e epub3 readable");
                check_all_xml_and_unique_ids(insp, "e2e_epub3");
            }

            const auto zip_txt_out = litrealm::export_book(*collection, zip_book, out_dir, "{title}-{libid}", litrealm::export_format::txt);
            tests::expect(zip_txt_out.has_value(), "e2e fb2.zip -> txt");
            if (zip_txt_out)
            {
                const auto        b = read_file_bytes(*zip_txt_out);
                const std::string s{reinterpret_cast<const char*>(b.data()), b.size()};
                tests::expect(s.find("Текст книги.") != std::string::npos, "e2e fb2.zip -> txt content");
            }
        }

        std::filesystem::remove_all(out_dir, ec);
        std::filesystem::remove(zip_path, ec);
        std::filesystem::remove(inpx_path, ec);
    }};
}
