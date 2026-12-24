#include "pch.hpp"

#include "ui/BookSort.hpp"

namespace ui
{
    std::string_view sort_column_key(const sort_column column) noexcept
    {
        switch (column)
        {
        case sort_column::author: return "author";
        case sort_column::title:  return "title";
        case sort_column::series: return "series";
        case sort_column::year:   return "year";
        case sort_column::lang:   return "lang";
        case sort_column::size:   return "size";
        case sort_column::rating: return "rating";
        case sort_column::format: return "format";
        case sort_column::genre:  return "genre";
        case sort_column::date:   return "date";
        }
        return "author";
    }

    std::optional<sort_column> parse_sort_column(const std::string_view key) noexcept
    {
        if (key == "author") return sort_column::author;
        if (key == "title")  return sort_column::title;
        if (key == "series") return sort_column::series;
        if (key == "year")   return sort_column::year;
        if (key == "lang")   return sort_column::lang;
        if (key == "size")   return sort_column::size;
        if (key == "rating") return sort_column::rating;
        if (key == "format") return sort_column::format;
        if (key == "genre")  return sort_column::genre;
        if (key == "date")   return sort_column::date;
        return std::nullopt;
    }

    namespace
    {
        std::string_view strip_leading_dots(std::string_view ext) noexcept
        {
            while (!ext.empty() && ext.front() == '.')
            {
                ext.remove_prefix(1);
            }
            return ext;
        }

        // The key is normalized, so case, accents, "ё" and "й" fold the same way as in search results:
        // without it the list sorts by raw UTF-8 bytes and puts "Ёлкин" before "Абрамов".
        // Normalization keeps the newline, and INPX fields cannot contain one, so the fields never
        // run together and compare in order. The three name fields always take their place, so a book
        // without authors compares by title like a book with empty names.
        std::string make_sort_key(const litrealm::book_item& book,
                                  const sort_column          column,
                                  const genre_label_map*     genre_labels)
        {
            switch (column)
            {
            case sort_column::author:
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
            case sort_column::title:
                return litrealm::book_index::normalize(book.title);
            case sort_column::series:
                return litrealm::book_index::normalize(book.series.name);
            case sort_column::lang:
                return litrealm::book_index::normalize(book.lang);
            case sort_column::format:
                return litrealm::book_index::normalize(strip_leading_dots(book.file.ext));
            case sort_column::genre:
            {
                if (book.genres.empty())
                {
                    return {};
                }
                const std::string& raw = book.genres.front();
                if (genre_labels)
                {
                    // Lookup normalized ASCII-lower trimmed code in the UI-built localized map.
                    std::string code;
                    code.reserve(raw.size());
                    for (const unsigned char c : raw)
                    {
                        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
                        code.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
                    }
                    if (const auto it = genre_labels->find(code); it != genre_labels->end())
                    {
                        return litrealm::book_index::normalize(it->second);
                    }
                }
                return litrealm::book_index::normalize(raw);
            }
            case sort_column::year:
            case sort_column::date:
            case sort_column::size:
            case sort_column::rating:
                return {};
            }

            return {};
        }

        struct sort_entry
        {
            std::string                key;
            std::string                secondary_key;
            uint32_t                   num_in_series{};
            bool                       empty_primary{};
            const litrealm::book_item* book{};
        };
    }

    void sort_books(std::vector<const litrealm::book_item*>& books,
                    const sort_spec                          spec,
                    const std::atomic<bool>*                 cancel,
                    const genre_label_map*                   genre_labels)
    {
        if (books.empty() || (cancel && cancel->load(std::memory_order_relaxed)))
        {
            return;
        }

        // Fast integer paths with zero string allocation or Unicode normalization.
        if (spec.column == sort_column::size)
        {
            std::ranges::sort(books, [asc = spec.ascending](const litrealm::book_item* lhs, const litrealm::book_item* rhs)
            {
                if (lhs->file.size != rhs->file.size)
                {
                    return asc ? (lhs->file.size < rhs->file.size) : (lhs->file.size > rhs->file.size);
                }

                return lhs->unique_id < rhs->unique_id;
            });
            return;
        }

        if (spec.column == sort_column::rating)
        {
            std::ranges::sort(books, [asc = spec.ascending](const litrealm::book_item* lhs, const litrealm::book_item* rhs)
            {
                const bool lhs_valid = lhs->rate >= 0;
                const bool rhs_valid = rhs->rate >= 0;

                // Unrated books always sort last in both ASC and DESC.
                if (lhs_valid != rhs_valid)
                {
                    return lhs_valid;
                }

                if (lhs_valid && lhs->rate != rhs->rate)
                {
                    return asc ? (lhs->rate < rhs->rate) : (lhs->rate > rhs->rate);
                }

                return lhs->unique_id < rhs->unique_id;
            });
            return;
        }

        if (spec.column == sort_column::year || spec.column == sort_column::date)
        {
            std::ranges::sort(books, [asc = spec.ascending](const litrealm::book_item* lhs, const litrealm::book_item* rhs)
            {
                const bool lhs_valid = lhs->date.is_valid();
                const bool rhs_valid = rhs->date.is_valid();

                // Missing dates always sort last in both ASC and DESC.
                if (lhs_valid != rhs_valid)
                {
                    return lhs_valid;
                }

                if (lhs_valid && lhs->date.sys_days() != rhs->date.sys_days())
                {
                    return asc ? (lhs->date.sys_days() < rhs->date.sys_days())
                               : (lhs->date.sys_days() > rhs->date.sys_days());
                }

                return lhs->unique_id < rhs->unique_id;
            });
            return;
        }

        std::vector<sort_entry> entries(books.size());

        const auto build_entry = [col = spec.column, genre_labels](const litrealm::book_item* book) -> sort_entry
        {
            sort_entry entry;
            entry.book = book;
            entry.key  = make_sort_key(*book, col, genre_labels);

            if (col == sort_column::series)
            {
                entry.empty_primary = book->series.name.empty();
                entry.num_in_series = book->series.num_in_series;
                entry.secondary_key = litrealm::book_index::normalize(book->title);
            }
            else if (col == sort_column::lang)
            {
                entry.empty_primary = book->lang.empty();
            }
            else if (col == sort_column::format)
            {
                entry.empty_primary = strip_leading_dots(book->file.ext).empty();
            }
            else if (col == sort_column::genre)
            {
                entry.empty_primary = book->genres.empty();
            }

            return entry;
        };

        constexpr size_t parallel_threshold = 1000;

        if (books.size() < parallel_threshold)
        {
            for (size_t index = 0; index < books.size(); ++index)
            {
                if (((index & 0xFFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
                {
                    return;
                }

                entries[index] = build_entry(books[index]);
            }
        }
        else
        {
            // One executor for the process: sort_books runs for every debounced search, and creating the
            // worker threads again on each call costs more than the small sorts they run.
            static tf::Executor executor{std::max<size_t>(1, static_cast<size_t>(std::thread::hardware_concurrency()))};
            tf::Taskflow        taskflow;

            taskflow.for_each_index(size_t{0}, books.size(), size_t{1}, [&books, &entries, &build_entry, cancel](const size_t index)
            {
                if (cancel && cancel->load(std::memory_order_relaxed))
                {
                    return;
                }

                entries[index] = build_entry(books[index]);
            });

            executor.run(taskflow).get();
        }

        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return;
        }

        std::ranges::sort(entries, [spec](const sort_entry& lhs, const sort_entry& rhs)
        {
            if (lhs.empty_primary != rhs.empty_primary)
            {
                // Books without series/lang/format/genre always sort last in both ASC and DESC.
                return !lhs.empty_primary;
            }

            if (lhs.key != rhs.key)
            {
                return spec.ascending ? (lhs.key < rhs.key) : (lhs.key > rhs.key);
            }

            if (spec.column == sort_column::series)
            {
                if (lhs.num_in_series != rhs.num_in_series)
                {
                    return spec.ascending ? (lhs.num_in_series < rhs.num_in_series)
                                          : (lhs.num_in_series > rhs.num_in_series);
                }

                if (lhs.secondary_key != rhs.secondary_key)
                {
                    return lhs.secondary_key < rhs.secondary_key;
                }
            }

            return lhs.book->unique_id < rhs.book->unique_id;
        });

        for (size_t i = 0; i < entries.size(); ++i)
        {
            books[i] = entries[i].book;
        }
    }

    std::vector<const litrealm::book_item*> make_sorted_catalog(const litrealm::book_collection& collection,
                                                                const sort_spec                  spec,
                                                                const std::atomic<bool>*         cancel,
                                                                const genre_label_map*           genre_labels)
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

        sort_books(catalog, spec, cancel, genre_labels);

        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return {};
        }

        return catalog;
    }
}
