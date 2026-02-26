#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

#include <exception>
#include <stacktrace>
#include <system_error>

#include <print>
#include <format>

#include <array>
#include <atomic>
#include <cctype>
#include <memory>
#include <string>
#include <vector>
#include <ranges>
#include <chrono>
#include <thread>
#include <cstring>
#include <numbers>
#include <sstream>
#include <utility>
#include <fstream>
#include <optional>
#include <expected>
#include <iostream>
#include <algorithm>
#include <functional>
#include <filesystem>
#include <type_traits>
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

#include "lib/ankerl/unordered_dense.hpp"
#include "lib/miniz/zip_file.hpp"

using namespace std::literals;
