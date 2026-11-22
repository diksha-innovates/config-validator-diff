#ifndef CVD_SCHEMA_HPP
#define CVD_SCHEMA_HPP

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "cvd/json_pointer.hpp"

namespace cvd {

struct ValidationError {
    PointerSegments path;
    std::string message;
};

// Validates `value` against the declarative schema `schema_def` (the
// supported subset is documented in README.md: required, type, min/max,
// enum, pattern, nested objects via "properties", arrays via "items" /
// minItems / maxItems). Returns one ValidationError per violation found;
// an empty vector means `value` is valid. Never coerces types: a JSON
// string "5" never satisfies {"type": "number"}.
std::vector<ValidationError> ValidateAgainstSchema(const nlohmann::json& schema_def,
                                                    const nlohmann::json& value);

}  // namespace cvd

#endif
