#pragma once

#include <cJSON.h>
#include <cstddef>
#include <string>

namespace pokemon {

size_t tool_count();
const char *tool_schema(size_t index);
std::string call(const char *tool, const cJSON *args);

} // namespace pokemon
