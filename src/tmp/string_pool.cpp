#include "../pch.hpp"

#include "string_pool.h"

uint32_t StringPool::Intern(std::string_view s)
{
    if (s.empty())
    {
        return 0;
    }
    if (data_.empty())
    {
        data_.push_back('\0');
    }
    auto it = index_.find(std::string(s));
    if (it != index_.end())
    {
        return it->second;
    }
    uint32_t offset = static_cast<uint32_t>(data_.size());
    data_.insert(data_.end(), s.begin(), s.end());
    data_.push_back('\0');
    index_.emplace(std::string(s), offset);
    return offset;
}

std::string_view StringPool::Get(uint32_t offset) const
{
    if (offset == 0 || offset >= data_.size())
    {
        return std::string_view();
    }
    const char* p = data_.data() + offset;
    return std::string_view(p, std::strlen(p));
}
