#include "cvd/schema.hpp"

#include <cstdint>
#include <regex>
#include <sstream>

namespace cvd {

namespace {

bool MatchesTypeName(const nlohmann::json& value, const std::string& type_name) {
    if (type_name == "string") return value.is_string();
    if (type_name == "number") return value.is_number();
    if (type_name == "integer") return value.is_number_integer();
    if (type_name == "boolean") return value.is_boolean();
    if (type_name == "object") return value.is_object();
    if (type_name == "array") return value.is_array();
    if (type_name == "null") return value.is_null();
    return false;  // unknown type name in schema: never matches, caught as a validation error
}

std::string JsonTypeName(const nlohmann::json& value) {
    if (value.is_string()) return "string";
    if (value.is_number_integer()) return "integer";
    if (value.is_number()) return "number";
    if (value.is_boolean()) return "boolean";
    if (value.is_object()) return "object";
    if (value.is_array()) return "array";
    if (value.is_null()) return "null";
    return "unknown";
}

std::vector<std::string> SchemaTypeNames(const nlohmann::json& schema) {
    std::vector<std::string> names;
    if (!schema.contains("type")) {
        return names;
    }
    const auto& t = schema.at("type");
    if (t.is_string()) {
        names.push_back(t.get<std::string>());
    } else if (t.is_array()) {
        for (const auto& item : t) {
            if (item.is_string()) {
                names.push_back(item.get<std::string>());
            }
        }
    }
    return names;
}

void ValidateNode(const nlohmann::json& schema, const nlohmann::json& value,
                   const PointerSegments& path, std::vector<ValidationError>& errors) {
    if (!schema.is_object()) {
        return;  // a schema node that isn't an object imposes no constraints
    }

    // --- type ---
    auto type_names = SchemaTypeNames(schema);
    if (!type_names.empty()) {
        bool matched = false;
        for (const auto& name : type_names) {
            if (MatchesTypeName(value, name)) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            std::ostringstream oss;
            oss << "expected type ";
            for (std::size_t i = 0; i < type_names.size(); i++) {
                if (i > 0) oss << " or ";
                oss << type_names[i];
            }
            oss << ", got " << JsonTypeName(value);
            errors.push_back({path, oss.str()});
            return;  // further structural checks on a wrong-typed value aren't meaningful
        }
    }

    // --- object: required + properties ---
    if (schema.contains("properties") || schema.contains("required")) {
        if (!value.is_object()) {
            errors.push_back({path, "expected an object to apply 'properties'/'required'"});
            return;
        }
        if (schema.contains("required") && schema.at("required").is_array()) {
            for (const auto& req : schema.at("required")) {
                if (!req.is_string()) continue;
                const std::string& name = req.get_ref<const std::string&>();
                if (!value.contains(name)) {
                    errors.push_back(
                        {AppendSegment(path, name), "missing required property"});
                }
            }
        }
        if (schema.contains("properties") && schema.at("properties").is_object()) {
            for (const auto& [key, sub_schema] : schema.at("properties").items()) {
                if (value.contains(key)) {
                    ValidateNode(sub_schema, value.at(key), AppendSegment(path, key), errors);
                }
            }
        }
    }

    // --- array: items / minItems / maxItems ---
    if (schema.contains("items") || schema.contains("minItems") || schema.contains("maxItems")) {
        if (!value.is_array()) {
            errors.push_back(
                {path, "expected an array to apply 'items'/'minItems'/'maxItems'"});
            return;
        }
        if (schema.contains("minItems") && schema.at("minItems").is_number_integer()) {
            auto min_items = schema.at("minItems").get<std::int64_t>();
            if (static_cast<std::int64_t>(value.size()) < min_items) {
                std::ostringstream oss;
                oss << "array has " << value.size() << " items, expected at least " << min_items;
                errors.push_back({path, oss.str()});
            }
        }
        if (schema.contains("maxItems") && schema.at("maxItems").is_number_integer()) {
            auto max_items = schema.at("maxItems").get<std::int64_t>();
            if (static_cast<std::int64_t>(value.size()) > max_items) {
                std::ostringstream oss;
                oss << "array has " << value.size() << " items, expected at most " << max_items;
                errors.push_back({path, oss.str()});
            }
        }
        if (schema.contains("items")) {
            for (std::size_t i = 0; i < value.size(); i++) {
                ValidateNode(schema.at("items"), value.at(i), AppendIndex(path, i), errors);
            }
        }
    }

    // --- numeric bounds ---
    if (value.is_number()) {
        if (schema.contains("minimum") && schema.at("minimum").is_number()) {
            double min_val = schema.at("minimum").get<double>();
            if (value.get<double>() < min_val) {
                std::ostringstream oss;
                oss << "value " << value.get<double>() << " is below minimum " << min_val;
                errors.push_back({path, oss.str()});
            }
        }
        if (schema.contains("maximum") && schema.at("maximum").is_number()) {
            double max_val = schema.at("maximum").get<double>();
            if (value.get<double>() > max_val) {
                std::ostringstream oss;
                oss << "value " << value.get<double>() << " is above maximum " << max_val;
                errors.push_back({path, oss.str()});
            }
        }
    }

    // --- enum ---
    if (schema.contains("enum") && schema.at("enum").is_array()) {
        bool found = false;
        for (const auto& allowed : schema.at("enum")) {
            if (allowed == value) {
                found = true;
                break;
            }
        }
        if (!found) {
            errors.push_back({path, "value is not one of the allowed 'enum' values"});
        }
    }

    // --- pattern (strings only) ---
    if (schema.contains("pattern") && schema.at("pattern").is_string() && value.is_string()) {
        const std::string& pattern = schema.at("pattern").get_ref<const std::string&>();
        try {
            std::regex re(pattern);
            if (!std::regex_search(value.get_ref<const std::string&>(), re)) {
                errors.push_back({path, "value does not match pattern '" + pattern + "'"});
            }
        } catch (const std::regex_error&) {
            errors.push_back({path, "schema 'pattern' is not a valid regular expression"});
        }
    }
}

}  // namespace

std::vector<ValidationError> ValidateAgainstSchema(const nlohmann::json& schema_def,
                                                    const nlohmann::json& value) {
    std::vector<ValidationError> errors;
    ValidateNode(schema_def, value, {}, errors);
    return errors;
}

}  // namespace cvd
