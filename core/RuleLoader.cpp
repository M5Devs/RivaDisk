// RivaDisk - GPLv3 - see LICENSE

#include "core/RuleLoader.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

namespace rivadisk {
namespace {

constexpr std::uint32_t kCleanupSchemaVersion = 3;
constexpr std::uint32_t kProjectArtifactSchemaVersion = 1;
constexpr std::size_t kMaxRoots = 32;

struct Invalid final : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string humanize(std::string_view id) {
    std::string text(id);
    bool capitalize = true;
    for (char& c : text) {
        if (c == '.' || c == '_' || c == '-') {
            c = ' ';
            capitalize = true;
        } else if (capitalize) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            capitalize = false;
        }
    }
    return text;
}

bool isSafeId(std::string_view id) {
    if (id.empty() || id.size() > 128) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return std::isalnum(c) != 0 || c == '.' || c == '_' || c == '-';
    });
}

class Reader {
public:
    explicit Reader(const toml::table& table, std::string context = {})
        : m_table(table), m_context(std::move(context)) {}

    [[nodiscard]] std::string requireString(std::string_view key) const {
        const auto value = optionalString(key);
        if (!value) {
            fail(key, "is required");
        }
        return *value;
    }

    [[nodiscard]] std::optional<std::string> optionalString(std::string_view key) const {
        const toml::node* node = m_table.get(key);
        if (node == nullptr) {
            return std::nullopt;
        }
        const auto value = node->value<std::string>();
        if (!value) {
            fail(key, "must be a string");
        }
        return value;
    }

    [[nodiscard]] bool optionalBool(std::string_view key, bool fallback) const {
        const toml::node* node = m_table.get(key);
        if (node == nullptr) {
            return fallback;
        }
        const auto value = node->value<bool>();
        if (!value) {
            fail(key, "must be a boolean");
        }
        return *value;
    }

    [[nodiscard]] std::optional<std::int64_t> optionalInt(std::string_view key) const {
        const toml::node* node = m_table.get(key);
        if (node == nullptr) {
            return std::nullopt;
        }
        const auto value = node->value<std::int64_t>();
        if (!value) {
            fail(key, "must be an integer");
        }
        return value;
    }

    [[nodiscard]] std::vector<std::string> optionalStrings(std::string_view key) const {
        const toml::node* node = m_table.get(key);
        if (node == nullptr) {
            return {};
        }
        const toml::array* array = node->as_array();
        if (array == nullptr) {
            fail(key, "must be an array of strings");
        }
        std::vector<std::string> values;
        for (const toml::node& item : *array) {
            const auto value = item.value<std::string>();
            if (!value) {
                fail(key, "must contain only strings");
            }
            values.push_back(*value);
        }
        return values;
    }

    [[nodiscard]] std::vector<std::string> requireStrings(std::string_view key) const {
        auto values = optionalStrings(key);
        if (values.empty()) {
            fail(key, "must not be empty");
        }
        return values;
    }

    [[nodiscard]] const toml::table& requireTable(std::string_view key) const {
        const toml::node* node = m_table.get(key);
        if (node == nullptr || node->as_table() == nullptr) {
            fail(key, "must be a table");
        }
        return *node->as_table();
    }

    [[nodiscard]] const toml::array& requireArray(std::string_view key) const {
        const toml::node* node = m_table.get(key);
        if (node == nullptr || node->as_array() == nullptr) {
            fail(key, "must be an array");
        }
        return *node->as_array();
    }

    void allowOnly(std::initializer_list<std::string_view> allowed) const {
        for (const auto& entry : m_table) {
            const std::string key(entry.first.str());
            if (std::find(allowed.begin(), allowed.end(), std::string_view(key)) ==
                allowed.end()) {
                throw Invalid(m_context + ": unknown key '" + key + "'");
            }
        }
    }

    [[noreturn]] void fail(std::string_view key, std::string_view detail) const {
        throw Invalid(m_context + ": " + std::string(key) + " " + std::string(detail));
    }

private:
    const toml::table& m_table;
    std::string m_context;
};

std::optional<CleanupCategory> categoryFrom(std::string_view value) {
    const std::string name = lower(std::string(value));
    if (name == "system") return CleanupCategory::System;
    if (name == "browser") return CleanupCategory::Browser;
    if (name == "application") return CleanupCategory::Application;
    if (name == "development") return CleanupCategory::Development;
    if (name == "ai") return CleanupCategory::Ai;
    if (name == "container") return CleanupCategory::Container;
    if (name == "project" || name == "projectartifacts" || name == "project-artifacts") {
        return CleanupCategory::ProjectArtifacts;
    }
    return std::nullopt;
}

std::optional<CleanupRisk> riskFrom(std::string_view value) {
    const std::string name = lower(std::string(value));
    if (name == "safe") return CleanupRisk::Safe;
    if (name == "recoverable") return CleanupRisk::Recoverable;
    if (name == "highimpact" || name == "high-impact") return CleanupRisk::HighImpact;
    return std::nullopt;
}

std::optional<VerificationLifecycle> lifecycleFrom(std::string_view value) {
    const std::string name = lower(std::string(value));
    if (name == "candidate") return VerificationLifecycle::Candidate;
    if (name == "verified") return VerificationLifecycle::Verified;
    if (name == "stable") return VerificationLifecycle::Stable;
    if (name == "deprecated") return VerificationLifecycle::Deprecated;
    if (name == "disabled") return VerificationLifecycle::Disabled;
    return std::nullopt;
}

bool validPlatform(std::string_view platform) {
    return platform == "linux" || platform == "macos" || platform == "windows";
}

std::set<std::string> allowedRootVariables(std::string_view platform) {
    std::set<std::string> variables{"home", "temp"};
    if (platform == "linux") {
        variables.insert({"user_cache", "user_config", "user_data", "user_state",
                          "android_storage", "sdcard"});
    } else if (platform == "macos") {
        variables.insert({"user_cache", "user_config", "user_data", "user_state",
                          "user_library", "application_support", "darwin_user_cache"});
    } else if (platform == "windows") {
        variables.insert({"local_app_data", "roaming_app_data", "system_root", "program_files",
                          "program_data"});
    }
    return variables;
}

void validateRootTemplate(std::string_view templatePath, std::string_view platform) {
    if (templatePath.empty() || templatePath.size() > 1024) {
        throw Invalid("root template is empty or too long");
    }
    if (templatePath.rfind("${", 0) != 0) {
        throw Invalid("root must begin with a ${variable} template");
    }
    const std::size_t close = templatePath.find('}');
    if (close == std::string_view::npos) {
        throw Invalid("root has an unterminated ${variable}");
    }
    const std::string variable(templatePath.substr(2, close - 2));
    if (allowedRootVariables(platform).find(variable) == allowedRootVariables(platform).end()) {
        throw Invalid("root variable ${" + variable + "} is not available on " +
                      std::string(platform));
    }
}

CleanupMatcher parseMatcher(const toml::table& table, unsigned depth = 0) {
    if (depth > 8) {
        throw Invalid("matcher tree is deeper than 8 levels");
    }
    Reader reader(table, "matcher");
    const std::string kind = lower(reader.requireString("kind"));
    CleanupMatcher matcher;
    if (kind == "all") matcher.kind = CleanupMatcherKind::All;
    else if (kind == "nameequals") matcher.kind = CleanupMatcherKind::NameEquals;
    else if (kind == "nameglob") matcher.kind = CleanupMatcherKind::NameGlob;
    else if (kind == "extensionin") matcher.kind = CleanupMatcherKind::ExtensionIn;
    else if (kind == "pathsegmentin") matcher.kind = CleanupMatcherKind::PathSegmentIn;
    else if (kind == "olderthan") matcher.kind = CleanupMatcherKind::OlderThan;
    else if (kind == "newerthan") matcher.kind = CleanupMatcherKind::NewerThan;
    else if (kind == "largerthan") matcher.kind = CleanupMatcherKind::LargerThan;
    else if (kind == "smallerthan") matcher.kind = CleanupMatcherKind::SmallerThan;
    else if (kind == "maxdepth") matcher.kind = CleanupMatcherKind::MaxDepth;
    else if (kind == "allof") matcher.kind = CleanupMatcherKind::AllOf;
    else if (kind == "anyof") matcher.kind = CleanupMatcherKind::AnyOf;
    else if (kind == "not") matcher.kind = CleanupMatcherKind::Not;
    else throw Invalid("unsupported matcher kind: " + kind);

    switch (matcher.kind) {
        case CleanupMatcherKind::All:
            reader.allowOnly({"kind"});
            break;
        case CleanupMatcherKind::NameEquals:
        case CleanupMatcherKind::NameGlob:
        case CleanupMatcherKind::ExtensionIn:
        case CleanupMatcherKind::PathSegmentIn:
            reader.allowOnly({"kind", "values"});
            break;
        case CleanupMatcherKind::OlderThan:
        case CleanupMatcherKind::NewerThan:
            reader.allowOnly({"kind", "days"});
            break;
        case CleanupMatcherKind::LargerThan:
        case CleanupMatcherKind::SmallerThan:
            reader.allowOnly({"kind", "bytes"});
            break;
        case CleanupMatcherKind::MaxDepth:
            reader.allowOnly({"kind", "depth"});
            break;
        case CleanupMatcherKind::AllOf:
        case CleanupMatcherKind::AnyOf:
            reader.allowOnly({"kind", "items"});
            break;
        case CleanupMatcherKind::Not:
            reader.allowOnly({"kind", "item"});
            break;
    }

    switch (matcher.kind) {
        case CleanupMatcherKind::All:
            break;
        case CleanupMatcherKind::NameEquals:
        case CleanupMatcherKind::NameGlob:
        case CleanupMatcherKind::ExtensionIn:
        case CleanupMatcherKind::PathSegmentIn:
            matcher.values = reader.requireStrings("values");
            break;
        case CleanupMatcherKind::OlderThan:
        case CleanupMatcherKind::NewerThan: {
            const auto days = reader.optionalInt("days");
            if (!days || *days < 0) reader.fail("days", "must be a non-negative integer");
            matcher.days = static_cast<std::uint64_t>(*days);
            break;
        }
        case CleanupMatcherKind::LargerThan:
        case CleanupMatcherKind::SmallerThan: {
            const auto bytes = reader.optionalInt("bytes");
            if (!bytes || *bytes < 0) reader.fail("bytes", "must be a non-negative integer");
            matcher.bytes = static_cast<ByteCount>(*bytes);
            break;
        }
        case CleanupMatcherKind::MaxDepth: {
            const auto depthValue = reader.optionalInt("depth");
            if (!depthValue || *depthValue < 0) reader.fail("depth", "must be a non-negative integer");
            matcher.depth = static_cast<std::uint32_t>(*depthValue);
            break;
        }
        case CleanupMatcherKind::AllOf:
        case CleanupMatcherKind::AnyOf: {
            const toml::array& items = reader.requireArray("items");
            if (items.empty()) reader.fail("items", "must not be empty");
            for (const toml::node& item : items) {
                if (item.as_table() == nullptr) reader.fail("items", "must contain tables");
                matcher.items.push_back(parseMatcher(*item.as_table(), depth + 1));
            }
            break;
        }
        case CleanupMatcherKind::Not: {
            const toml::table& item = reader.requireTable("item");
            matcher.items.push_back(parseMatcher(item, depth + 1));
            break;
        }
    }
    return matcher;
}

CleanupApplicability parseApplicability(const toml::table& table, unsigned depth = 0) {
    if (depth > 8) {
        throw Invalid("applicability tree is deeper than 8 levels");
    }
    Reader reader(table, "applicability");
    const std::string kind = lower(reader.requireString("kind"));
    CleanupApplicability applicability;
    if (kind == "anyrootexists") applicability.kind = CleanupApplicabilityKind::AnyRootExists;
    else if (kind == "pathexists") applicability.kind = CleanupApplicabilityKind::PathExists;
    else if (kind == "applicationinstalled") applicability.kind = CleanupApplicabilityKind::ApplicationInstalled;
    else if (kind == "executableavailable") applicability.kind = CleanupApplicabilityKind::ExecutableAvailable;
    else if (kind == "applicationversion") applicability.kind = CleanupApplicabilityKind::ApplicationVersion;
    else if (kind == "systemversion") applicability.kind = CleanupApplicabilityKind::SystemVersion;
    else if (kind == "filesystemin") applicability.kind = CleanupApplicabilityKind::FileSystemIn;
    else if (kind == "capabilityavailable") applicability.kind = CleanupApplicabilityKind::CapabilityAvailable;
    else if (kind == "processrunning") applicability.kind = CleanupApplicabilityKind::ProcessRunning;
    else if (kind == "anyof") applicability.kind = CleanupApplicabilityKind::AnyOf;
    else if (kind == "allof") applicability.kind = CleanupApplicabilityKind::AllOf;
    else if (kind == "not") applicability.kind = CleanupApplicabilityKind::Not;
    else throw Invalid("unsupported applicability kind: " + kind);

    switch (applicability.kind) {
        case CleanupApplicabilityKind::AnyRootExists:
            reader.allowOnly({"kind"});
            break;
        case CleanupApplicabilityKind::PathExists:
            reader.allowOnly({"kind", "template"});
            break;
        case CleanupApplicabilityKind::ApplicationInstalled:
            reader.allowOnly({"kind", "identifiers"});
            break;
        case CleanupApplicabilityKind::ExecutableAvailable:
            reader.allowOnly({"kind", "names"});
            break;
        case CleanupApplicabilityKind::ApplicationVersion:
            reader.allowOnly({"kind", "identifier", "minimum", "maximum_exclusive"});
            break;
        case CleanupApplicabilityKind::SystemVersion:
            reader.allowOnly({"kind", "minimum", "maximum_exclusive"});
            break;
        case CleanupApplicabilityKind::FileSystemIn:
        case CleanupApplicabilityKind::CapabilityAvailable:
        case CleanupApplicabilityKind::ProcessRunning:
            reader.allowOnly({"kind", "values"});
            break;
        case CleanupApplicabilityKind::AnyOf:
        case CleanupApplicabilityKind::AllOf:
            reader.allowOnly({"kind", "items"});
            break;
        case CleanupApplicabilityKind::Not:
            reader.allowOnly({"kind", "item"});
            break;
    }

    switch (applicability.kind) {
        case CleanupApplicabilityKind::AnyRootExists:
            break;
        case CleanupApplicabilityKind::PathExists:
            applicability.templatePath = reader.requireString("template");
            break;
        case CleanupApplicabilityKind::ApplicationInstalled:
            applicability.identifiers = reader.requireStrings("identifiers");
            break;
        case CleanupApplicabilityKind::ExecutableAvailable:
            applicability.names = reader.requireStrings("names");
            break;
        case CleanupApplicabilityKind::ApplicationVersion:
            applicability.identifiers.push_back(reader.requireString("identifier"));
            applicability.minimum = reader.optionalString("minimum").value_or("");
            applicability.maximumExclusive =
                reader.optionalString("maximum_exclusive").value_or("");
            break;
        case CleanupApplicabilityKind::SystemVersion:
            applicability.minimum = reader.optionalString("minimum").value_or("");
            applicability.maximumExclusive =
                reader.optionalString("maximum_exclusive").value_or("");
            break;
        case CleanupApplicabilityKind::FileSystemIn:
        case CleanupApplicabilityKind::CapabilityAvailable:
        case CleanupApplicabilityKind::ProcessRunning:
            applicability.values = reader.requireStrings("values");
            break;
        case CleanupApplicabilityKind::AnyOf:
        case CleanupApplicabilityKind::AllOf: {
            const toml::array& items = reader.requireArray("items");
            if (items.empty()) reader.fail("items", "must not be empty");
            for (const toml::node& item : items) {
                if (item.as_table() == nullptr) reader.fail("items", "must contain tables");
                applicability.items.push_back(parseApplicability(*item.as_table(), depth + 1));
            }
            break;
        }
        case CleanupApplicabilityKind::Not: {
            const toml::table& item = reader.requireTable("item");
            applicability.items.push_back(parseApplicability(item, depth + 1));
            break;
        }
    }
    return applicability;
}

CleanupVerification parseVerification(const toml::table& table, bool evidenceMayBeArray) {
    Reader reader(table, "verification");
    reader.allowOnly({"lifecycle", "evidence", "verified_at", "verified_platform", "references"});
    CleanupVerification verification;
    const std::string lifecycle = lower(reader.requireString("lifecycle"));
    const auto parsedLifecycle = lifecycleFrom(lifecycle);
    if (!parsedLifecycle) throw Invalid("unsupported verification lifecycle: " + lifecycle);
    verification.lifecycle = *parsedLifecycle;
    const toml::node* evidence = table.get("evidence");
    if (evidence == nullptr) {
        reader.fail("evidence", "is required");
    }
    if (const auto text = evidence->value<std::string>()) {
        verification.evidence = *text;
    } else if (evidenceMayBeArray) {
        const toml::array* items = evidence->as_array();
        if (items == nullptr) reader.fail("evidence", "must be a string or string array");
        std::ostringstream joined;
        for (std::size_t i = 0; i < items->size(); ++i) {
            const auto value = (*items)[i].value<std::string>();
            if (!value) reader.fail("evidence", "must contain strings");
            if (i != 0) joined << '\n';
            joined << *value;
        }
        verification.evidence = joined.str();
    } else {
        reader.fail("evidence", "must be a string");
    }
    if (verification.evidence.empty()) reader.fail("evidence", "must not be empty");
    verification.verifiedAt = reader.optionalString("verified_at").value_or("");
    verification.verifiedPlatform = reader.optionalString("verified_platform").value_or("");
    verification.references = reader.optionalStrings("references");
    return verification;
}

CleanupRule parseCleanupRule(const toml::table& table, const std::string& sourcePath) {
    Reader reader(table);
    reader.allowOnly({"id", "schema_version", "rule_version", "platform", "category", "risk",
                      "default_selected", "recommended_selected", "required_stopped_processes",
                      "applicability", "roots", "matcher", "execution", "verification"});
    CleanupRule rule;
    rule.sourcePath = sourcePath;
    rule.id = reader.requireString("id");
    if (!isSafeId(rule.id)) throw Invalid("cleanup rule has an invalid id");
    rule.title = humanize(rule.id);
    const auto schema = reader.optionalInt("schema_version");
    if (!schema || *schema != kCleanupSchemaVersion) {
        throw Invalid("cleanup rule must use schema_version 3");
    }
    rule.schemaVersion = kCleanupSchemaVersion;
    const auto version = reader.optionalInt("rule_version");
    if (!version || *version <= 0) throw Invalid("cleanup rule needs a positive rule_version");
    rule.ruleVersion = static_cast<std::uint32_t>(*version);
    rule.platform = reader.requireString("platform");
    if (!validPlatform(rule.platform)) throw Invalid("cleanup rule has an invalid platform");

    const std::string category = reader.requireString("category");
    const auto parsedCategory = categoryFrom(category);
    if (!parsedCategory) throw Invalid("cleanup rule has an invalid category");
    rule.category = *parsedCategory;
    const std::string risk = reader.requireString("risk");
    const auto parsedRisk = riskFrom(risk);
    if (!parsedRisk) throw Invalid("cleanup rule has an invalid risk");
    rule.risk = *parsedRisk;
    rule.defaultSelected = reader.optionalBool("default_selected", false);
    if (rule.defaultSelected && rule.risk != CleanupRisk::Safe) {
        throw Invalid("only safe rules may be selected by default");
    }
    rule.recommended = reader.optionalBool("recommended_selected", rule.defaultSelected);
    rule.requiredStoppedProcesses = reader.optionalStrings("required_stopped_processes");

    const toml::array& applicability = reader.requireArray("applicability");
    if (applicability.empty()) reader.fail("applicability", "must not be empty");
    for (const toml::node& item : applicability) {
        if (item.as_table() == nullptr) reader.fail("applicability", "must contain tables");
        rule.applicability.push_back(parseApplicability(*item.as_table()));
    }

    const toml::array& roots = reader.requireArray("roots");
    if (roots.empty() || roots.size() > kMaxRoots) {
        reader.fail("roots", "must contain 1-32 entries");
    }
    std::set<std::string> rootTemplates;
    for (const toml::node& item : roots) {
        if (item.as_table() == nullptr) reader.fail("roots", "must contain tables");
        Reader rootReader(*item.as_table(), "root");
        rootReader.allowOnly({"template", "kind", "child_names", "child_prefixes",
                              "include_all_children", "suffixes", "verified_rebuildable"});
        CleanupRoot root;
        root.templatePath = rootReader.requireString("template");
        validateRootTemplate(root.templatePath, rule.platform);
        if (!rootTemplates.insert(lower(root.templatePath)).second) {
            throw Invalid("cleanup rule contains a duplicate root");
        }
        const std::string kind = lower(rootReader.optionalString("kind").value_or("static"));
        if (kind == "static") root.kind = CleanupRootKind::Static;
        else if (kind == "childdirectories") root.kind = CleanupRootKind::ChildDirectories;
        else throw Invalid("unsupported root kind: " + kind);
        root.childNames = rootReader.optionalStrings("child_names");
        root.childPrefixes = rootReader.optionalStrings("child_prefixes");
        root.suffixes = rootReader.optionalStrings("suffixes");
        root.includeAllChildren = rootReader.optionalBool("include_all_children", false);
        root.verifiedRebuildable = rootReader.optionalBool("verified_rebuildable", false);
        if (root.kind == CleanupRootKind::ChildDirectories && !root.includeAllChildren &&
            root.childNames.empty() && root.childPrefixes.empty()) {
            throw Invalid("childDirectories root needs child filters");
        }
        rule.roots.push_back(std::move(root));
    }

    const toml::table& matcher = reader.requireTable("matcher");
    rule.matcher = parseMatcher(matcher);

    const toml::table& execution = reader.requireTable("execution");
    Reader executionReader(execution, "execution");
    executionReader.allowOnly({"kind", "requires_app_close"});
    const std::string action = lower(executionReader.requireString("kind"));
    if (action == "deletematchingcontents") rule.action = CleanupAction::DeleteMatchingContents;
    else if (action == "deletewholeroot") rule.action = CleanupAction::DeleteWholeRoot;
    else if (action == "systemcommand") {
        throw Invalid("systemCommand execution is not supported by the RivaDisk deleter");
    } else {
        throw Invalid("unsupported execution kind: " + action);
    }
    rule.execution.kind = rule.action;
    rule.execution.requiresAppClose = executionReader.optionalBool("requires_app_close", false);
    rule.requiresAppClose =
        rule.execution.requiresAppClose || !rule.requiredStoppedProcesses.empty();

    rule.verification = parseVerification(reader.requireTable("verification"), false);
    if (rule.verification.verifiedPlatform.empty()) {
        rule.verification.verifiedPlatform = rule.platform;
    }
    if (rule.verification.verifiedPlatform != rule.platform) {
        throw Invalid("verification platform does not match rule platform");
    }
    rule.verified = rule.verification.lifecycle == VerificationLifecycle::Verified ||
                    rule.verification.lifecycle == VerificationLifecycle::Stable;
    rule.description = rule.verification.evidence;
    return rule;
}

ProjectArtifactRule parseProjectArtifact(const toml::table& table, const std::string& sourcePath) {
    Reader reader(table);
    reader.allowOnly({"id", "schema_version", "rule_version", "platforms", "category", "risk",
                      "default_selected", "match", "artifacts", "verification"});
    ProjectArtifactRule rule;
    rule.sourcePath = sourcePath;
    rule.id = reader.requireString("id");
    if (!isSafeId(rule.id)) throw Invalid("project artifact rule has an invalid id");
    rule.title = humanize(rule.id);
    const auto schema = reader.optionalInt("schema_version");
    if (!schema || *schema != kProjectArtifactSchemaVersion) {
        throw Invalid("project artifact rule must use schema_version 1");
    }
    rule.schemaVersion = kProjectArtifactSchemaVersion;
    const auto version = reader.optionalInt("rule_version");
    if (!version || *version <= 0) throw Invalid("project artifact rule needs a positive rule_version");
    rule.ruleVersion = static_cast<std::uint32_t>(*version);
    rule.platforms = reader.requireStrings("platforms");
    for (const std::string& platform : rule.platforms) {
        if (!validPlatform(platform)) throw Invalid("invalid project artifact platform");
    }
    if (!categoryFrom(reader.requireString("category"))) {
        throw Invalid("project artifact rule has an invalid category");
    }
    rule.category = CleanupCategory::ProjectArtifacts;
    const auto parsedRisk = riskFrom(reader.requireString("risk"));
    if (!parsedRisk) throw Invalid("project artifact rule has an invalid risk");
    rule.risk = *parsedRisk;
    rule.defaultSelected = reader.optionalBool("default_selected", false);

    const toml::table& match = reader.requireTable("match");
    Reader matchReader(match, "match");
    matchReader.allowOnly({"file_names_any", "file_suffixes_any", "relative_paths_all",
                           "relative_paths_any"});
    rule.fileNamesAny = matchReader.optionalStrings("file_names_any");
    rule.fileSuffixesAny = matchReader.optionalStrings("file_suffixes_any");
    rule.relativePathsAll = matchReader.optionalStrings("relative_paths_all");
    rule.relativePathsAny = matchReader.optionalStrings("relative_paths_any");
    if (rule.fileNamesAny.empty() && rule.fileSuffixesAny.empty() &&
        rule.relativePathsAll.empty() && rule.relativePathsAny.empty()) {
        throw Invalid("project artifact rule has no match criteria");
    }

    const toml::array& artifacts = reader.requireArray("artifacts");
    if (artifacts.empty()) reader.fail("artifacts", "must not be empty");
    for (const toml::node& item : artifacts) {
        if (item.as_table() == nullptr) reader.fail("artifacts", "must contain tables");
        Reader artifactReader(*item.as_table(), "artifact");
        artifactReader.allowOnly({"kind", "path", "name", "max_depth"});
        ProjectArtifact artifact;
        const std::string kind = lower(artifactReader.requireString("kind"));
        if (kind == "relativedirectory") {
            artifact.kind = ProjectArtifactKind::RelativeDirectory;
            artifact.path = artifactReader.requireString("path");
        } else if (kind == "descendantdirectory") {
            artifact.kind = ProjectArtifactKind::DescendantDirectory;
            artifact.name = artifactReader.requireString("name");
            const auto maxDepth = artifactReader.optionalInt("max_depth");
            if (maxDepth && *maxDepth > 0) artifact.maxDepth = static_cast<std::uint32_t>(*maxDepth);
        } else {
            throw Invalid("unsupported project artifact kind: " + kind);
        }
        rule.artifacts.push_back(std::move(artifact));
    }
    rule.verification = parseVerification(reader.requireTable("verification"), true);
    rule.description = rule.verification.evidence;
    return rule;
}

void parseOne(RuleCatalog& catalog, const std::string& sourceName, const std::string& content,
              std::string_view platform) {
    toml::table table;
    try {
        table = toml::parse(content, sourceName);
    } catch (const toml::parse_error& error) {
        catalog.issues.push_back(
            RuleIssue{sourceName, std::string("TOML parse error: ") + std::string(error.description())});
        return;
    }
    try {
        const auto schema = Reader(table).optionalInt("schema_version");
        if (!schema) {
            catalog.issues.push_back(RuleIssue{sourceName, "missing schema_version"});
            return;
        }
        if (*schema == kCleanupSchemaVersion) {
            CleanupRule rule = parseCleanupRule(table, sourceName);
            if (platform.empty() || rule.platform == platform) {
                catalog.rules.push_back(std::move(rule));
            }
        } else if (*schema == kProjectArtifactSchemaVersion) {
            ProjectArtifactRule rule = parseProjectArtifact(table, sourceName);
            if (platform.empty() ||
                std::find(rule.platforms.begin(), rule.platforms.end(), platform) !=
                    rule.platforms.end()) {
                catalog.projectArtifacts.push_back(std::move(rule));
            }
        } else {
            throw Invalid("unsupported schema_version");
        }
    } catch (const std::exception& error) {
        catalog.issues.push_back(RuleIssue{sourceName, error.what()});
    }
}

}  // namespace

RuleCatalog RuleLoader::loadDirectory(const std::filesystem::path& directory,
                                      std::string_view platform) {
    RuleCatalog catalog;
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error)) {
        catalog.issues.push_back(RuleIssue{directory, "rules directory does not exist"});
        return catalog;
    }
    std::vector<std::filesystem::path> files;
    for (std::filesystem::recursive_directory_iterator iterator(
             directory, std::filesystem::directory_options::skip_permission_denied, error),
         end;
         iterator != end; iterator.increment(error)) {
        if (error) {
            catalog.issues.push_back(RuleIssue{iterator->path(), error.message()});
            error.clear();
            continue;
        }
        if (iterator->is_regular_file(error) && iterator->path().extension() == ".toml") {
            files.push_back(iterator->path());
        }
        error.clear();
    }
    std::sort(files.begin(), files.end());

    std::set<std::string> ids;
    for (const std::filesystem::path& file : files) {
        std::ifstream stream(file, std::ios::binary);
        if (!stream) {
            catalog.issues.push_back(RuleIssue{file, "could not open rule"});
            continue;
        }
        std::ostringstream content;
        content << stream.rdbuf();
        const std::size_t beforeRules = catalog.rules.size();
        const std::size_t beforeArtifacts = catalog.projectArtifacts.size();
        parseOne(catalog, file.string(), content.str(), platform);
        if (catalog.rules.size() == beforeRules &&
            catalog.projectArtifacts.size() == beforeArtifacts) {
            continue;
        }
        const std::string key = catalog.rules.size() > beforeRules
                                    ? catalog.rules.back().platform + "|" + catalog.rules.back().id
                                    : "project|" + catalog.projectArtifacts.back().id;
        if (!ids.insert(key).second) {
            catalog.issues.push_back(RuleIssue{file, "duplicate rule id: " + key});
            if (catalog.rules.size() > beforeRules) catalog.rules.pop_back();
            else catalog.projectArtifacts.pop_back();
        }
    }
    return catalog;
}

RuleCatalog RuleLoader::parseDocument(std::string_view sourceName, std::string_view content,
                                      std::string_view platform) {
    RuleCatalog catalog;
    parseOne(catalog, std::string(sourceName), std::string(content), platform);
    return catalog;
}

std::filesystem::path RuleLoader::defaultRulesDirectory() {
    if (const char* overridePath = std::getenv("RIVADISK_RULES_DIR");
        overridePath != nullptr && *overridePath != '\0') {
        return std::filesystem::path(overridePath);
    }
#ifdef RIVADISK_RULES_DIR
    return std::filesystem::path(RIVADISK_RULES_DIR);
#else
    return std::filesystem::path("rules");
#endif
}

}  // namespace rivadisk
