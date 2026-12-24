#include "pch.hpp"

#include "test_framework.hpp"
#include "test_support.hpp"

#include "books_export.hpp"
#include "inpx/inpx_loader.hpp"
#include "ui/CoverService.hpp"
#include "ui/ExportService.hpp"
#include "ui/SearchService.hpp"

#include <wx/init.h>

#include <future>

namespace
{
    litrealm::book_item make_book(const uint32_t id, std::string title)
    {
        litrealm::book_item book;

        book.unique_id = id;
        book.title     = std::move(title);

        return book;
    }

    // The UI drops a queued result when its generation differs from the service generation, so every
    // operation that supersedes a request has to move the generation forward.
    tests::test_adder search_generations{"search.generations", []
    {
        wxInitializer initializer;
        const bool    initialized = initializer.IsOk();

        // A silent skip would hide a broken service from the test run.
        tests::expect(initialized, "wxWidgets must initialize for the service tests");

        if (!initialized)
        {
            return;
        }

        wxEvtHandler sink;

        ui::SearchService service{&sink};

        auto collection = std::make_shared<litrealm::book_collection>();

        tests::expect(collection->emplace(make_book(1, "Проверка поколений")).has_value(), "add book 1");

        const auto initial = service.generation();

        service.search(collection, "проверка", {});
        const auto after_search = service.generation();

        tests::expect(after_search != initial, "a new search moves the generation");

        service.cancel();
        const auto after_cancel = service.generation();

        tests::expect(after_cancel != after_search, "cancel moves the generation");

        service.stop();

        tests::expect(service.generation() != after_cancel, "stop moves the generation");
    }};

    tests::test_adder search_full_results{"search.full_results", []
    {
        wxInitializer initializer;
        tests::expect(initializer.IsOk(), "wxWidgets must initialize for the service tests");

        if (!initializer.IsOk())
        {
            return;
        }

        struct sink_type : wxEvtHandler
        {
            std::promise<std::shared_ptr<ui::search_result>> result;

            void QueueEvent(wxEvent* event) override
            {
                const std::unique_ptr<wxEvent> owned{event};
                result.set_value(static_cast<wxThreadEvent&>(*owned).GetPayload<std::shared_ptr<ui::search_result>>());
            }
        } sink;

        auto collection = std::make_shared<litrealm::book_collection>();
        constexpr uint32_t count = 2501;

        for (uint32_t id = count; id > 0; --id)
        {
            const bool added = collection->emplace(make_book(id, "Search needle")).has_value();
            tests::expect(added, "add a matching book");

            if (!added)
            {
                return;
            }
        }

        ui::SearchService service{&sink};
        auto future = sink.result.get_future();
        service.search(collection, "needle", {});

        const bool ready = future.wait_for(std::chrono::seconds{5}) == std::future_status::ready;
        tests::expect(ready, "the search worker must deliver a result");

        if (ready)
        {
            const auto result = future.get();
            tests::expect(result->error.empty(), "the search succeeds");
            tests::expect(result->generation == service.generation(), "the result is for the current request");
            tests::expect(std::ranges::equal(result->books, std::views::iota(uint32_t{1}, count + 1), {},
                                             &litrealm::book_item::unique_id),
                          "all matching book IDs are present in tie-break order beyond the old limit");
        }
    }};

    tests::test_adder cover_generations{"cover.generations", []
    {
        wxInitializer initializer;
        const bool    initialized = initializer.IsOk();

        // A silent skip would hide a broken service from the test run.
        tests::expect(initialized, "wxWidgets must initialize for the service tests");

        if (!initialized)
        {
            return;
        }

        wxEvtHandler sink;

        ui::CoverService service{&sink};

        auto collection = std::make_shared<litrealm::book_collection>();

        tests::expect(collection->emplace(make_book(2, "Обложка")).has_value(), "add book 2");

        const auto* book    = &collection->data.begin()->second;
        const auto  initial = service.generation();

        service.request(collection, *book);
        const auto after_request = service.generation();

        tests::expect(after_request != initial, "a new request moves the generation");

        service.cancel();
        const auto after_cancel = service.generation();

        tests::expect(after_cancel != after_request, "cancel moves the generation");

        service.stop();

        tests::expect(service.generation() != after_cancel, "stop moves the generation");
    }};

    tests::test_adder export_service_prune{"export.service_prune", []
    {
        std::error_code ec;
        const auto      dir = std::filesystem::temp_directory_path() / "litrealm_tests" / "prune_open";

        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);

        for (int i = 0; i < 5; ++i)
        {
            std::ofstream out{dir / std::format("file_{}.fb2", i), std::ios::binary};
            out << std::string(100, 'x');
        }

        ui::ExportService::prune_open_dir(dir, 2, 1024 * 1024);

        size_t remaining = 0;
        for (const auto& entry : std::filesystem::directory_iterator{dir, ec})
        {
            if (entry.is_regular_file(ec))
            {
                ++remaining;
            }
        }

        tests::expect(remaining == 2, "prune_open_dir trims files down to max_files");

        std::filesystem::remove_all(dir, ec);
    }};

    tests::test_adder export_service_skip_existing{"export.service_skip_existing", []
    {
        wxInitializer initializer;
        tests::expect(initializer.IsOk(), "wxWidgets must initialize for export service test");
        if (!initializer.IsOk())
        {
            return;
        }

        const auto inpx_path = tests::write_temp_inpx("export_skip_existing.inpx",
        {
            {"a.inp",
             tests::make_inp_line(tests::make_default_fields("7001", "New Book")) + "\n"
                 + tests::make_inp_line(tests::make_default_fields("7002", "Existing Book")) + "\n"
                 + tests::make_inp_line(tests::make_default_fields("7003", "Dir Conflict")) + "\n"},
        });

        const auto zip_path = inpx_path.parent_path() / "a.zip";
        {
            mzip::zip_file zip;
            tests::expect(zip.writestr("f1.fb2", "<FictionBook>fresh</FictionBook>").has_value(), "write f1.fb2");
            tests::expect(zip.save(zip_path).has_value(), "save a.zip");
        }

        litrealm::inpx_loader loader;
        auto                  loaded = loader.load(inpx_path);
        tests::expect(loaded.has_value(), "load inpx must succeed");

        std::error_code ec;
        const auto      out_dir = std::filesystem::temp_directory_path() / "litrealm_tests" / "export_skip_existing_out";
        std::filesystem::remove_all(out_dir, ec);
        std::filesystem::create_directories(out_dir, ec);

        if (loaded)
        {
            auto collection = std::make_shared<litrealm::book_collection>(std::move(*loaded));
            const auto& b1  = collection->data.at(7001);
            const auto& b2  = collection->data.at(7002);
            const auto& b3  = collection->data.at(7003);

            const auto existing_name = litrealm::make_export_filename(b2);
            const auto dir_name      = litrealm::make_export_filename(b3);
            tests::expect(existing_name.has_value() && dir_name.has_value(), "filenames generated");

            const auto existing_path = out_dir / litrealm::path_from_utf8(*existing_name);
            {
                std::ofstream out{existing_path, std::ios::binary};
                out << "keep-existing";
            }

            std::filesystem::create_directories(out_dir / litrealm::path_from_utf8(*dir_name), ec);

            struct sink_type : wxEvtHandler
            {
                std::promise<std::shared_ptr<ui::export_result>> result;

                void QueueEvent(wxEvent* event) override
                {
                    const std::unique_ptr<wxEvent> owned{event};
                    if (owned->GetEventType() == EVT_EXPORT_DONE)
                    {
                        result.set_value(
                            static_cast<wxThreadEvent&>(*owned).GetPayload<std::shared_ptr<ui::export_result>>());
                    }
                }
            } sink;

            std::shared_ptr<ui::export_result> done_result;
            {
                ui::ExportService service{&sink};
                auto              future = sink.result.get_future();
                service.export_books(collection, {&b1, &b2, &b3}, out_dir, std::string{litrealm::default_filename_template});

                const bool ready = future.wait_for(std::chrono::seconds{10}) == std::future_status::ready;
                tests::expect(ready, "EVT_EXPORT_DONE received");
                if (ready)
                {
                    done_result = future.get();
                }
            }

            if (done_result)
            {
                tests::expect(done_result->succeeded == 1, "one new book saved");
                tests::expect(done_result->skipped == 1, "one existing book skipped");
                tests::expect(done_result->failed == 1, "directory collision reported as failure");
                tests::expect(done_result->saved_files.size() == 1, "saved_files recorded");
                tests::expect(done_result->skipped_files.size() == 1 && done_result->skipped_files[0] == existing_path,
                              "skipped_files recorded");
            }

            std::ifstream in{existing_path, std::ios::binary};
            std::string   kept{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
            tests::expect(kept == "keep-existing", "existing file content was not overwritten");
        }

        std::filesystem::remove_all(out_dir, ec);
        std::filesystem::remove(zip_path, ec);
        std::filesystem::remove(inpx_path, ec);
    }};

    tests::test_adder export_service_parallel_formats{"export.service_parallel_formats", []
    {
        wxInitializer initializer;
        tests::expect(initializer.IsOk(), "wxWidgets must initialize for the service tests");
        if (!initializer.IsOk())
        {
            return;
        }

        // Build a synthetic library containing:
        // - 4 FB2 books sharing one ZIP archive (2 of them share the same title for duplicate-target test),
        // - 1 native EPUB book (passthrough for epub3),
        // - 1 PDF book (unsupported for epub3).
        auto f1 = tests::make_default_fields("7101", "Alpha");
        f1[5]   = "b1";
        auto f2 = tests::make_default_fields("7102", "Beta");
        f2[5]   = "b2";
        auto f3 = tests::make_default_fields("7103", "Gamma");
        f3[5]   = "b3";
        auto f4 = tests::make_default_fields("7104", "Alpha"); // duplicate title with 7101!
        f4[5]   = "b4";
        auto f5 = tests::make_default_fields("7105", "NativeEpub");
        f5[5]   = "b5";
        f5[9]   = "epub";
        auto f6 = tests::make_default_fields("7106", "DocPdf");
        f6[5]   = "b6";
        f6[9]   = "pdf";

        const auto inpx_path = tests::write_temp_inpx("export_parallel_formats.inpx",
        {
            {"a.inp",
             tests::make_inp_line(f1) + "\n" + tests::make_inp_line(f3) + "\n" + tests::make_inp_line(f4) + "\n"
                 + tests::make_inp_line(f6) + "\n"},
            {"b.inp", tests::make_inp_line(f2) + "\n" + tests::make_inp_line(f5) + "\n"},
        });

        const std::string fb2_body =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook><description><title-info><book-title>Тест</book-title><lang>ru</lang></title-info></description>"
            "<body><section><title><p>Глава</p></title><p>Первое предложение. Второе предложение!</p></section></body></FictionBook>";

        const auto zip_path_a = inpx_path.parent_path() / "a.zip";
        const auto zip_path_b = inpx_path.parent_path() / "b.zip";
        {
            mzip::zip_file zip_a;
            tests::expect(zip_a.writestr("b1.fb2", fb2_body).has_value(), "write b1");
            tests::expect(zip_a.writestr("b3.fb2", fb2_body).has_value(), "write b3");
            tests::expect(zip_a.writestr("b4.fb2", fb2_body).has_value(), "write b4");
            tests::expect(zip_a.writestr("b6.pdf", "%PDF-1.4").has_value(), "write b6.pdf");
            tests::expect(zip_a.save(zip_path_a).has_value(), "save a.zip");

            mzip::zip_file zip_b;
            tests::expect(zip_b.writestr("b2.fb2", fb2_body).has_value(), "write b2");
            tests::expect(zip_b.writestr("b5.epub", "RAW_EPUB_BYTES").has_value(), "write b5.epub");
            tests::expect(zip_b.save(zip_path_b).has_value(), "save b.zip");
        }

        litrealm::inpx_loader loader;
        auto                  loaded = loader.load(inpx_path);
        tests::expect(loaded.has_value(), "load inpx");

        const auto      out_dir  = std::filesystem::temp_directory_path() / "litrealm_tests" / "export_parallel_out";
        const auto      open_dir = std::filesystem::temp_directory_path() / "litrealm_tests" / "export_parallel_open";
        std::error_code ec;
        std::filesystem::remove_all(out_dir, ec);
        std::filesystem::remove_all(open_dir, ec);
        std::filesystem::create_directories(out_dir, ec);

        if (loaded)
        {
            auto collection = std::make_shared<litrealm::book_collection>(std::move(*loaded));
            const auto& b1  = collection->data.at(7101);
            const auto& b2  = collection->data.at(7102);
            const auto& b3  = collection->data.at(7103);
            const auto& b4  = collection->data.at(7104);
            const auto& b5  = collection->data.at(7105);
            const auto& b6  = collection->data.at(7106);

            // Pre-create Gamma.epub to test skip-existing on disk in a parallel batch.
            {
                std::ofstream pre{out_dir / "Gamma.epub", std::ios::binary};
                pre << "keep-existing-epub";
            }

            struct sink_type : wxEvtHandler
            {
                std::mutex                                       mtx;
                std::vector<size_t>                              progress_done;
                std::promise<std::shared_ptr<ui::export_result>> result;

                void QueueEvent(wxEvent* event) override
                {
                    const std::unique_ptr<wxEvent> owned{event};
                    if (owned->GetEventType() == EVT_EXPORT_PROGRESS)
                    {
                        const auto p = static_cast<wxThreadEvent&>(*owned).GetPayload<std::shared_ptr<ui::export_progress>>();
                        std::lock_guard lock{mtx};
                        progress_done.push_back(p->done);
                    }
                    else if (owned->GetEventType() == EVT_EXPORT_DONE)
                    {
                        result.set_value(
                            static_cast<wxThreadEvent&>(*owned).GetPayload<std::shared_ptr<ui::export_result>>());
                    }
                }
            };

            // 1. Parallel mixed batch with "{title}" (triggers duplicate "Alpha.epub", existing "Gamma.epub",
            //    native EPUB passthrough "NativeEpub.epub", and unsupported PDF error).
            {
                sink_type sink;
                ui::ExportService service{&sink};
                auto              future = sink.result.get_future();
                service.export_books(collection, {&b1, &b2, &b3, &b4, &b5, &b6}, out_dir, "{title}", litrealm::export_format::epub3);

                const bool ready = future.wait_for(std::chrono::seconds{10}) == std::future_status::ready;
                tests::expect(ready, "parallel epub3 batch finished");
                if (ready)
                {
                    const auto res = future.get();
                    tests::expect(res->succeeded == 3, "b1 (Alpha), b2 (Beta), b5 (NativeEpub passthrough) saved");
                    tests::expect(res->skipped == 2, "b3 (existing Gamma.epub) and b4 (duplicate Alpha.epub) skipped");
                    tests::expect(res->failed == 1 && !res->first_error.empty(), "b6 (pdf -> epub3) failed with error");
                    tests::expect(res->saved_files.size() == 3 && res->saved_files[0].filename() == "Alpha.epub"
                                      && res->saved_files[1].filename() == "Beta.epub"
                                      && res->saved_files[2].filename() == "NativeEpub.epub",
                                  "saved_files merged in deterministic input order across multiple archives");
                    tests::expect(res->skipped_files.size() == 2 && res->skipped_files[0].filename() == "Gamma.epub"
                                      && res->skipped_files[1].filename() == "Alpha.epub",
                                  "skipped_files merged in deterministic input order");

                    // Verify native EPUB passthrough preserved raw bytes untouched.
                    std::ifstream in_epub{out_dir / "NativeEpub.epub", std::ios::binary};
                    std::string   raw_epub{std::istreambuf_iterator<char>{in_epub}, std::istreambuf_iterator<char>{}};
                    tests::expect(raw_epub == "RAW_EPUB_BYTES", "native epub passed through verbatim");

                    // Verify monotonic progress ordering.
                    std::lock_guard lock{sink.mtx};
                    tests::expect(!sink.progress_done.empty(), "progress events received");
                    for (size_t i = 1; i < sink.progress_done.size(); ++i)
                    {
                        tests::expect(sink.progress_done[i] >= sink.progress_done[i - 1], "progress is strictly non-decreasing");
                    }
                    tests::expect(!sink.progress_done.empty() && sink.progress_done.back() == 6, "final progress reaches total");
                }
            }

            // 2. Parallel KEPUB 3 batch.
            {
                sink_type sink;
                ui::ExportService service{&sink};
                auto              future = sink.result.get_future();
                service.export_books(collection, {&b1, &b2}, out_dir, "{title}-{libid}", litrealm::export_format::kepub3);

                const bool ready = future.wait_for(std::chrono::seconds{10}) == std::future_status::ready;
                tests::expect(ready, "parallel kepub3 batch finished");
                if (ready)
                {
                    const auto res = future.get();
                    tests::expect(res->succeeded == 2 && res->failed == 0, "both kepub3 books exported");
                    tests::expect(std::filesystem::is_regular_file(out_dir / "Alpha-7101.kepub.epub", ec), "Alpha kepub3 exists");
                    tests::expect(std::filesystem::is_regular_file(out_dir / "Beta-7102.kepub.epub", ec), "Beta kepub3 exists");
                }
            }

            // 3. open_book always exports original format (.fb2), never converted.
            {
                sink_type sink;
                ui::ExportService service{&sink};
                auto              future = sink.result.get_future();
                service.open_book(collection, b1, open_dir);

                const bool ready = future.wait_for(std::chrono::seconds{10}) == std::future_status::ready;
                tests::expect(ready, "open_book finished");
                if (ready)
                {
                    const auto res = future.get();
                    tests::expect(res->open_in_reader && res->succeeded == 1, "open_book succeeded");
                    tests::expect(res->last_path.extension() == ".fb2", "open_book keeps original .fb2 extension");
                }
            }

            // 4. Mid-batch stop() returns cleanly without deadlock.
            {
                wxEvtHandler      discard_sink;
                ui::ExportService service{&discard_sink};
                service.export_books(collection, {&b1, &b2, &b3, &b4}, out_dir, "{title}-{libid}", litrealm::export_format::epub2);
                service.stop();
                tests::expect(true, "stop() completed cleanly");
            }
        }

        std::filesystem::remove_all(out_dir, ec);
        std::filesystem::remove_all(open_dir, ec);
        std::filesystem::remove(zip_path_a, ec);
        std::filesystem::remove(zip_path_b, ec);
        std::filesystem::remove(inpx_path, ec);
    }};

    tests::test_adder cover_try_get_cached{"cover.try_get_cached", []
    {
        wxInitializer initializer;
        tests::expect(initializer.IsOk(), "wxWidgets must initialize for cover.try_get_cached");
        if (!initializer.IsOk())
        {
            return;
        }

        auto fields = tests::make_default_fields("7201", "Cached Cover Book");
        const auto inpx_path = tests::write_temp_inpx("cover_cached.inpx",
        {
            {"a.inp", tests::make_inp_line(fields) + "\n"},
        });

        const std::string fb2 =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\">"
            "<description><title-info>"
            "  <book-title>Cached</book-title>"
            "  <annotation><p>Кешированная аннотация.</p></annotation>"
            "  <coverpage><image l:href=\"#c.png\"/></coverpage>"
            "</title-info></description>"
            "<binary id=\"c.png\" content-type=\"image/png\">"
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
            "</binary></FictionBook>";

        const auto zip_path = inpx_path.parent_path() / "a.zip";
        {
            mzip::zip_file zip;
            tests::expect(zip.writestr("f1.fb2", fb2).has_value(), "write f1.fb2");
            tests::expect(zip.save(zip_path).has_value(), "save a.zip");
        }

        litrealm::inpx_loader loader;
        auto                  loaded = loader.load(inpx_path);
        tests::expect(loaded.has_value(), "load cover_cached.inpx");

        if (loaded)
        {
            auto collection = std::make_shared<litrealm::book_collection>(std::move(*loaded));
            const auto& book = collection->data.at(7201);

            struct cover_sink : wxEvtHandler
            {
                std::promise<std::shared_ptr<ui::cover_result>> prom;

                void QueueEvent(wxEvent* event) override
                {
                    const std::unique_ptr<wxEvent> owned{event};
                    if (owned->GetEventType() == EVT_COVER_READY)
                    {
                        prom.set_value(
                            static_cast<wxThreadEvent&>(*owned).GetPayload<std::shared_ptr<ui::cover_result>>());
                    }
                }
            };

            cover_sink       sink;
            ui::CoverService service{&sink};
            tests::expect(!service.try_get_cached(book.unique_id).has_value(), "cold cache misses");

            auto fut = sink.prom.get_future();
            service.request(collection, book);
            const bool ready = fut.wait_for(std::chrono::seconds{5}) == std::future_status::ready;
            tests::expect(ready, "cover request completed");

            if (ready)
            {
                (void)fut.get();
                const auto hit = service.try_get_cached(book.unique_id);
                tests::expect(hit.has_value(), "warm cache hits synchronously");
                if (hit)
                {
                    tests::expect(!hit->bytes.empty(), "cached cover bytes returned");
                    tests::expect(hit->annotation_html.find("Кешированная аннотация") != std::string::npos,
                                  "cached annotation returned");
                }
                service.clear_cache();
                tests::expect(!service.try_get_cached(book.unique_id).has_value(), "clear_cache evicts entry");
            }
        }

        std::error_code ec;
        std::filesystem::remove(zip_path, ec);
        std::filesystem::remove(inpx_path, ec);
    }};

    tests::test_adder cover_builtin_image_handlers{"cover.builtin_image_handlers", []
    {
        wxInitializer initializer;
        tests::expect(initializer.IsOk(), "wxWidgets must initialize for image codec tests");
        if (!initializer.IsOk())
        {
            return;
        }

        wxInitAllImageHandlers();

        struct codec_case
        {
            wxBitmapType type;
            const char*  name;
            bool         lossless;
        };

        const std::array<codec_case, 4> codecs{{
            {wxBITMAP_TYPE_PNG, "PNG", true},
            {wxBITMAP_TYPE_JPEG, "JPEG", false},
            {wxBITMAP_TYPE_TIFF, "TIFF", true},
            {wxBITMAP_TYPE_WEBP, "WebP", false},
        }};

        wxImage source{4, 4, true};
        source.SetRGB(0, 0, 200, 100, 50);

        for (const auto& [type, name, lossless] : codecs)
        {
            tests::expect(wxImage::FindHandler(type) != nullptr, std::format("{} handler must be registered", name));

            wxMemoryOutputStream out;
            const bool           saved = source.SaveFile(out, type);
            tests::expect(saved && out.GetLength() > 0, std::format("{} encode must succeed", name));

            if (saved && out.GetLength() > 0)
            {
                const auto*         buf = out.GetOutputStreamBuffer();
                wxMemoryInputStream in{buf->GetBufferStart(), buf->GetBufferSize()};
                wxImage             decoded;
                const bool          loaded = decoded.LoadFile(in, wxBITMAP_TYPE_ANY);
                tests::expect(loaded && decoded.IsOk() && decoded.GetWidth() == 4 && decoded.GetHeight() == 4,
                              std::format("{} auto-detected decode roundtrip must succeed", name));

                if (lossless && loaded && decoded.IsOk())
                {
                    tests::expect(decoded.GetRed(0, 0) == 200 && decoded.GetGreen(0, 0) == 100 &&
                                      decoded.GetBlue(0, 0) == 50,
                                  std::format("{} lossless pixel must roundtrip exactly", name));
                }
            }
        }
    }};

    tests::test_adder export_policies_and_open_format{"export.conflict_policies_and_open_format", []
    {
        wxInitializer initializer;
        tests::expect(initializer.IsOk(), "wxWidgets must initialize");

        auto f1 = tests::make_default_fields("6101", "ConflictBook");
        auto f2 = tests::make_default_fields("6102", "ConflictBook");
        auto f3 = tests::make_default_fields("6103", "PdfBook");
        f3[9]   = "pdf";

        const auto inpx_path = tests::write_temp_inpx("export_policies.inpx",
        {
            {"a.inp", tests::make_inp_line(f1) + "\n" + tests::make_inp_line(f2) + "\n" + tests::make_inp_line(f3) + "\n"},
        });

        const std::string fb2_xml =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\">"
            "<description><title-info><book-title>ConflictBook</book-title><lang>ru</lang></title-info></description>"
            "<body><section><p>Hello world</p></section></body></FictionBook>";

        const auto zip_path = inpx_path.parent_path() / "a.zip";
        {
            mzip::zip_file arc;
            (void)arc.writestr("f1.fb2", fb2_xml);
            (void)arc.writestr("f1.pdf", "%PDF-1.4\n");
            (void)arc.save(zip_path);
        }

        litrealm::inpx_loader loader;
        auto                  loaded = loader.load(inpx_path);
        tests::expect(loaded.has_value(), "load succeeded");

        if (loaded)
        {
            auto       col     = std::make_shared<litrealm::book_collection>(std::move(*loaded));
            const auto out_dir = std::filesystem::temp_directory_path() / "litrealm_tests" / "svc_policies";
            std::error_code ec;
            std::filesystem::remove_all(out_dir, ec);
            std::filesystem::create_directories(out_dir, ec);

            struct sink_handler : wxEvtHandler
            {
                std::mutex                         mu;
                std::condition_variable            cv;
                std::shared_ptr<ui::export_result> last;
                size_t                             count{};

                void QueueEvent(wxEvent* event) override
                {
                    std::unique_ptr<wxEvent> owned{event};
                    if (owned->GetEventType() == EVT_EXPORT_DONE)
                    {
                        auto* te = static_cast<wxThreadEvent*>(owned.get());
                        {
                            std::lock_guard lk{mu};
                            last = te->GetPayload<std::shared_ptr<ui::export_result>>();
                            ++count;
                        }
                        cv.notify_all();
                    }
                }

                std::shared_ptr<ui::export_result> wait_for(size_t expected)
                {
                    std::unique_lock lk{mu};
                    cv.wait_for(lk, std::chrono::seconds{10}, [&] { return count >= expected; });
                    return count >= expected ? last : nullptr;
                }
            };

            sink_handler     sink;
            ui::ExportService svc{&sink};

            const auto& b1  = col->data.at(6101);
            const auto& b2  = col->data.at(6102);
            const auto& pdf = col->data.at(6103);

            // 1. Pre-create target file, then overwrite it.
            const auto existing = out_dir / "ConflictBook.fb2";
            {
                std::ofstream out{existing};
                out << "OLD";
            }
            svc.export_books(col, {&b1}, out_dir, "{title}", litrealm::export_format::original, false, litrealm::conflict_policy::overwrite);
            auto r1 = sink.wait_for(1);
            tests::expect(r1 && r1->succeeded == 1 && r1->skipped == 0, "overwrite replaces existing file");
            {
                std::ifstream in{existing};
                std::string   content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                tests::expect(content.find("<FictionBook") != std::string::npos, "overwritten file has new content");
            }

            // 2. Auto-rename handles both existing on disk and same-batch collision on compound .fb2.zip.
            svc.export_books(col, {&b1, &b2}, out_dir, "{title}", litrealm::export_format::fb2_zip, false, litrealm::conflict_policy::auto_rename);
            auto r2 = sink.wait_for(2);
            tests::expect(r2 && r2->succeeded == 2 && r2->skipped == 0, "auto_rename saves both colliding books");
            tests::expect(std::filesystem::exists(out_dir / "ConflictBook.fb2.zip"), "first .fb2.zip created");
            tests::expect(std::filesystem::exists(out_dir / "ConflictBook (2).fb2.zip"), "second .fb2.zip auto-renamed before compound ext");

            // 3. open_book converts FB2 to EPUB 3 and falls back to Original for PDF.
            const auto open_dir = out_dir / "open";
            svc.open_book(col, b1, open_dir, litrealm::export_format::epub3);
            auto r3 = sink.wait_for(3);
            tests::expect(r3 && r3->open_in_reader && r3->succeeded == 1 && r3->last_path.extension() == ".epub",
                          "open_book converts FB2 to EPUB 3");

            svc.open_book(col, pdf, open_dir, litrealm::export_format::epub3);
            auto r4 = sink.wait_for(4);
            tests::expect(r4 && r4->open_in_reader && r4->succeeded == 1 && r4->last_path.extension() == ".pdf",
                          "open_book falls back to Original for PDF");

            // 4. cancel_current cancels queued/in-flight batch cleanly without exporting the full batch.
            std::vector<const litrealm::book_item*> many(200, &b1);
            svc.export_books(col, std::move(many), out_dir, "{title}-{libid}", litrealm::export_format::epub3, false, litrealm::conflict_policy::auto_rename);
            svc.cancel_current();
            auto r5 = sink.wait_for(5);
            tests::expect(r5 != nullptr && r5->cancelled && r5->succeeded < 200,
                          "cancelled batch emits EVT_EXPORT_DONE with cancelled=true and stops early");

            svc.stop();
            std::filesystem::remove_all(out_dir, ec);
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};
}
