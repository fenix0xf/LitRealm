#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Simple string pool with stable offsets to reduce memory duplication.
class StringPool
{
public:
    // Returns offset to stored string (UTF-8).
    uint32_t         Intern(std::string_view s);
    std::string_view Get(uint32_t offset) const;

    size_t SizeBytes() const { return data_.size(); }

    size_t Count() const { return index_.size(); }

private:
    std::vector<char>                         data_;
    std::unordered_map<std::string, uint32_t> index_;
};
