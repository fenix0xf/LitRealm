#pragma once

#include "pch.hpp"

struct ICollectionLoader
{
    virtual void Open(const std::filesystem::path& path) = 0;
    virtual ~ICollectionLoader() = 0;
};
