#include "pch.hpp"

#include "ui/BookSort.hpp"

namespace ui
{
    namespace
    {
        // The key is normalized, so case, accents and "ё" do not split the order: without it the list
        // sorts by raw UTF-8 bytes and puts "Ёлкин" before "Абрамов".
        // Normalization keeps the newline, and INPX fields cannot contain one, so the fields never
        // run together and compare in order.
        std::string make_sort_key(const litrealm::book_item& book)
        {
            std::string text;

            if (!book.authors.empty())
            {
                const auto& author = book.authors.front();

                text += author.last_name;
                text += '\n';
                text += author.first_name;
                text += '\n';
                text += author.middle_name;
            }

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

        // Normalizing every book is the expensive half, so spread it over the hardware threads.
        const size_t      thread_count = std::max<size_t>(1, std::min(books.size(), static_cast<size_t>(std::thread::hardware_concurrency())));
        tf::Executor      executor{thread_count};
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
