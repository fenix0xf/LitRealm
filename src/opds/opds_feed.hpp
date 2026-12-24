#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"
#include "opds/opds_index.hpp"
#include "ui/Genres.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace litrealm::opds
{
    inline constexpr size_t opds_page_size       = 50;
    inline constexpr size_t max_http_header_size = 16 * 1024;
    inline constexpr size_t max_http_uri_size    = 4 * 1024;

    struct http_request
    {
        std::string                                        method;      // "GET" or "HEAD"
        std::string                                        raw_target;  // original URI
        std::string                                        raw_path;    // path before '?'
        std::vector<std::string>                           segments;    // decoded path segments (split BEFORE %XX decode; '+' preserved)
        std::vector<std::pair<std::string, std::string>>   query;       // decoded query params ('+' -> ' ')
        std::string                                        host;
        std::string                                        authorization;
        std::string                                        if_none_match;
        std::string                                        if_range;
        std::string                                        range;
        bool                                               keep_alive{true};
        int                                                parse_error_status{}; // 0 if valid, else 400/405/414/431

        [[nodiscard]] std::optional<std::string_view> query_param(std::string_view key) const noexcept;
        [[nodiscard]] size_t                          page_param() const noexcept;
    };

    struct http_response_spec
    {
        int                                              status{200};
        std::string                                      content_type{"text/plain; charset=utf-8"};
        std::vector<std::pair<std::string, std::string>> extra_headers;
        std::string                                      etag;
        bool                                             accept_ranges{};
        std::span<const std::byte>                       body;
        std::shared_ptr<const void>                      body_owner;
        bool                                             head_only{};
        bool                                             keep_alive{true};
    };

    // Header bytes plus an optional shared body slice, so large cached payloads are not copied per connection.
    struct http_wire_response
    {
        std::string                 header;
        std::shared_ptr<const void> body_owner;
        std::span<const std::byte>  body;
    };

    struct catalog_snapshot
    {
        uint64_t                                   epoch{};
        std::shared_ptr<const book_collection>     collection;
        std::shared_ptr<const opds_index>          index;
        std::shared_ptr<const ui::genre_label_map> genre_labels;
        std::string                                updated_iso;
    };

    // Strict XML 1.0 sanitizer: strips illegal XML 1.0 control characters (0x00-0x08, 0x0B, 0x0C, 0x0E-0x1F),
    // replaces invalid UTF-8 bytes, and escapes & < > " '.
    [[nodiscard]] std::string xml_escape_strict(std::string_view utf8);

    [[nodiscard]] std::string percent_encode_segment(std::string_view raw);
    [[nodiscard]] std::string percent_decode(std::string_view raw, bool plus_as_space);

    [[nodiscard]] http_request parse_http_request(std::string_view header_block);
    [[nodiscard]] bool         verify_basic_auth(std::string_view auth_header,
                                                 std::string_view expected_user,
                                                 std::string_view expected_pass) noexcept;
    [[nodiscard]] std::string  sanitize_host_header(std::string_view raw_host, std::string_view fallback_host_port);

    // Builds HTTP/1.1 response headers/body supporting If-None-Match (304), If-Range, Range (206/416), and HEAD.
    [[nodiscard]] http_wire_response build_http_response(const http_response_spec& spec,
                                                         std::string_view          if_none_match = {},
                                                         std::string_view          range_header  = {},
                                                         std::string_view          if_range      = {});
    [[nodiscard]] http_wire_response build_simple_response(int                                              status,
                                                           std::string_view                                 content_type,
                                                           std::string_view                                 body,
                                                           bool                                             head_only,
                                                           bool                                             keep_alive,
                                                           std::vector<std::pair<std::string, std::string>> extra_headers = {});

    [[nodiscard]] std::string format_content_disposition(const book_item& book, export_format format);
    [[nodiscard]] std::string resolve_download_mime(const book_item& book, export_format format);
    [[nodiscard]] bool        book_supports_cover(const book_item& book) noexcept;

    // OPDS 1.2 XML feed builders.
    [[nodiscard]] std::string render_root_feed(const catalog_snapshot& snap, const user_library_view* user_view);
    [[nodiscard]] std::string render_opensearch_xml(std::string_view safe_host, std::string_view catalog_title);
    [[nodiscard]] std::string render_genres_root_feed(const catalog_snapshot& snap);
    [[nodiscard]] std::string render_genre_group_feed(const catalog_snapshot& snap, std::string_view group_id);
    [[nodiscard]] std::string render_authors_root_feed(const catalog_snapshot& snap);
    [[nodiscard]] std::string render_authors_prefix_feed(const catalog_snapshot& snap,
                                                         std::string_view        prefix1,
                                                         size_t                  page,
                                                         std::string_view        prefix2 = {});
    [[nodiscard]] std::string render_series_root_feed(const catalog_snapshot& snap);
    [[nodiscard]] std::string render_series_prefix_feed(const catalog_snapshot& snap,
                                                        std::string_view        prefix1,
                                                        size_t                  page,
                                                        std::string_view        prefix2 = {});
    [[nodiscard]] std::string render_shelves_root_feed(const catalog_snapshot& snap, const user_library_view* user_view);
    [[nodiscard]] std::string render_acquisition_feed(const catalog_snapshot&           snap,
                                                      std::string_view                  feed_id,
                                                      std::string_view                  title,
                                                      std::string_view                  base_href,
                                                      std::span<const book_item::book_id> book_ids,
                                                      size_t                            page,
                                                      std::span<const export_format>    offered_formats,
                                                      bool                              include_opensearch_total = false);
}
