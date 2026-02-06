#pragma once

#include "string_pool.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct Book
{
    uint32_t id        = 0;
    uint32_t title     = 0;
    uint32_t series    = 0;
    uint32_t seq_no    = 0;
    uint32_t file_name = 0;
    uint32_t folder    = 0;
    uint32_t lang      = 0;
    uint32_t keywords  = 0;
    uint32_t lib_id    = 0;
    uint32_t file_ext  = 0;
    uint32_t date      = 0; // yyyy-mm-dd as interned string
    uint32_t inside_no = 0;
    uint64_t size      = 0;
    bool     deleted   = false;

    std::vector<uint32_t> authors;
    std::vector<uint32_t> genres;
};

struct SearchFilters
{
    std::string lang;
    std::string date_from;
    std::string date_to;
    uint64_t    size_min        = 0;
    uint64_t    size_max        = 0;
    bool        include_deleted = false;
};

class LibraryIndex
{
public:
    uint32_t AddBook(Book&& b);

    // Index builders
    void IndexBook(uint32_t book_id);

    // Query
    std::vector<uint32_t> SearchAny(const std::string& query, const SearchFilters& filters) const;

    const Book& GetBook(uint32_t id) const { return books_[id]; }

    std::string_view Str(uint32_t off) const { return pool_.Get(off); }

    StringPool& Pool() { return pool_; }

    const StringPool& Pool() const { return pool_; }

    size_t BookCount() const { return books_.size(); }

private:
    void AddToIndex(std::unordered_map<std::string, std::vector<uint32_t>>& idx, const std::string& key, uint32_t book_id);
    void IndexTextField(const std::string& text, uint32_t book_id);
    bool PassesFilters(const Book& b, const SearchFilters& f) const;

private:
    StringPool        pool_;
    std::vector<Book> books_;

    std::unordered_map<std::string, std::vector<uint32_t>> token_index_;
    std::unordered_map<std::string, std::vector<uint32_t>> ngram_index_;
};
