#include "pch.hpp"

#include "inpx_loader.h"

#include "inpx_zip.h"
#include "tokenizer.h"

namespace
{
    constexpr char INPX_FIELD_DELIMITER   = 4;
    constexpr char INPX_ITEM_DELIMITER    = ':';
    constexpr char INPX_SUBITEM_DELIMITER = ',';

    const char* DEFAULT_STRUCTURE = "AUTHOR;GENRE;TITLE;SERIES;SERNO;FILE;SIZE;LIBID;DEL;EXT;DATE;LANG;LIBRATE;KEYWORDS";
}

bool InpxLoader::Load(const std::string& inpx_path, LibraryIndex& lib, InpxCollectionInfo& info)
{
    InpxZip zip(inpx_path);
    if (!zip.Open())
    {
        return false;
    }

    std::string structure;
    std::string version;
    std::string header_s;
    std::string books;

    zip.ReadFileToString("structure.info", structure);
    zip.ReadFileToString("version.info", version);
    zip.ReadFileToString("collection.info", header_s);
    if (!zip.ReadFileToString("books.inp", books))
    {
        return false;
    }

    if (structure.empty())
    {
        structure = DEFAULT_STRUCTURE;
    }

    info.structure = structure;
    info.version   = version;
    if (!header_s.empty())
    {
        ParseHeader(header_s, info.header);
    }

    std::vector<Field> fields = ParseStructure(structure);

    std::stringstream ss(books);
    std::string       line;
    while (std::getline(ss, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }
        Book b;
        if (ParseLine(line, fields, lib, b))
        {
            uint32_t id = lib.AddBook(std::move(b));
            lib.IndexBook(id);
        }
    }

    return true;
}

std::vector<InpxLoader::Field> InpxLoader::ParseStructure(const std::string& structure)
{
    std::vector<Field> fields;
    std::string        token;
    std::stringstream  ss(structure);
    while (std::getline(ss, token, ';'))
    {
        std::string up;
        up.reserve(token.size());
        for (unsigned char c : token)
        {
            up.push_back(static_cast<char>(std::toupper(c)));
        }
        if (up == "AUTHOR") fields.push_back(Field::Author);
        else if (up == "TITLE") fields.push_back(Field::Title);
        else if (up == "SERIES") fields.push_back(Field::Series);
        else if (up == "SERNO") fields.push_back(Field::SerNo);
        else if (up == "GENRE") fields.push_back(Field::Genre);
        else if (up == "LIBID") fields.push_back(Field::LibID);
        else if (up == "INSNO") fields.push_back(Field::InsideNo);
        else if (up == "FILE") fields.push_back(Field::File);
        else if (up == "FOLDER") fields.push_back(Field::Folder);
        else if (up == "EXT") fields.push_back(Field::Ext);
        else if (up == "SIZE") fields.push_back(Field::Size);
        else if (up == "LANG") fields.push_back(Field::Lang);
        else if (up == "DATE") fields.push_back(Field::Date);
        else if (up == "CODE") fields.push_back(Field::Code);
        else if (up == "DEL") fields.push_back(Field::Deleted);
        else if (up == "RATE") fields.push_back(Field::Rate);
        else if (up == "URI" || up == "URL") fields.push_back(Field::Uri);
        else if (up == "LIBRATE") fields.push_back(Field::LibRate);
        else if (up == "KEYWORDS") fields.push_back(Field::Keywords);
        else fields.push_back(Field::None);
    }
    return fields;
}

void InpxLoader::ParseHeader(const std::string& s, InpxHeader& header)
{
    std::stringstream        ss(s);
    std::string              line;
    std::vector<std::string> lines;
    while (std::getline(ss, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        lines.push_back(line);
    }
    if (lines.size() > 0) header.name = lines[0];
    if (lines.size() > 1) header.file_name = lines[1];
    if (lines.size() > 2) header.content_type = std::atoi(lines[2].c_str());
    if (lines.size() > 3) header.notes = lines[3];
    if (lines.size() > 4) header.url = lines[4];
    if (lines.size() > 5)
    {
        std::string script;
        for (size_t i = 5; i < lines.size(); ++i)
        {
            if (i > 5) script.push_back('\n');
            script += lines[i];
        }
        header.script = script;
    }
}

std::vector<std::string> InpxLoader::Split(const std::string& s, char delim)
{
    std::vector<std::string> parts;
    size_t                   start = 0;
    while (start <= s.size())
    {
        size_t pos = s.find(delim, start);
        if (pos == std::string::npos)
        {
            parts.emplace_back(s.substr(start));
            break;
        }
        parts.emplace_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

void InpxLoader::AddAuthors(const std::string& s, LibraryIndex& lib, Book& b)
{
    std::vector<std::string> items = Split(s, INPX_ITEM_DELIMITER);
    for (const auto& item : items)
    {
        if (item.empty()) continue;
        std::vector<std::string> parts = Split(item, INPX_SUBITEM_DELIMITER);
        std::string              full;
        if (parts.size() > 0 && !parts[0].empty()) full += parts[0];
        if (parts.size() > 1 && !parts[1].empty()) full += " " + parts[1];
        if (parts.size() > 2 && !parts[2].empty()) full += " " + parts[2];
        if (!full.empty())
        {
            b.authors.push_back(lib.Pool().Intern(full));
        }
    }
}

void InpxLoader::AddGenres(const std::string& s, LibraryIndex& lib, Book& b)
{
    std::vector<std::string> items = Split(s, INPX_ITEM_DELIMITER);
    for (const auto& item : items)
    {
        if (item.empty()) continue;
        b.genres.push_back(lib.Pool().Intern(item));
    }
}

bool InpxLoader::ParseLine(const std::string& line, const std::vector<Field>& fields, LibraryIndex& lib, Book& out_book)
{
    std::vector<std::string> cols = Split(line, INPX_FIELD_DELIMITER);
    size_t                   max  = std::min(cols.size(), fields.size());
    for (size_t i = 0; i < max; ++i)
    {
        const std::string& v = cols[i];
        switch (fields[i])
        {
        case Field::Author: AddAuthors(v, lib, out_book);
            break;
        case Field::Genre: AddGenres(v, lib, out_book);
            break;
        case Field::Title: out_book.title = lib.Pool().Intern(v);
            break;
        case Field::Series: out_book.series = lib.Pool().Intern(v);
            break;
        case Field::SerNo: out_book.seq_no = lib.Pool().Intern(v);
            break;
        case Field::InsideNo: out_book.inside_no = lib.Pool().Intern(v);
            break;
        case Field::File: out_book.file_name = lib.Pool().Intern(v);
            break;
        case Field::Folder: out_book.folder = lib.Pool().Intern(v);
            break;
        case Field::Ext: out_book.file_ext = lib.Pool().Intern(v);
            break;
        case Field::Size: out_book.size = static_cast<uint64_t>(std::strtoull(v.c_str(), nullptr, 10));
            break;
        case Field::LibID: out_book.lib_id = lib.Pool().Intern(v);
            break;
        case Field::Deleted: out_book.deleted = (v == "1");
            break;
        case Field::Date: out_book.date = lib.Pool().Intern(v);
            break;
        case Field::Lang: out_book.lang = lib.Pool().Intern(v);
            break;
        case Field::Keywords: out_book.keywords = lib.Pool().Intern(v);
            break;
        default: break;
        }
    }
    return true;
}
