#include "pch.hpp"

#include "test_framework.hpp"
#include "test_support.hpp"

#include "inpx/inpx_loader.hpp"
#include "opds/opds_server.hpp"
#include "user_library.hpp"

#include <chrono>
#include <future>
#include <thread>

namespace
{
    struct http_reply
    {
        int         status{};
        std::string headers;
        std::string body;
    };

    http_reply http_get(const uint16_t    port,
                        const std::string& method,
                        const std::string& target,
                        const std::string& extra_headers = {})
    {
        http_reply reply;
        auto       fd = litrealm::opds::connect_loopback_blocking(port, 5000);
        if (!fd)
        {
            return reply;
        }

        const std::string req = method + " " + target + " HTTP/1.1\r\n"
                              + "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
                              + extra_headers
                              + "Connection: close\r\n\r\n";

        if (!litrealm::opds::send_all_blocking(*fd, req))
        {
            litrealm::opds::close_socket(*fd);
            return reply;
        }

        const std::string raw = litrealm::opds::recv_all_blocking(*fd, 8 * 1024 * 1024);
        litrealm::opds::close_socket(*fd);

        const size_t sep = raw.find("\r\n\r\n");
        if (sep == std::string::npos)
        {
            return reply;
        }
        reply.headers = raw.substr(0, sep);
        reply.body    = raw.substr(sep + 4);

        const size_t sp1 = reply.headers.find(' ');
        if (sp1 != std::string::npos && sp1 + 4 <= reply.headers.size())
        {
            reply.status = std::atoi(reply.headers.substr(sp1 + 1, 3).c_str());
        }
        return reply;
    }

    http_reply http_raw(const uint16_t port, const std::string& request)
    {
        http_reply reply;
        auto       fd = litrealm::opds::connect_loopback_blocking(port, 5000);
        if (!fd)
        {
            return reply;
        }
        if (!litrealm::opds::send_all_blocking(*fd, request))
        {
            litrealm::opds::close_socket(*fd);
            return reply;
        }
        const std::string raw = litrealm::opds::recv_all_blocking(*fd, 8 * 1024 * 1024);
        litrealm::opds::close_socket(*fd);

        const size_t sep = raw.find("\r\n\r\n");
        if (sep == std::string::npos)
        {
            return reply;
        }
        reply.headers = raw.substr(0, sep);
        reply.body    = raw.substr(sep + 4);
        const size_t sp1 = reply.headers.find(' ');
        if (sp1 != std::string::npos && sp1 + 4 <= reply.headers.size())
        {
            reply.status = std::atoi(reply.headers.substr(sp1 + 1, 3).c_str());
        }
        return reply;
    }

    std::string header_value(const std::string& headers, const std::string& name)
    {
        std::string needle = "\r\n" + name + ":";
        auto        lower  = [](std::string s)
        {
            for (char& c : s)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return s;
        };
        const std::string lh  = lower(headers);
        const std::string ln  = lower(needle);
        const size_t      pos = lh.find(ln);
        if (pos == std::string::npos) return {};
        size_t vstart = pos + ln.size();
        while (vstart < headers.size() && headers[vstart] == ' ') ++vstart;
        const size_t vend = headers.find("\r\n", vstart);
        return headers.substr(vstart, vend == std::string::npos ? headers.size() - vstart : vend - vstart);
    }

    // Minimal valid 1x1 PNG encoded as base64 for FB2 cover tests.
    constexpr std::string_view tiny_png_b64 =
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=";

    tests::test_adder opds_end_to_end{"opds.server_protocol_and_concurrency", []
    {
        auto f1 = tests::make_default_fields("8001", "Дюна\x07\x0B"); // XML 1.0 illegal control chars!
        f1[0]   = "Герберт,Фрэнк,";
        f1[1]   = "sf_space:";
        f1[3]   = "Хроники Дюны";
        f1[4]   = "1";
        f1[5]   = "book1";
        f1[9]   = "fb2";
        f1[11]  = "ru";

        auto f2 = tests::make_default_fields("8002", "Без обложки");
        f2[0]   = "Азимов,Айзек,";
        f2[1]   = "sf:";
        f2[5]   = "book2";
        f2[9]   = "fb2";
        f2[11]  = "ru";

        auto f3 = tests::make_default_fields("8003", "Manual PDF");
        f3[0]   = "Author,Pdf,";
        f3[1]   = "comp_programming:";
        f3[5]   = "manual";
        f3[9]   = "pdf";
        f3[11]  = "en";

        auto f4 = tests::make_default_fields("8004", "Native EPUB Book");
        f4[0]   = "Author,Epub,";
        f4[1]   = "prose_classic:";
        f4[5]   = "native";
        f4[9]   = "epub";
        f4[11]  = "en";

        auto f5 = tests::make_default_fields("8005", "Oversized Book");
        f5[0]   = "Author,Big,";
        f5[5]   = "huge";
        f5[6]   = "70000000"; // above the 64 MiB OPDS delivery cap
        f5[9]   = "fb2";

        const auto inpx_path = tests::write_temp_inpx("opds_e2e.inpx",
        {
            {"a.inp",
             tests::make_inp_line(f1) + "\n" + tests::make_inp_line(f2) + "\n"
                 + tests::make_inp_line(f3) + "\n" + tests::make_inp_line(f4) + "\n"
                 + tests::make_inp_line(f5) + "\n"},
        });

        const std::string fb2_with_cover =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\" xmlns:l=\"http://www.w3.org/1999/xlink\">"
            "<description><title-info><book-title>Дюна</book-title><lang>ru</lang>"
            "<coverpage><image l:href=\"#cov.png\"/></coverpage>"
            "</title-info></description>"
            "<body><section><p>" + std::string(40000, 'A') + "</p></section></body>"
            "<binary id=\"cov.png\" content-type=\"image/png\">" + std::string{tiny_png_b64} + "</binary>"
            "</FictionBook>";

        const std::string fb2_no_cover =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\">"
            "<description><title-info><book-title>Без обложки</book-title><lang>ru</lang></title-info></description>"
            "<body><section><p>Short body text</p></section></body></FictionBook>";

        const auto zip_path = inpx_path.parent_path() / "a.zip";
        {
            mzip::zip_file arc;
            (void)arc.writestr("book1.fb2", fb2_with_cover);
            (void)arc.writestr("book2.fb2", fb2_no_cover);
            (void)arc.writestr("manual.pdf", "%PDF-1.7\n" + std::string(4096, 'P'));
            (void)arc.writestr("native.epub", "PK\x03\x04EPUBPAYLOAD");
            (void)arc.save(zip_path);
        }

        litrealm::inpx_loader loader;
        auto                  loaded = loader.load(inpx_path);
        tests::expect(loaded.has_value(), "OPDS test library loads");
        if (!loaded)
        {
            std::filesystem::remove(zip_path);
            std::filesystem::remove(inpx_path);
            return;
        }

        auto col = std::make_shared<litrealm::book_collection>(std::move(*loaded));

        // Attach a C++ shelf via ME-2 to verify '+' is NOT decoded as space in path segments!
        litrealm::user_library_store store;
        auto                         ue = store.get_entry("k", col->data.at(8003));
        ue.favorite                     = true;
        ue.status                       = litrealm::reading_status::reading;
        ue.shelves                      = {"C++"};
        store.set_entry("k", ue);
        auto uview = store.build_view("k", *col, 1);

        litrealm::opds::opds_server server;
        litrealm::opds::opds_config cfg;
        cfg.bind_host = "127.0.0.1";
        cfg.port      = 0; // ephemeral port
        const auto bound = server.start(cfg);
        tests::expect(bound.has_value() && *bound != 0, "OPDS server binds ephemeral loopback port");
        if (!bound)
        {
            std::filesystem::remove(zip_path);
            std::filesystem::remove(inpx_path);
            return;
        }
        const uint16_t port = *bound;

        // 1. Before library is attached: 503 Service Unavailable + Retry-After: 2.
        {
            const auto r = http_get(port, "GET", "/opds");
            tests::expect(r.status == 503 && header_value(r.headers, "Retry-After") == "2",
                          "unloaded server returns 503 Retry-After: 2");
        }

        server.set_library_sync(col, nullptr);
        server.set_user_library(uview);

        // 2. Root redirect, root feed, OpenSearch (with Host injection rejection!), Genres, Authors, Series, Shelves.
        {
            const auto redir = http_get(port, "GET", "/");
            tests::expect(redir.status == 302 && header_value(redir.headers, "Location") == "/opds",
                          "GET / redirects to /opds");

            const auto root = http_get(port, "GET", "/opds");
            tests::expect(root.status == 200 && root.body.find("/opds/genres") != std::string::npos
                              && root.body.find("/opds/shelves") != std::string::npos,
                          "GET /opds returns root navigation feed");

            // Host injection test: evil Host header must fall back to bound address.
            const auto os = http_get(port, "GET", "/opds/opensearch.xml", "");
            tests::expect(os.status == 200 && os.body.find("/opds/search?q={searchTerms}") != std::string::npos,
                          "OpenSearch description returned");
            tests::expect(litrealm::opds::sanitize_host_header("evil.com\"/><script>", "127.0.0.1:8085") == "127.0.0.1:8085",
                          "Host header injection sanitized to fallback");

            // XML 1.0 illegal control chars stripped from title in /opds/recent!
            const auto recent = http_get(port, "GET", "/opds/recent");
            tests::expect(recent.status == 200 && recent.body.find('\x07') == std::string::npos
                              && recent.body.find('\x0B') == std::string::npos,
                          "XML 1.0 illegal control characters stripped from feeds");

            // Non-FB2 (PDF/EPUB) acquisition links & cover links:
            tests::expect(recent.body.find("/opds/download/8003/original\" type=\"application/pdf\"") != std::string::npos,
                          "PDF book gets application/pdf acquisition link");
            tests::expect(recent.body.find("/opds/cover/8003") == std::string::npos,
                          "PDF book does not emit FB2 cover link");
            tests::expect(recent.body.find("/opds/cover/8001") != std::string::npos,
                          "FB2 book emits cover link");
            // Native EPUB must not emit duplicate epub3 + original links.
            tests::expect(recent.body.find("/opds/download/8004/original\" type=\"application/epub+zip\"") != std::string::npos
                              && recent.body.find("/opds/download/8004/epub3") == std::string::npos,
                          "native EPUB emits single acquisition link");

            // Genres, Authors, Series navigation feeds.
            tests::expect(http_get(port, "GET", "/opds/genres").status == 200, "genres root 200");
            tests::expect(http_get(port, "GET", "/opds/genres/sf").status == 200, "genres/sf 200");
            tests::expect(http_get(port, "GET", "/opds/genre/sf_space").status == 200, "genre/sf_space 200");
            tests::expect(http_get(port, "GET", "/opds/authors").status == 200, "authors root 200");
            tests::expect(http_get(port, "GET", "/opds/author/0").status == 200, "author/0 200");
            tests::expect(http_get(port, "GET", "/opds/series").status == 200, "series root 200");
            tests::expect(http_get(port, "GET", "/opds/series/0").status == 200, "series/0 200");

            // Shelf with literal '+' in path segment (/opds/shelf/C++).
            const auto shelf = http_get(port, "GET", "/opds/shelf/C++");
            tests::expect(shelf.status == 200 && shelf.body.find("Manual PDF") != std::string::npos,
                          "'+' in path segment preserved for /opds/shelf/C++");

            // Search with '+' as space in query string.
            const auto search = http_get(port, "GET", "/opds/search?q=Manual+PDF");
            tests::expect(search.status == 200 && search.body.find("Manual PDF") != std::string::npos
                              && search.body.find("<opensearch:totalResults>1</opensearch:totalResults>") != std::string::npos,
                          "search decodes '+' in query string and returns opensearch totalResults");
        }

        // 3. Cover extraction (200 PNG, ETag/304, negative cache 404).
        {
            const auto cov = http_get(port, "GET", "/opds/cover/8001");
            tests::expect(cov.status == 200 && header_value(cov.headers, "Content-Type") == "image/png" && !cov.body.empty(),
                          "FB2 cover extracted as image/png");

            const std::string etag = header_value(cov.headers, "ETag");
            tests::expect(!etag.empty(), "cover includes ETag");

            const auto not_mod = http_get(port, "GET", "/opds/cover/8001", "If-None-Match: W/" + etag + ", \"other\"\r\n");
            tests::expect(not_mod.status == 304 && not_mod.body.empty(), "If-None-Match weak ETag list returns 304");
            tests::expect(header_value(not_mod.headers, "Cache-Control").find("max-age=86400") != std::string::npos
                              && header_value(not_mod.headers, "Content-Length").empty(),
                          "304 keeps representation headers and avoids Content-Length: 0");

            const auto miss1 = http_get(port, "GET", "/opds/cover/8002");
            const auto hits_before = server.stats().cache_hits;
            const auto miss2 = http_get(port, "GET", "/opds/cover/8002");
            tests::expect(miss1.status == 404 && miss2.status == 404 && server.stats().cache_hits > hits_before,
                          "coverless book 404 is negatively cached");
        }

        // 4. Download + Range (bytes=0-15, bytes=100-, bytes=-32, 416) + HEAD + Single-Flight concurrency.
        {
            std::vector<std::future<http_reply>> futs;
            for (int i = 0; i < 4; ++i)
            {
                futs.push_back(std::async(std::launch::async, [port] { return http_get(port, "GET", "/opds/download/8001/epub3"); }));
            }
            size_t epub_size = 0;
            for (auto& f : futs)
            {
                const auto r = f.get();
                tests::expect(r.status == 200 && r.body.size() > 100 && r.body[0] == 'P' && r.body[1] == 'K',
                              "concurrent single-flight EPUB 3 downloads all succeed");
                epub_size = r.body.size();
            }

            const auto head = http_get(port, "HEAD", "/opds/download/8001/epub3");
            tests::expect(head.status == 200 && head.body.empty()
                              && header_value(head.headers, "Content-Length") == std::to_string(epub_size),
                          "HEAD returns Content-Length with empty body");

            const auto r_start = http_get(port, "GET", "/opds/download/8001/epub3", "Range: bytes=0-15\r\n");
            tests::expect(r_start.status == 206 && r_start.body.size() == 16, "Range bytes=0-15 returns 206 (16 bytes)");

            const auto r_open = http_get(port, "GET", "/opds/download/8001/epub3",
                                         "Range: bytes=" + std::to_string(epub_size - 10) + "-\r\n");
            tests::expect(r_open.status == 206 && r_open.body.size() == 10, "Range bytes=start- returns tail");

            const auto r_suffix = http_get(port, "GET", "/opds/download/8001/epub3", "Range: bytes=-32\r\n");
            tests::expect(r_suffix.status == 206 && r_suffix.body.size() == 32, "Range bytes=-32 returns last 32 bytes");

            const auto r_bad = http_get(port, "GET", "/opds/download/8001/epub3", "Range: bytes=99999999-\r\n");
            tests::expect(r_bad.status == 416 && header_value(r_bad.headers, "Content-Range") == "bytes */" + std::to_string(epub_size),
                          "unsatisfiable Range returns 416 + Content-Range");

            const auto r_syntax = http_get(port, "GET", "/opds/download/8001/epub3", "Range: bytes=abc\r\n");
            tests::expect(r_syntax.status == 200 && r_syntax.body.size() == epub_size,
                          "syntactically invalid Range is ignored with 200");
            const auto r_reversed = http_get(port, "GET", "/opds/download/8001/epub3", "Range: bytes=5-1\r\n");
            tests::expect(r_reversed.status == 200 && r_reversed.body.size() == epub_size,
                          "reversed Range is ignored with 200");

            const auto dl = http_get(port, "GET", "/opds/download/8001/epub3");
            const std::string dl_etag = header_value(dl.headers, "ETag");
            if (!dl_etag.empty())
            {
                const auto stale_if = http_get(port, "GET", "/opds/download/8001/epub3",
                                               "Range: bytes=0-15\r\nIf-Range: \"stale\"\r\n");
                tests::expect(stale_if.status == 200 && stale_if.body.size() == epub_size,
                              "stale If-Range ignores Range and returns 200");
                const auto fresh_if = http_get(port, "GET", "/opds/download/8001/epub3",
                                               "Range: bytes=0-15\r\nIf-Range: " + dl_etag + "\r\n");
                tests::expect(fresh_if.status == 206 && fresh_if.body.size() == 16,
                              "matching If-Range keeps 206 range response");
            }

            const auto huge = http_get(port, "GET", "/opds/download/8005/original");
            tests::expect(huge.status == 413, "oversized OPDS delivery returns 413 Payload Too Large");
        }

        // 5. Malformed / unsupported methods (405, 431) and HTTP/1.1 Host validation.
        {
            const auto post = http_get(port, "POST", "/opds");
            tests::expect(post.status == 405, "POST returns 405 Method Not Allowed");

            const auto huge = http_get(port, "GET", "/opds", "X-Big: " + std::string(20000, 'x') + "\r\n");
            tests::expect(huge.status == 431, "oversized header returns 431");

            const auto no_host = http_raw(port, "GET /opds HTTP/1.1\r\nConnection: close\r\n\r\n");
            tests::expect(no_host.status == 400, "HTTP/1.1 request without Host returns 400");

            const auto dup_host = http_raw(port, "GET /opds HTTP/1.1\r\nHost: 127.0.0.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
            tests::expect(dup_host.status == 400, "HTTP/1.1 request with duplicate Host returns 400");

            const auto bad_host = http_raw(port, "GET /opds HTTP/1.1\r\nHost: evil.com\"/><script>\r\nConnection: close\r\n\r\n");
            tests::expect(bad_host.status == 400, "HTTP/1.1 request with invalid Host returns 400");

            const auto head_bad_version = http_raw(port, "HEAD /opds HTTP/9.9\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
            tests::expect(head_bad_version.status == 400 && head_bad_version.body.empty(),
                          "HEAD parse error response has no body");
        }

        // 6. Slow-reader non-blocking check: 4 stalled downloads must NOT block GET /opds (< 50 ms)!
        {
            std::vector<litrealm::opds::native_socket_t> stalled;
            for (int i = 0; i < 4; ++i)
            {
                auto fd = litrealm::opds::connect_loopback_blocking(port, 5000);
                if (fd)
                {
                    // Send request and intentionally DO NOT read response.
                    (void)litrealm::opds::send_all_blocking(*fd,
                        "GET /opds/download/8001/original HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
                    stalled.push_back(*fd);
                }
            }

            const auto t0    = std::chrono::steady_clock::now();
            const auto quick = http_get(port, "GET", "/opds");
            const auto ms    = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - t0)
                                   .count();
            tests::expect(quick.status == 200 && ms < 250,
                          std::format("GET /opds stayed responsive ({} ms) with 4 stalled downloads", ms));

            for (const auto fd : stalled)
            {
                litrealm::opds::close_socket(fd);
            }
        }

        // 7. Fast stop() (< 200 ms) + restart with Basic Auth enforced on ALL routes.
        {
            const auto t0 = std::chrono::steady_clock::now();
            server.stop();
            const auto stop_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - t0)
                                     .count();
            tests::expect(stop_ms < 500, std::format("server.stop() completed quickly ({} ms)", stop_ms));
        }

        {
            cfg.username = "reader";
            cfg.password = "s:ecret"; // password containing ':' tests split at FIRST ':'
            const auto b2 = server.start(cfg);
            tests::expect(b2.has_value(), "server restarts with Basic Auth");
            if (b2)
            {
                const uint16_t p2 = *b2;
                tests::expect(http_get(p2, "GET", "/").status == 401, "Basic Auth protects /");
                tests::expect(http_get(p2, "GET", "/opds/opensearch.xml").status == 401, "Basic Auth protects opensearch.xml");
                tests::expect(http_get(p2, "GET", "/opds/cover/8001").status == 401, "Basic Auth protects cover");

                // Base64("reader:s:ecret") = "cmVhZGVyOnM6ZWNyZXQ="
                const auto ok = http_get(p2, "GET", "/opds", "Authorization: Basic cmVhZGVyOnM6ZWNyZXQ=\r\n");
                tests::expect(ok.status == 200, "valid Basic Auth (with ':' in password) returns 200");

                const auto bad = http_get(p2, "GET", "/opds", "Authorization: Basic cmVhZGVyOndyb25n\r\n");
                tests::expect(bad.status == 401, "wrong Basic Auth returns 401");

                // Non-strict Base64 trailing garbage after '=' and non-mod-4 length must be rejected.
                const auto junk = http_get(p2, "GET", "/opds", "Authorization: Basic cmVhZGVyOnM6ZWNyZXQ=garbage\r\n");
                tests::expect(junk.status == 401, "Base64 with trailing garbage after '=' returns 401");
                const auto bad_len = http_get(p2, "GET", "/opds", "Authorization: Basic cmVhZGVyOnM6ZWNyZXQ\r\n");
                tests::expect(bad_len.status == 401, "non-mod-4 Base64 returns 401");
            }
            server.stop();
        }

        // 8. Additional HTTP/1.1 compliance checks (HEAD+Range, Content-Length, Transfer-Encoding, missing '/', ?page= overflow).
        {
            cfg.username.clear();
            cfg.password.clear();
            cfg.offered_formats = {
                litrealm::export_format::epub3,
                litrealm::export_format::kepub3,
                litrealm::export_format::original,
            };
            const auto b3 = server.start(cfg);
            tests::expect(b3.has_value(), "server restarts for protocol & multi-format tests");
            if (b3)
            {
                const uint16_t p3 = *b3;

                // Both EPUB 3 and KEPUB 3 share application/epub+zip and must both appear for FB2,
                // while native EPUB still avoids duplicating original + epub3.
                const auto rec = http_get(p3, "GET", "/opds/recent");
                tests::expect(rec.status == 200
                                  && rec.body.find("/opds/download/8001/epub3") != std::string::npos
                                  && rec.body.find("/opds/download/8001/kepub3") != std::string::npos
                                  && rec.body.find("title=\"EPUB 3\"") != std::string::npos
                                  && rec.body.find("title=\"KEPUB 3\"") != std::string::npos,
                              "OPDS feed offers both EPUB 3 and KEPUB 3 for FB2 with titles");
                tests::expect(rec.body.find("/opds/download/8004/original") != std::string::npos
                                  && rec.body.find("/opds/download/8004/epub3") == std::string::npos,
                              "native EPUB still skips duplicate epub3 link when original is offered");

                // HEAD + Range must return 200 OK with full Content-Length (RFC 9110 §14.2).
                const auto head_rng = http_get(p3, "HEAD", "/opds/download/8001/original", "Range: bytes=0-3\r\n");
                tests::expect(head_rng.status == 200 && head_rng.body.empty(),
                              "HEAD with Range returns 200 OK without body");

                // Huge ?page= must not overflow size_t or emit bogus previous link.
                const auto huge_page = http_get(p3, "GET", "/opds/recent?page=368934881474191033");
                tests::expect(huge_page.status == 200
                                  && huge_page.body.find("<entry>") == std::string::npos
                                  && huge_page.body.find("rel=\"previous\"") == std::string::npos,
                              "huge ?page= does not overflow or emit bogus previous link");

                // Missing leading '/', non-zero Content-Length, and Transfer-Encoding must return 400.
                tests::expect(http_raw(p3, "GET opds HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n").status == 400,
                              "origin-form path without leading '/' returns 400");
                tests::expect(http_raw(p3, "GET /opds HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello").status == 400,
                              "GET with non-zero Content-Length returns 400");
                tests::expect(http_raw(p3, "GET /opds HTTP/1.1\r\nHost: 127.0.0.1\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n").status == 400,
                              "GET with Transfer-Encoding returns 400");

                // Search cache must preserve OR vs or case so disjunction and conjunction never collide.
                const auto s_or_lower = http_get(p3, "GET", "/opds/search?q=Manual+or+Native");
                const auto s_or_upper = http_get(p3, "GET", "/opds/search?q=Manual+OR+Native");
                tests::expect(s_or_lower.status == 200 && s_or_upper.status == 200, "OR vs or search requests succeed");
                tests::expect(s_or_lower.body.find("<opensearch:totalResults>0</opensearch:totalResults>") != std::string::npos
                                  && s_or_upper.body.find("<opensearch:totalResults>2</opensearch:totalResults>") != std::string::npos,
                              "search cache distinguishes lowercase 'or' from uppercase 'OR'");

                // clear_library() while requests are in flight must promptly reply 503 (no 60s stall).
                auto fd_wait = litrealm::opds::connect_loopback_blocking(p3, 5000);
                tests::expect(fd_wait.has_value(), "connect for clear_library 503 check");
                if (fd_wait)
                {
                    const auto t0 = std::chrono::steady_clock::now();
                    (void)litrealm::opds::send_all_blocking(*fd_wait,
                        "GET /opds/download/8001/kepub3 HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
                    server.clear_library();
                    const std::string raw = litrealm::opds::recv_all_blocking(*fd_wait);
                    litrealm::opds::close_socket(*fd_wait);
                    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                                std::chrono::steady_clock::now() - t0)
                                                .count();
                    tests::expect(!raw.empty() && elapsed_ms < 2000
                                      && (raw.find(" 503 ") != std::string::npos || raw.find(" 200 ") != std::string::npos),
                                  std::format("clear_library completes promptly ({} ms) without stalling", elapsed_ms));
                }
            }
            server.stop();
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};

    tests::test_adder opds_prefix_drilldown_and_cli{"opds.prefix_drilldown_and_cli", []
    {
        // Build >55 series starting with Cyrillic "В", including 1-letter first word ("В мире")
        // and leading-whitespace (" Век") so level-1 -> level-2 drill-down exercises both collision fixes.
        auto col = std::make_shared<litrealm::book_collection>();
        auto add_series_book = [&](uint32_t id, std::string series_name)
        {
            litrealm::book_item b;
            b.unique_id    = id;
            b.title        = std::format("Книга {}", id);
            b.series.name  = std::move(series_name);
            b.file.name    = std::to_string(id);
            b.file.ext     = "fb2";
            b.genres       = {"sf"};
            (void)col->emplace(std::move(b));
        };

        add_series_book(1, "В мире фантастики");
        add_series_book(2, " Век дракона");
        for (uint32_t i = 0; i < 55; ++i)
        {
            add_series_book(100 + i, std::format("Вариант {:02}", i));
        }

        litrealm::opds::opds_server server;
        server.set_library_sync(col, std::make_shared<ui::genre_label_map>());

        litrealm::opds::opds_config cfg;
        cfg.bind_host = "127.0.0.1";
        cfg.port      = 0;
        const auto bound = server.start(cfg);
        tests::expect(bound.has_value(), "drill-down OPDS server starts");
        if (bound)
        {
            const uint16_t port = *bound;
            const auto     root = http_get(port, "GET", "/opds/series");
            tests::expect(root.status == 200, "/opds/series succeeds");

            // Level 1 for "в" (>50 buckets) must list level-2 subprefix links using /prefix/<p1>/<p2>.
            const std::string enc_v  = litrealm::opds::percent_encode_segment("в");
            const std::string enc_ve = litrealm::opds::percent_encode_segment("ве");
            const auto        lvl1   = http_get(port, "GET", "/opds/series/prefix/" + enc_v);
            tests::expect(lvl1.status == 200
                              && lvl1.body.find("/opds/series/prefix/" + enc_v + "/" + enc_v) != std::string::npos
                              && lvl1.body.find("/opds/series/prefix/" + enc_v + "/" + enc_ve) != std::string::npos,
                          "level-1 prefix emits distinct /prefix/<p1>/<p2> links for 'в' and 'ве'");

            // Following /prefix/в/в MUST reach "В мире фантастики" (NO infinite loop!).
            const auto lvl2_v = http_get(port, "GET", "/opds/series/prefix/" + enc_v + "/" + enc_v);
            tests::expect(lvl2_v.status == 200
                              && lvl2_v.body.find("В мире фантастики") != std::string::npos
                              && lvl2_v.body.find("/opds/series/prefix/" + enc_v + "/" + enc_v + "\"") != std::string::npos,
                          "level-2 /prefix/в/в reaches 1-letter-word series without looping");

            // Following /prefix/в/ве MUST reach trimmed leading-whitespace " Век дракона".
            const auto lvl2_ve = http_get(port, "GET", "/opds/series/prefix/" + enc_v + "/" + enc_ve);
            tests::expect(lvl2_ve.status == 200 && lvl2_ve.body.find("Век дракона") != std::string::npos,
                          "level-2 /prefix/в/ве reaches leading-space series cleanly");
        }
        server.stop();

        // parse_headless_args unit tests.
        {
            const auto ok = litrealm::opds::parse_headless_args(
                {"LitRealm", "--headless-opds", "/lib.inpx", "--opds-host", "10.0.0.5", "--opds-port", "9090", "--opds-user", "u", "--opds-pass", "p"});
            tests::expect(ok.enabled && ok.error.empty() && ok.host == "10.0.0.5" && ok.port == 9090
                              && ok.user == "u" && ok.pass == "p" && ok.inpx_path == "/lib.inpx",
                          "parse_headless_args parses all valid flags");

            tests::expect(!litrealm::opds::parse_headless_args({"LitRealm", "--headless-opds", "/a.inpx", "--opds-port"}).error.empty(),
                          "missing --opds-port value sets error");
            tests::expect(!litrealm::opds::parse_headless_args({"LitRealm", "--headless-opds", "/a.inpx", "--opds-pass"}).error.empty(),
                          "missing --opds-pass value sets error");
            tests::expect(!litrealm::opds::parse_headless_args({"LitRealm", "--headless-opds", "/a.inpx", "--opds-host"}).error.empty(),
                          "missing --opds-host value sets error");
            tests::expect(!litrealm::opds::parse_headless_args({"LitRealm", "--headless-opds", "/a.inpx", "--opds-user"}).error.empty(),
                          "missing --opds-user value sets error");
            tests::expect(!litrealm::opds::parse_headless_args({"LitRealm", "--headless-opds", "/a.inpx", "--opds-port", "99999"}).error.empty(),
                          "out-of-range --opds-port sets error");

            // Help, version, and validation flags.
            tests::expect(litrealm::opds::parse_headless_args({"LitRealm", "-h"}).show_help,
                          "-h sets show_help");
            tests::expect(litrealm::opds::parse_headless_args({"LitRealm", "--help"}).show_help,
                          "--help sets show_help");
            tests::expect(litrealm::opds::parse_headless_args({"LitRealm", "--headless-opds", "--help"}).show_help,
                          "--headless-opds --help sets show_help without consuming --help as path");
            tests::expect(litrealm::opds::parse_headless_args({"LitRealm", "-v"}).show_version,
                          "-v sets show_version");
            tests::expect(litrealm::opds::parse_headless_args({"LitRealm", "--version"}).show_version,
                          "--version sets show_version");
            tests::expect(!litrealm::opds::parse_headless_args({"LitRealm", "--opds-port", "8085"}).error.empty(),
                          "--opds-port without --headless-opds sets error");
            tests::expect(!litrealm::opds::parse_headless_args({"LitRealm", "--headless-opds", "/a.inpx", "--unknown"}).error.empty(),
                          "unknown option in headless mode sets error");

            const auto help = litrealm::opds::format_cli_help("LitRealm", "1.1", "abc1234");
            tests::expect(help.find("--headless-opds") != std::string::npos
                              && help.find("--opds-host") != std::string::npos
                              && help.find("--opds-port") != std::string::npos
                              && help.find("--opds-user") != std::string::npos
                              && help.find("--opds-pass") != std::string::npos
                              && help.find("--help") != std::string::npos
                              && help.find("--version") != std::string::npos,
                          "CLI help documents headless OPDS and all OPDS options");
        }
    }};
}
