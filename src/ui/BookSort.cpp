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

            std::string text;

            text += author ? author->last_name : std::string{};
            text += '\n';
            text += author ? author->first_name : std::string{};
            text += '\n';
            text += author ? author->middle_name : std::string{};
            text += '\n';
            text += book.title;

            return litrealm::book_index::normalize(text);
        }

        struct sort_entry
        {
            std::string                key;
            const litrealm::book_item* book{};
        };
    }

    void sort_books(std::vector<const litrealm::book_item*>& books)
    {
        if (books.empty())
        {
            return;
        }

        std::vector<sort_entry> entries(books.size());

        // One executor for the process: sort_books runs for every debounced search, and creating the
        // worker threads again on each call costs more than the small sorts they run.
        static tf::Executor executor{std::max<size_t>(1, static_cast<size_t>(std::thread::hardware_concurrency()))};
        tf::Taskflow      taskflow;

        taskflow.for_each_index(size_t{0}, books.size(), size_t{1}, [&books, &entries](const size_t index)
        {
            entries[index] = sort_entry{make_sort_key(*books[index]), books[index]};
        });

        executor.run(taskflow).get();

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

    std::vector<const litrealm::book_item*> make_sorted_catalog(const litrealm::book_collection& collection)
    {
        std::vector<const litrealm::book_item*> catalog;
        catalog.reserve(collection.data.size());

        for (const auto& entry : collection.data)
        {
            catalog.push_back(&entry.second);
        }

        sort_books(catalog);
        return catalog;
    }
}
