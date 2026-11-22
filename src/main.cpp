#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "cvd/diff.hpp"
#include "cvd/json_loader.hpp"
#include "cvd/policy.hpp"
#include "cvd/report.hpp"
#include "cvd/schema.hpp"

namespace {

constexpr int kExitOk = 0;
constexpr int kExitInvalid = 1;
constexpr int kExitDiffFound = 2;
constexpr int kExitUsageOrIoError = 3;

void PrintUsage() {
    std::cerr <<
        "Usage:\n"
        "  config-validator-diff validate --schema SCHEMA.json --config CONFIG.json "
        "[--format text|json]\n"
        "  config-validator-diff diff --old OLD.json --new NEW.json "
        "[--ignore IGNORE.json] [--policy POLICY.json] [--format text|json]\n"
        "\n"
        "Exit codes:\n"
        "  validate: 0 valid, 1 invalid (schema violations or malformed config JSON), "
        "3 usage/IO error\n"
        "  diff:     0 no differences, 2 differences found, 3 usage/IO error\n";
}

// Parses a flat `--flag value` argument list (no "=value" form, no short
// flags) into a map. Returns false if an argument is malformed (a flag
// with no following value).
bool ParseFlags(int argc, char** argv, int start, std::map<std::string, std::string>& out) {
    int i = start;
    while (i < argc) {
        std::string arg = argv[i];
        if (arg.rfind("--", 0) != 0) {
            return false;
        }
        if (i + 1 >= argc) {
            return false;
        }
        out[arg.substr(2)] = argv[i + 1];
        i += 2;
    }
    return true;
}

int RunValidate(const std::map<std::string, std::string>& flags) {
    auto schema_it = flags.find("schema");
    auto config_it = flags.find("config");
    if (schema_it == flags.end() || config_it == flags.end()) {
        std::cerr << "validate: --schema and --config are required\n";
        return kExitUsageOrIoError;
    }
    std::string format = flags.count("format") ? flags.at("format") : "text";
    if (format != "text" && format != "json") {
        std::cerr << "validate: --format must be text or json\n";
        return kExitUsageOrIoError;
    }

    cvd::LoadResult schema_result = cvd::LoadJsonFile(schema_it->second);
    if (!schema_result.Ok()) {
        std::cerr << "schema: " << schema_result.error_message << "\n";
        return kExitUsageOrIoError;
    }

    cvd::LoadResult config_result = cvd::LoadJsonFile(config_it->second);
    if (config_result.error_kind == cvd::LoadErrorKind::IoError) {
        std::cerr << "config: " << config_result.error_message << "\n";
        return kExitUsageOrIoError;
    }
    if (config_result.error_kind == cvd::LoadErrorKind::ParseError) {
        // Malformed config JSON is itself an "invalid config" result, not a
        // tool usage error, and is reported through the normal report path
        // with the line/column location.
        if (format == "json") {
            nlohmann::json out;
            out["valid"] = false;
            out["errors"] = nlohmann::json::array(
                {nlohmann::json{{"path", ""}, {"message", config_result.error_message}}});
            std::cout << out.dump(2) << "\n";
        } else {
            std::cout << "1 validation error(s):\n  /: " << config_result.error_message << "\n";
        }
        return kExitInvalid;
    }

    std::vector<cvd::ValidationError> errors =
        cvd::ValidateAgainstSchema(schema_result.value, config_result.value);

    if (format == "json") {
        nlohmann::json out;
        out["valid"] = errors.empty();
        out["errors"] = cvd::RenderValidationJson(errors);
        std::cout << out.dump(2) << "\n";
    } else {
        std::cout << cvd::RenderValidationText(errors);
    }
    return errors.empty() ? kExitOk : kExitInvalid;
}

int RunDiff(const std::map<std::string, std::string>& flags) {
    auto old_it = flags.find("old");
    auto new_it = flags.find("new");
    if (old_it == flags.end() || new_it == flags.end()) {
        std::cerr << "diff: --old and --new are required\n";
        return kExitUsageOrIoError;
    }
    std::string format = flags.count("format") ? flags.at("format") : "text";
    if (format != "text" && format != "json") {
        std::cerr << "diff: --format must be text or json\n";
        return kExitUsageOrIoError;
    }

    cvd::LoadResult old_result = cvd::LoadJsonFile(old_it->second);
    if (!old_result.Ok()) {
        std::cerr << "old: " << old_result.error_message << "\n";
        return kExitUsageOrIoError;
    }
    cvd::LoadResult new_result = cvd::LoadJsonFile(new_it->second);
    if (!new_result.Ok()) {
        std::cerr << "new: " << new_result.error_message << "\n";
        return kExitUsageOrIoError;
    }

    std::vector<cvd::PointerSegments> ignore_globs;
    if (flags.count("ignore")) {
        cvd::LoadResult ignore_result = cvd::LoadJsonFile(flags.at("ignore"));
        if (!ignore_result.Ok()) {
            std::cerr << "ignore: " << ignore_result.error_message << "\n";
            return kExitUsageOrIoError;
        }
        if (!ignore_result.value.is_array()) {
            std::cerr << "ignore: file must contain a JSON array of pointer-glob strings\n";
            return kExitUsageOrIoError;
        }
        for (const auto& item : ignore_result.value) {
            if (!item.is_string()) {
                std::cerr << "ignore: every entry must be a string\n";
                return kExitUsageOrIoError;
            }
            ignore_globs.push_back(cvd::ParseGlobString(item.get<std::string>()));
        }
    }

    cvd::SeverityPolicy policy = cvd::SeverityPolicy::Default();
    if (flags.count("policy")) {
        cvd::LoadResult policy_result = cvd::LoadJsonFile(flags.at("policy"));
        if (!policy_result.Ok()) {
            std::cerr << "policy: " << policy_result.error_message << "\n";
            return kExitUsageOrIoError;
        }
        try {
            policy = cvd::SeverityPolicy::FromJson(policy_result.value);
        } catch (const std::exception& ex) {
            std::cerr << "policy: " << ex.what() << "\n";
            return kExitUsageOrIoError;
        }
    }

    std::vector<cvd::DiffEntry> entries =
        cvd::DiffJson(old_result.value, new_result.value, ignore_globs);

    if (format == "json") {
        nlohmann::json out;
        out["differences_found"] = !entries.empty();
        out["diff"] = cvd::RenderDiffJson(entries, policy);
        std::cout << out.dump(2) << "\n";
    } else {
        std::cout << cvd::RenderDiffText(entries, policy);
    }
    return entries.empty() ? kExitOk : kExitDiffFound;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        PrintUsage();
        return kExitUsageOrIoError;
    }
    std::string subcommand = argv[1];
    std::map<std::string, std::string> flags;
    if (!ParseFlags(argc, argv, 2, flags)) {
        PrintUsage();
        return kExitUsageOrIoError;
    }

    if (subcommand == "validate") {
        return RunValidate(flags);
    }
    if (subcommand == "diff") {
        return RunDiff(flags);
    }
    std::cerr << "unknown subcommand: " << subcommand << "\n";
    PrintUsage();
    return kExitUsageOrIoError;
}
