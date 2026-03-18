#pragma once

#include <cstdio>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>

#include <span>
#include <array>
#include <print>
#include <atomic>
#include <chrono>
#include <format>
#include <limits>
#include <memory>
#include <ranges>
#include <string>
#include <thread>
#include <vector>
#include <compare>
#include <fstream>
#include <istream>
#include <numbers>
#include <ostream>
#include <sstream>
#include <utility>
#include <charconv>
#include <expected>
#include <iostream>
#include <optional>
#include <algorithm>
#include <exception>
#include <filesystem>
#include <functional>
#include <stacktrace>
#include <string_view>
#include <type_traits>
#include <system_error>
#include <unordered_set>
#include <source_location>

#include <wx/wx.h>
#include <wx/persist.h>
#include <wx/persist/toplevel.h>
#include <wx/persist/splitter.h>
#include <wx/mstream.h>
#include <wx/artprov.h>

#include "lib/taskflow/taskflow.hpp"
#include "lib/taskflow/algorithm/data_pipeline.hpp"
#include "lib/taskflow/algorithm/find.hpp"
#include "lib/taskflow/algorithm/for_each.hpp"
#include "lib/taskflow/algorithm/module.hpp"
#include "lib/taskflow/algorithm/partitioner.hpp"
#include "lib/taskflow/algorithm/pipeline.hpp"
#include "lib/taskflow/algorithm/reduce.hpp"
#include "lib/taskflow/algorithm/scan.hpp"
#include "lib/taskflow/algorithm/sort.hpp"
#include "lib/taskflow/algorithm/transform.hpp"

#include "lib/miniz/zip_file.hpp"
#include "lib/ankerl/unordered_dense.hpp"
#include "lib/roaring/roaring.hh"
#include "lib/utf8proc/utf8proc.h"

using namespace std::literals;
