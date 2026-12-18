
#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

// A database value can currently hold an INT64 or TEXT value.
using Value = std::variant<int64_t, std::string>;

// A complete row contains one value for each schema column.
using Row = std::vector<Value>;
