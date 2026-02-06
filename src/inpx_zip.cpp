#include "pch.hpp"

#include "inpx_zip.h"

#include "third_party/miniz.h"

InpxZip::InpxZip(const std::string& path) : path_(path)
{
    zip_ = new mz_zip_archive();
    std::memset(zip_, 0, sizeof(mz_zip_archive));
}

InpxZip::~InpxZip()
{
    Close();
    delete zip_;
    zip_ = nullptr;
}

bool InpxZip::Open()
{
    if (opened_)
    {
        return true;
    }
    opened_ = mz_zip_reader_init_file(zip_, path_.c_str(), 0) != 0;
    return opened_;
}

void InpxZip::Close()
{
    if (opened_)
    {
        mz_zip_reader_end(zip_);
        opened_ = false;
    }
}

bool InpxZip::ReadFileToString(const std::string& name, std::string& out) const
{
    if (!opened_)
    {
        return false;
    }
    size_t size = 0;
    void*  data = mz_zip_reader_extract_file_to_heap(zip_, name.c_str(), &size, 0);
    if (!data || size == 0)
    {
        if (data)
        {
            mz_free(data);
        }
        return false;
    }
    out.assign(static_cast<const char*>(data), size);
    mz_free(data);
    return true;
}
