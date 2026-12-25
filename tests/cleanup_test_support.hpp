// RivaDisk - GPLv3 - see LICENSE
// Shared fakes for M4 core tests. These test real loader/evaluator/engine code;
// only the host inventory and the trash sink are substituted.

#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/ISystemUtils.hpp"
#include "core/ITrashService.hpp"

namespace rivadisk::test {

class TestSystemUtils final : public ISystemUtils {
public:
    TestSystemUtils(std::filesystem::path home, std::filesystem::path temp)
        : m_home(std::move(home)), m_temp(std::move(temp)) {}

    [[nodiscard]] std::string_view backendName() const noexcept override { return "test"; }
    [[nodiscard]] SystemCapabilities capabilities() const override {
        SystemCapabilities caps;
        caps.osName = "TestOS";
        caps.osVersion = "1.0";
        caps.architecture = "test";
        caps.posixSyscalls = true;
        return caps;
    }
    [[nodiscard]] std::vector<VolumeInfo> volumes() const override { return {}; }
    [[nodiscard]] std::filesystem::path homeDirectory() const override { return m_home; }
    [[nodiscard]] std::filesystem::path tempDirectory() const override { return m_temp; }
    [[nodiscard]] bool isElevated() const noexcept override { return false; }
    [[nodiscard]] bool openInFileManager(const std::filesystem::path&) const override {
        return false;
    }
    [[nodiscard]] std::filesystem::path resolvePathTemplate(std::string_view tmpl) const override {
        std::string text(tmpl);
        const std::vector<std::pair<std::string, std::filesystem::path>> variables{
            {"${home}", m_home},
            {"${temp}", m_temp},
            {"${user_cache}", m_home / ".cache"},
            {"${user_config}", m_home / ".config"},
            {"${user_data}", m_home / ".local" / "share"},
            {"${user_state}", m_home / ".local" / "state"},
        };
        for (const auto& [name, value] : variables) {
            const std::size_t position = text.find(name);
            if (position != std::string::npos) {
                text.replace(position, name.size(), value.string());
            }
        }
        if (text.find("${") != std::string::npos) return {};
        return std::filesystem::path(text);
    }

private:
    std::filesystem::path m_home;
    std::filesystem::path m_temp;
};

class TestTrash final : public ITrashService {
public:
    explicit TestTrash(bool available = true) : m_available(available) {}

    [[nodiscard]] bool isAvailable() const noexcept override { return m_available; }
    bool moveToTrash(const std::filesystem::path& path, std::string* error = nullptr) override {
        if (!m_available) {
            if (error != nullptr) *error = "test trash unavailable";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::is_directory(path, ec)) {
            std::filesystem::remove_all(path, ec);
        } else {
            std::filesystem::remove(path, ec);
        }
        if (ec) {
            if (error != nullptr) *error = ec.message();
            return false;
        }
        moved.push_back(path);
        return true;
    }

    bool m_available = true;
    std::vector<std::filesystem::path> moved;
};

inline std::string fixtureRule(std::string_view rootTemplate,
                               std::string_view matcher =
                                   "{ kind = \"all\" }",
                               std::string_view action = "deleteMatchingContents") {
    return std::string(R"TOML(
id = "test.fixture"
schema_version = 3
rule_version = 1
platform = "linux"
category = "system"
risk = "safe"
default_selected = true
required_stopped_processes = []

[[applicability]]
kind = "anyRootExists"

[[roots]]
template = ")TOML") +
           std::string(rootTemplate) + R"TOML("

[matcher]
kind = "allOf"
items = [
  )TOML" +
           std::string(matcher) + R"TOML(,
]
[execution]
kind = ")TOML" +
           std::string(action) + R"TOML("
requires_app_close = false

[verification]
lifecycle = "verified"
evidence = "Test fixture with a documented rebuild path."
verified_at = "2026-12-25"
verified_platform = "linux"
references = ["https://example.com/fixture"]
)TOML";
}

}  // namespace rivadisk::test
