#pragma once

#include "pch.hpp"

struct books_loader
{
    virtual void open(const std::filesystem::path& path) = 0;
};
