#include "../pch.hpp"

#include "tokenizer.h"

std::string Tokenizer::Normalize(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    bool prev_space = false;
    for (unsigned char ch : s)
    {
        char c = static_cast<char>(ch);
        // ASCII lower
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
        // Replace punctuation with space
        if (std::isalnum(static_cast<unsigned char>(c)))
        {
            out.push_back(c);
            prev_space = false;
        }
        else if (c == '_' || c == '-' || c == '.' || c == ',' || c == ';' || c == ':' || c == '/' || c == '\\' || c == '(' || c == ')' || c
            == '[' || c == ']' || c == '{' || c == '}' || c == '"' || c == '\'' || c == '!')
        {
            if (!prev_space && !out.empty())
            {
                out.push_back(' ');
                prev_space = true;
            }
        }
        else if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            if (!prev_space && !out.empty())
            {
                out.push_back(' ');
                prev_space = true;
            }
        }
        else
        {
            // Keep other bytes (UTF-8) as is
            out.push_back(c);
            prev_space = false;
        }
    }
    if (!out.empty() && out.back() == ' ')
    {
        out.pop_back();
    }
    return out;
}

std::vector<std::string_view> Tokenizer::SplitWhitespace(std::string_view s)
{
    std::vector<std::string_view> out;
    size_t                        i = 0;
    while (i < s.size())
    {
        while (i < s.size() && s[i] == ' ')
        {
            ++i;
        }
        size_t start = i;
        while (i < s.size() && s[i] != ' ')
        {
            ++i;
        }
        if (start < i)
        {
            out.emplace_back(s.data() + start, i - start);
        }
    }
    return out;
}

std::vector<std::string> Tokenizer::Tokens(std::string_view s)
{
    std::string              norm = Normalize(s);
    std::vector<std::string> out;
    for (auto sv : SplitWhitespace(norm))
    {
        out.emplace_back(sv);
    }
    return out;
}

std::vector<std::string> Tokenizer::NGrams(std::string_view s, size_t n)
{
    std::string              norm = Normalize(s);
    std::vector<std::string> out;
    if (norm.size() < n)
    {
        if (!norm.empty())
        {
            out.emplace_back(norm);
        }
        return out;
    }
    out.reserve(norm.size() - n + 1);
    for (size_t i = 0; i + n <= norm.size(); ++i)
    {
        out.emplace_back(norm.substr(i, n));
    }
    return out;
}
