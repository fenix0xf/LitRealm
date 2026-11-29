#include "pch.hpp"

#include "test_framework.hpp"

#include "ui/CoverService.hpp"
#include "ui/SearchService.hpp"

#include <wx/init.h>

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

        service.search(collection, "проверка", {}, 0);
        const auto after_search = service.generation();

        tests::expect(after_search != initial, "a new search moves the generation");

        service.cancel();
        const auto after_cancel = service.generation();

        tests::expect(after_cancel != after_search, "cancel moves the generation");

        service.stop();

        tests::expect(service.generation() != after_cancel, "stop moves the generation");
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
}
