#pragma once

#include <string>
#include <string_view>
#include <vector>

// UTF-8 aware lowercasing is not implemented; assumes ASCII + basic Cyrillic.
// For Cyrillic, we keep bytes as-is but still normalize whitespace/punctuation.
struct Tokenizer
{
    static std::string                   Normalize(std::string_view s);
    static std::vector<std::string_view> SplitWhitespace(std::string_view s);
    static std::vector<std::string>      Tokens(std::string_view s);
    static std::vector<std::string>      NGrams(std::string_view s, size_t n);
};
