#pragma once

#include <string>

#include "third_party/miniz.h"

class InpxZip
{
public:
    explicit InpxZip(const std::string& path);
    ~InpxZip();

    bool Open();
    void Close();

    bool ReadFileToString(const std::string& name, std::string& out) const;

private:
    std::string     path_;
    mz_zip_archive* zip_;
    bool            opened_ = false;
};
