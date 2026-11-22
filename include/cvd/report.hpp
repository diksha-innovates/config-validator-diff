#ifndef CVD_REPORT_HPP
#define CVD_REPORT_HPP

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "cvd/diff.hpp"
#include "cvd/policy.hpp"
#include "cvd/schema.hpp"

namespace cvd {

std::string RenderValidationText(const std::vector<ValidationError>& errors);
nlohmann::json RenderValidationJson(const std::vector<ValidationError>& errors);

std::string RenderDiffText(const std::vector<DiffEntry>& entries, const SeverityPolicy& policy);
nlohmann::json RenderDiffJson(const std::vector<DiffEntry>& entries, const SeverityPolicy& policy);

}  // namespace cvd

#endif
