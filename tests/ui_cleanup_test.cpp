// RivaDisk - GPLv3 - see LICENSE
// Deep Cleanup page integration: rule metadata, asynchronous measurement,
// grouped tree population and a captured page for visual inspection.

#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPushButton>
#include <QThread>
#include <QTreeWidget>

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "core/ICleanupEngine.hpp"
#include "core/IPlatformFactory.hpp"
#include "cleanup_test_support.hpp"
#include "ui/CleanupPage.hpp"
#include "ui/MainWindow.hpp"
#include "ui/Theme.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

class FakeCleanupEngine final : public rivadisk::ICleanupEngine {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override { return "test/cleanup"; }

    [[nodiscard]] std::vector<rivadisk::CleanupRule> loadRules() const override {
        rivadisk::CleanupRule rule;
        rule.id = "test.fixture";
        rule.title = "Fixture cache";
        rule.platform = "linux";
        rule.category = rivadisk::CleanupCategory::Development;
        rule.risk = rivadisk::CleanupRisk::Safe;
        rule.recommended = true;
        rule.verified = true;
        rule.verification.lifecycle = rivadisk::VerificationLifecycle::Verified;
        rule.verification.verifiedAt = "2026-12-25";
        rule.verification.evidence = "Test evidence for the UI.";
        rule.verification.references = {"https://example.com"};
        rivadisk::CleanupRoot root;
        root.templatePath = "${temp}/fixture";
        rule.roots.push_back(root);
        return {rule};
    }

    [[nodiscard]] std::vector<rivadisk::ProjectArtifactRule> loadProjectArtifactRules() const override {
        rivadisk::ProjectArtifactRule rule;
        rule.id = "project.fixture";
        rule.title = "Project fixture";
        rule.platforms = {"linux"};
        return {rule};
    }

    [[nodiscard]] rivadisk::CleanupScanResult scanRules(
        const std::vector<rivadisk::CleanupRule>& rules,
        const ProgressCallback&) override {
        rivadisk::CleanupScanResult result;
        result.ok = true;
        if (!rules.empty()) {
            rivadisk::CleanupItem item;
            item.rule = rules.front();
            item.root = "/tmp/rivadisk-fixture";
            item.bytes = 1024;
            item.fileCount = 3;
            item.risk = rivadisk::CleanupRisk::Safe;
            item.category = rivadisk::CleanupCategory::Development;
            item.selected = true;
            result.items.push_back(item);
            result.totalBytes = 1024;
            result.totalFiles = 3;
        }
        return result;
    }

    [[nodiscard]] rivadisk::CleanupOutcome executeCleanup(
        const rivadisk::CleanupRequest& request,
        const ProgressCallback&) override {
        rivadisk::CleanupOutcome outcome;
        outcome.dryRun = request.dryRun;
        outcome.ok = true;
        outcome.releasedBytes = 1024;
        return outcome;
    }

    void requestCancel() override {}
};

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setStyleSheet(rivadisk::ui::applicationStyleSheet());
    const auto fixture = std::filesystem::temp_directory_path() / "rivadisk-ui-cleanup-home";
    std::filesystem::create_directories(fixture);
    rivadisk::test::TestSystemUtils systemUtils(fixture, fixture);

    FakeCleanupEngine engine;
    rivadisk::ui::CleanupPage page(&engine, &systemUtils);
    page.resize(1120, 760);
    page.show();
    app.processEvents();

    auto* scanButton = page.findChild<QPushButton*>();
    bool foundScan = false;
    for (QPushButton* button : page.findChildren<QPushButton*>()) {
        if (button->text().contains("Scan")) {
            foundScan = true;
            scanButton = button;
            break;
        }
    }
    check(foundScan, "scan button exists");
    if (scanButton != nullptr) {
        scanButton->click();
    } else {
        page.startScan();
    }
    QElapsedTimer timer;
    timer.start();
    auto* tree = page.findChild<QTreeWidget*>();
    check(tree != nullptr, "tree exists");
    while (timer.elapsed() < 3000) {
        app.processEvents();
        if (tree != nullptr && tree->topLevelItemCount() > 0) break;
        QThread::msleep(10);
    }
    check(tree != nullptr && tree->topLevelItemCount() > 0, "measured rule group appears");
    if (tree != nullptr && tree->topLevelItemCount() > 0) {
        check(tree->topLevelItem(0)->childCount() == 1, "rule row appears");
    }
    const QString imagePath = QStringLiteral("/tmp/rivadisk-cleanup-page.png");
    check(page.grab().save(imagePath), "cleanup page screenshot saved");
    page.close();

    auto factory = rivadisk::createPlatformFactory();
    check(factory != nullptr, "platform factory for shell");
    if (factory != nullptr) {
        rivadisk::ui::MainWindow window(std::move(factory));
        window.show();
        app.processEvents();
        bool clicked = false;
        for (QPushButton* button : window.findChildren<QPushButton*>()) {
            if (button->text().contains(QStringLiteral("Deep Cleanup"))) {
                button->click();
                clicked = true;
                break;
            }
        }
        check(clicked, "sidebar opens Deep Cleanup");
        app.processEvents();
        check(window.grab().save(QStringLiteral("/tmp/rivadisk-main-cleanup.png")),
              "shell cleanup screenshot saved");

        const struct {
            const char* label;
            const char* path;
        } pages[] = {
            {"Duplicate Files", "/tmp/rivadisk-m5-duplicates.png"},
            {"Uninstaller", "/tmp/rivadisk-m5-uninstaller.png"},
            {"Startup Items", "/tmp/rivadisk-m5-startup.png"},
            {"Privacy Cleanup", "/tmp/rivadisk-m5-privacy.png"},
            {"History", "/tmp/rivadisk-m6-history.png"},
            {"Maintenance", "/tmp/rivadisk-m6-maintenance.png"},
            {"Settings", "/tmp/rivadisk-m6-settings.png"},
        };
        for (const auto& pageEntry : pages) {
            bool opened = false;
            for (QPushButton* button : window.findChildren<QPushButton*>()) {
                if (button->text().contains(QString::fromUtf8(pageEntry.label))) {
                    button->click();
                    opened = true;
                    break;
                }
            }
            check(opened, pageEntry.label);
            app.processEvents();
            check(window.grab().save(QString::fromUtf8(pageEntry.path)), pageEntry.path);
        }
        window.close();
    }

    std::error_code error;
    std::filesystem::remove_all(fixture, error);
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ui_cleanup: all checks passed\n";
    return 0;
}
