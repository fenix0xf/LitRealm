#include "pch.hpp"

#include "ui/BookSort.hpp"

namespace ui
{
    namespace
    {
        // The key is normalized, so case, accents, "ё" and "й" fold the same way as in search results:
        // without it the list sorts by raw UTF-8 bytes and puts "Ёлкин" before "Абрамов".
        // Normalization keeps the newline, and INPX fields cannot contain one, so the fields never
        // run together and compare in order. The three name fields always take their place, so a book
        // without authors compares by title like a book with empty names.
        std::string make_sort_key(const litrealm::book_item& book)
        {
            const litrealm::book_author* author = book.authors.empty() ? nullptr : &book.authors.front();

            const std::string_view last   = author ? std::string_view{author->last_name} : std::string_view{};
            const std::string_view first  = author ? std::string_view{author->first_name} : std::string_view{};
            const std::string_view middle = author ? std::string_view{author->middle_name} : std::string_view{};

            std::string text;
            text.reserve(last.size() + first.size() + middle.size() + book.title.size() + 3);

            text.append(last);
            text.push_back('\n');
            text.append(first);
            text.push_back('\n');
            text.append(middle);
            text.push_back('\n');
            text.append(book.title);

            return litrealm::book_index::normalize(text);
        }

        struct sort_entry
        {
            std::string                key;
            const litrealm::book_item* book{};
        };
    }

    void sort_books(std::vector<const litrealm::book_item*>& books, const std::atomic<bool>* cancel)
    {
        if (books.empty() || (cancel && cancel->load(std::memory_order_relaxed)))
        {
            return;
        }

        std::vector<sort_entry> entries(books.size());

        constexpr size_t parallel_threshold = 1000;

        if (books.size() < parallel_threshold)
        {
            for (size_t index = 0; index < books.size(); ++index)
            {
                if (((index & 0xFFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
                {
                    return;
                }

                entries[index] = sort_entry{make_sort_key(*books[index]), books[index]};
            }
        }
        else
        {
            // One executor for the process: sort_books runs for every debounced search, and creating the
            // worker threads again on each call costs more than the small sorts they run.
            static tf::Executor executor{std::max<size_t>(1, static_cast<size_t>(std::thread::hardware_concurrency()))};
            tf::Taskflow        taskflow;

            taskflow.for_each_index(size_t{0}, books.size(), size_t{1}, [&books, &entries, cancel](const size_t index)
            {
                if (cancel && cancel->load(std::memory_order_relaxed))
                {
                    return;
                }

                entries[index] = sort_entry{make_sort_key(*books[index]), books[index]};
            });

            executor.run(taskflow).get();
        }

        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return;
        }

        std::ranges::sort(entries, [](const sort_entry& lhs, const sort_entry& rhs)
        {
            if (lhs.key != rhs.key)
            {
                return lhs.key < rhs.key;
            }

            return lhs.book->unique_id < rhs.book->unique_id;
        });

        for (size_t i = 0; i < entries.size(); ++i)
        {
            books[i] = entries[i].book;
        }
    }

    std::vector<const litrealm::book_item*> make_sorted_catalog(const litrealm::book_collection& collection,
                                                                const std::atomic<bool>*         cancel)
    {
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return {};
        }

        std::vector<const litrealm::book_item*> catalog;
        catalog.reserve(collection.data.size());

        for (const auto& entry : collection.data)
        {
            catalog.push_back(&entry.second);
        }

        sort_books(catalog, cancel);

        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return {};
        }

        return catalog;
    }
}
