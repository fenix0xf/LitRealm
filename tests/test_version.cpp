#include "pch.hpp"

#include "test_framework.hpp"
#include "version.h"

#include <regex>

namespace
{
    std::string read_file_text(const std::filesystem::path& path)
    {
        std::ifstream in{path};
        return std::string{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    }

    tests::test_adder version_metadata{"version.metadata", []
    {
        constexpr std::string_view version{LITREALM_VERSION};
        constexpr std::string_view git_hash{LITREALM_GIT_HASH};
        constexpr std::string_view git_revision{LITREALM_GIT_REVISION};
        constexpr std::string_view build_date{LITREALM_BUILD_DATE};
        constexpr std::string_view build_time{LITREALM_BUILD_TIME};
        constexpr std::string_view build_timestamp{LITREALM_BUILD_TIMESTAMP};
        constexpr std::string_view author{LITREALM_AUTHOR};
        constexpr std::string_view copyright{LITREALM_COPYRIGHT};
        constexpr std::string_view license{LITREALM_LICENSE};

        tests::expect(!version.empty(), "application version must not be empty");
        const std::string expected_version =
            LITREALM_VERSION_PATCH == 0
                ? std::format("{}.{}", LITREALM_VERSION_MAJOR, LITREALM_VERSION_MINOR)
                : std::format("{}.{}.{}", LITREALM_VERSION_MAJOR, LITREALM_VERSION_MINOR, LITREALM_VERSION_PATCH);
        tests::expect(version == expected_version, "string version must match numeric major/minor/patch components");

        std::error_code ec;
        const auto      cmake_path = std::filesystem::path{LITREALM_SOURCE_DIR} / "CMakeLists.txt";
        if (std::filesystem::is_regular_file(cmake_path, ec))
        {
            const std::string cmake_text = read_file_text(cmake_path);
            const std::regex  proj_re{R"(project\(\s*LitRealm[^)]*VERSION\s+([0-9]+(?:\.[0-9]+)*))"};
            std::smatch       match;
            tests::expect(std::regex_search(cmake_text, match, proj_re) && match[1].str() == version,
                          "LITREALM_VERSION must match project(LitRealm VERSION ...) in CMakeLists.txt");
        }

        const std::regex hash_re{R"(^[0-9a-f]{4,40}$)"};
        tests::expect(git_hash == "unknown" || std::regex_match(std::string{git_hash}, hash_re),
                      "git hash must be 'unknown' or lowercase hex");
        tests::expect(LITREALM_GIT_DIRTY == 0 || LITREALM_GIT_DIRTY == 1, "git dirty flag must be 0 or 1");
        if (LITREALM_GIT_DIRTY)
        {
            tests::expect(git_revision == std::string{git_hash} + "-dirty",
                          "dirty revision must append -dirty suffix to git hash");
        }
        else
        {
            tests::expect(git_revision == git_hash, "clean revision must match git hash");
        }

        const std::regex date_re{R"(^\d{4}-\d{2}-\d{2}$)"};
        const std::regex time_re{R"(^\d{2}:\d{2}:\d{2}$)"};
        tests::expect(std::regex_match(std::string{build_date}, date_re), "build date must be YYYY-MM-DD");
#ifdef NDEBUG
        tests::expect(std::regex_match(std::string{build_time}, time_re), "release build time must be HH:MM:SS");
        tests::expect(build_timestamp == std::string{build_date} + " " + std::string{build_time},
                      "release build timestamp must combine build date and build time");
#else
        if (build_time.empty())
        {
            tests::expect(build_timestamp == build_date, "debug build timestamp must equal build date");
        }
        else
        {
            tests::expect(std::regex_match(std::string{build_time}, time_re), "non-empty build time must be HH:MM:SS");
            tests::expect(build_timestamp == std::string{build_date} + " " + std::string{build_time},
                          "build timestamp must combine build date and build time");
        }
#endif

        tests::expect(!author.empty() && !copyright.empty() && license == "MIT",
                      "author, copyright, and license metadata must be populated");
    }};

    tests::test_adder version_generator_script{"version.generator_script", []
    {
#ifdef _WIN32
        tests::skip("GenerateVersion.cmake host script test runs on Linux");
        return;
#else
        const auto      source_dir = std::filesystem::path{LITREALM_SOURCE_DIR};
        const auto      script     = source_dir / "cmake" / "GenerateVersion.cmake";
        const auto      tmpl       = source_dir / "cmake" / "version.h.in";
        std::error_code ec;
        if (!std::filesystem::is_regular_file(script, ec) || !std::filesystem::is_regular_file(tmpl, ec))
        {
            tests::skip("source cmake/GenerateVersion.cmake not available");
            return;
        }
        if (std::system("cmake --version >/dev/null 2>&1") != 0 || std::system("git --version >/dev/null 2>&1") != 0)
        {
            tests::skip("cmake or git not available");
            return;
        }

        const auto temp_root = std::filesystem::temp_directory_path() / "litrealm_tests" / "version_generator";
        std::filesystem::remove_all(temp_root, ec);

        const auto repo_dir    = temp_root / "repo";
        const auto nested_dir  = repo_dir / "unpacked_tarball";
        const auto out_header  = temp_root / "version.h";
        std::filesystem::create_directories(nested_dir, ec);

        // Initialize a clean temporary git repository with one commit.
        {
            std::ofstream f{repo_dir / "tracked.txt"};
            f << "hello\n";
        }
        const std::string init_cmd = std::format(
            "git -C \"{0}\" init -q && "
            "git -C \"{0}\" config user.email test@example.com && "
            "git -C \"{0}\" config user.name Tester && "
            "git -C \"{0}\" add tracked.txt && "
            "git -C \"{0}\" commit -q -m init",
            repo_dir.string());
        tests::expect(std::system(init_cmd.c_str()) == 0, "temp git repo initialization must succeed");

        auto run_gen = [&](const std::filesystem::path& src_dir,
                           const std::string&           ver,
                           const std::string&           maj,
                           const std::string&           min,
                           const std::string&           pat,
                           const std::string&           build_type = "Release")
        {
            const std::string cmd = std::format(
                "cmake -DSOURCE_DIR=\"{}\" -DTEMPLATE_FILE=\"{}\" -DOUTPUT_FILE=\"{}\" "
                "-DVERSION=\"{}\" -DVERSION_MAJOR=\"{}\" -DVERSION_MINOR=\"{}\" -DVERSION_PATCH=\"{}\" "
                "-DBUILD_TYPE=\"{}\" -P \"{}\" >/dev/null 2>&1",
                src_dir.string(),
                tmpl.string(),
                out_header.string(),
                ver,
                maj,
                min,
                pat,
                build_type,
                script.string());
            return std::system(cmd.c_str());
        };

        // 1. Clean git repo in Release mode + empty PATCH defaults to 0 + full date & time.
        tests::expect(run_gen(repo_dir, "2.3", "2", "3", "", "Release") == 0, "clean repo generation must succeed");
        {
            const std::string h = read_file_text(out_header);
            tests::expect(h.contains("#define LITREALM_VERSION         \"2.3\""), "version string 2.3");
            tests::expect(h.contains("#define LITREALM_VERSION_PATCH   0"), "empty patch defaults to 0");
            tests::expect(h.contains("#define LITREALM_GIT_DIRTY       0"), "clean repo must have DIRTY=0");
            tests::expect(!h.contains("-dirty\""), "clean repo revision must not end with -dirty");
            tests::expect(!h.contains("\"unknown\""), "clean repo must resolve commit hash");
            tests::expect(!h.contains("#define LITREALM_BUILD_TIME      \"\""),
                          "Release build must populate build time");
        }

        // 1b. Debug mode omits build time and keeps date-only timestamp (stable across same-day rebuilds).
        tests::expect(run_gen(repo_dir, "1.0", "1", "0", "", "Debug") == 0, "debug generation must succeed");
        {
            const std::string h = read_file_text(out_header);
            tests::expect(h.contains("#define LITREALM_BUILD_TIME      \"\""), "Debug build time must be empty");
            const std::regex debug_ts_re{R"(#define LITREALM_BUILD_TIMESTAMP "\d{4}-\d{2}-\d{2}")"};
            tests::expect(std::regex_search(h, debug_ts_re), "Debug build timestamp must be date-only YYYY-MM-DD");
            tests::expect(h.contains("#define LITREALM_GIT_DIRTY       0"), "Debug still reports clean git state");
        }

        // 2. Non-git directory nested inside an enclosing git repo must fall back to "unknown".
        tests::expect(run_gen(nested_dir, "1.0", "1", "0", "") == 0, "nested non-git generation must succeed");
        {
            const std::string h = read_file_text(out_header);
            tests::expect(h.contains("#define LITREALM_GIT_HASH        \"unknown\""),
                          "nested non-git dir must not inherit parent git hash");
            tests::expect(h.contains("#define LITREALM_GIT_DIRTY       0"), "nested non-git dir has DIRTY=0");
            tests::expect(h.contains("#define LITREALM_GIT_REVISION    \"unknown\""),
                          "nested non-git dir revision must be unknown");
        }

        // 3. Untracked file must mark dirty even when status.showUntrackedFiles=no is configured.
        {
            std::ofstream u{repo_dir / "untracked.txt"};
            u << "new\n";
        }
        const std::string cfg_cmd = std::format("git -C \"{}\" config status.showUntrackedFiles no", repo_dir.string());
        tests::expect(std::system(cfg_cmd.c_str()) == 0, "setting status.showUntrackedFiles=no must succeed");
        tests::expect(run_gen(repo_dir, "1.0", "1", "0", "") == 0, "untracked-file repo generation must succeed");
        {
            const std::string h = read_file_text(out_header);
            tests::expect(h.contains("#define LITREALM_GIT_DIRTY       1"),
                          "untracked file must set DIRTY=1 even with showUntrackedFiles=no");
            tests::expect(h.contains("-dirty\""), "untracked file must append -dirty");
        }
        std::filesystem::remove(repo_dir / "untracked.txt", ec);

        // 4. Modified tracked file must mark dirty.
        {
            std::ofstream m{repo_dir / "tracked.txt", std::ios::app};
            m << "modified\n";
        }
        tests::expect(run_gen(repo_dir, "1.0", "1", "0", "") == 0, "modified-file repo generation must succeed");
        {
            const std::string h = read_file_text(out_header);
            tests::expect(h.contains("#define LITREALM_GIT_DIRTY       1"), "modified tracked file must set DIRTY=1");
            tests::expect(h.contains("-dirty\""), "modified tracked file must append -dirty");
        }

        // 5. Empty VERSION must fail fast.
        tests::expect(run_gen(repo_dir, "", "1", "0", "") != 0, "empty VERSION must fail");

        std::filesystem::remove_all(temp_root, ec);
#endif
    }};
}
