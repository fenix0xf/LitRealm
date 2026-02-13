#pragma once

#include "library_index.h"

#include <string>
#include <vector>

struct InpxHeader
{
    std::string name;
    std::string file_name;
    int         content_type = 0;
    std::string notes;
    std::string url;
    std::string script;
};

struct InpxCollectionInfo
{
    InpxHeader  header;
    std::string structure;
    std::string version;
};

class InpxLoader
{
public:
    bool Load(const std::string& inpx_path, LibraryIndex& lib, InpxCollectionInfo& info);

private:
    enum class Field
    {
        None,
        Author,
        Title,
        Series,
        SerNo,
        Genre,
        LibID,
        InsideNo,
        File,
        Folder,
        Ext,
        Size,
        Lang,
        Date,
        Code,
        Deleted,
        Rate,
        Uri,
        LibRate,
        Keywords
    };

    std::vector<Field> ParseStructure(const std::string& structure);
    void               ParseHeader(const std::string& s, InpxHeader& header);
    bool               ParseLine(const std::string& line, const std::vector<Field>& fields, LibraryIndex& lib, Book& out_book);

    void AddAuthors(const std::string& s, LibraryIndex& lib, Book& b);
    void AddGenres(const std::string& s, LibraryIndex& lib, Book& b);

    static std::vector<std::string> Split(const std::string& s, char delim);
};
