#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace litrealm
{
    struct json_value
    {
        using array_t  = std::vector<json_value>;
        using object_t = std::vector<std::pair<std::string, json_value>>;
        using storage_t = std::variant<std::nullptr_t, bool, int64_t, double, std::string, array_t, object_t>;

        storage_t data{nullptr};

        json_value() = default;
        json_value(std::nullptr_t) : data{nullptr} {}
        json_value(bool v) : data{v} {}
        json_value(int v) : data{static_cast<int64_t>(v)} {}
        json_value(int64_t v) : data{v} {}
        json_value(uint32_t v) : data{static_cast<int64_t>(v)} {}
        json_value(double v) : data{v} {}
        json_value(std::string v) : data{std::move(v)} {}
        json_value(const char* v) : data{std::string{v ? v : ""}} {}
        json_value(std::string_view v) : data{std::string{v}} {}
        json_value(array_t v) : data{std::move(v)} {}
        json_value(object_t v) : data{std::move(v)} {}

        [[nodiscard]] bool is_null() const noexcept { return std::holds_alternative<std::nullptr_t>(data); }
        [[nodiscard]] bool is_object() const noexcept { return std::holds_alternative<object_t>(data); }

        [[nodiscard]] const bool*        as_bool() const noexcept { return std::get_if<bool>(&data); }
        [[nodiscard]] const int64_t*     as_int() const noexcept { return std::get_if<int64_t>(&data); }
        [[nodiscard]] const double*      as_double() const noexcept { return std::get_if<double>(&data); }
        [[nodiscard]] const std::string* as_string() const noexcept { return std::get_if<std::string>(&data); }
        [[nodiscard]] const array_t*     as_array() const noexcept { return std::get_if<array_t>(&data); }
        [[nodiscard]] const object_t*    as_object() const noexcept { return std::get_if<object_t>(&data); }

        [[nodiscard]] const json_value* find(std::string_view key) const noexcept;
    };

    [[nodiscard]] std::expected<json_value, std::string> parse_json(std::string_view input);
    [[nodiscard]] std::string                            serialize_json(const json_value& value, bool pretty = true);
}
