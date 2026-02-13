#include "../pch.hpp"

#include "library_index.h"

#include "tokenizer.h"

uint32_t LibraryIndex::AddBook(Book&& b)
{
    b.id = static_cast<uint32_t>(books_.size());
    books_.push_back(std::move(b));
    return books_.back().id;
}

void LibraryIndex::AddToIndex(std::unordered_map<std::string, std::vector<uint32_t>>& idx, const std::string& key, uint32_t book_id)
{
    if (key.empty())
    {
        return;
    }
    auto& vec = idx[key];
    if (vec.empty() || vec.back() != book_id)
    {
        vec.push_back(book_id);
    }
}

void LibraryIndex::IndexTextField(const std::string& text, uint32_t book_id)
{
    for (const auto& tok : Tokenizer::Tokens(text))
    {
        AddToIndex(token_index_, tok, book_id);
    }
    for (const auto& ng : Tokenizer::NGrams(text, 3))
    {
        AddToIndex(ngram_index_, ng, book_id);
    }
}

void LibraryIndex::IndexBook(uint32_t book_id)
{
    const Book& b = books_[book_id];
    IndexTextField(std::string(Str(b.title)), book_id);
    IndexTextField(std::string(Str(b.series)), book_id);
    IndexTextField(std::string(Str(b.keywords)), book_id);
    IndexTextField(std::string(Str(b.file_name)), book_id);
    IndexTextField(std::string(Str(b.folder)), book_id);
    IndexTextField(std::string(Str(b.lang)), book_id);
    IndexTextField(std::string(Str(b.lib_id)), book_id);
    for (uint32_t a : b.authors)
    {
        IndexTextField(std::string(Str(a)), book_id);
    }
    for (uint32_t g : b.genres)
    {
        IndexTextField(std::string(Str(g)), book_id);
    }
}

bool LibraryIndex::PassesFilters(const Book& b, const SearchFilters& f) const
{
    if (!f.include_deleted && b.deleted)
    {
        return false;
    }
    if (!f.lang.empty())
    {
        if (Tokenizer::Normalize(Str(b.lang)) != Tokenizer::Normalize(f.lang))
        {
            return false;
        }
    }
    if (!f.date_from.empty() || !f.date_to.empty())
    {
        const std::string_view d = Str(b.date);
        if (!f.date_from.empty() && d < f.date_from)
        {
            return false;
        }
        if (!f.date_to.empty() && d > f.date_to)
        {
            return false;
        }
    }
    if (f.size_min && b.size < f.size_min)
    {
        return false;
    }
    if (f.size_max && b.size > f.size_max)
    {
        return false;
    }
    return true;
}

std::vector<uint32_t> LibraryIndex::SearchAny(const std::string& query, const SearchFilters& filters) const
{
    std::string norm = Tokenizer::Normalize(query);
    if (norm.empty())
    {
        return {};
    }

    std::vector<std::string> grams = Tokenizer::NGrams(norm, 3);
    const auto*              idx   = &ngram_index_;
    if (grams.empty())
    {
        return {};
    }

    std::vector<uint32_t> results;
    bool                  first = true;
    for (const auto& g : grams)
    {
        auto it = idx->find(g);
        if (it == idx->end())
        {
            return {};
        }
        if (first)
        {
            results = it->second;
            first   = false;
        }
        else
        {
            std::vector<uint32_t> tmp;
            std::set_intersection(results.begin(), results.end(), it->second.begin(), it->second.end(), std::back_inserter(tmp));
            results.swap(tmp);
            if (results.empty())
            {
                return {};
            }
        }
    }

    // Apply filters
    std::vector<uint32_t> filtered;
    filtered.reserve(results.size());
    for (uint32_t id : results)
    {
        if (PassesFilters(books_[id], filters))
        {
            filtered.push_back(id);
        }
    }
    return filtered;
}
