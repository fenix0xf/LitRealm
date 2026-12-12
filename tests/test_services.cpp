#include "pch.hpp"

#include "test_framework.hpp"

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
}
