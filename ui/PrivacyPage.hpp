// RivaDisk - GPLv3 - see LICENSE
// Privacy categories: browser cache/history/cookies and recent files, with a
// close-browser warning and Trash-first cleanup.

#pragma once
#include <cstdint>
#include <vector>

#include <QFutureWatcher>
#include <QWidget>

#include "core/PrivacyTypes.hpp"

class QCheckBox;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace rivadisk {
class IPrivacyCleaner;
}

namespace rivadisk::ui {

class PrivacyPage final : public QWidget {
    Q_OBJECT

public:
    explicit PrivacyPage(IPrivacyCleaner* cleaner, QWidget* parent = nullptr);
    ~PrivacyPage() override;

public slots:
    void startScan();
    void cleanSelected();

signals:
    void privacyScanFinished(bool ok);

private slots:
    void onScanFinished();
    void onCleanFinished();

private:
    void populate();
    void updateSummary();
    [[nodiscard]] std::vector<PrivacyItem> selectedItems() const;
    [[nodiscard]] std::uint32_t categories() const;

    IPrivacyCleaner* m_cleaner = nullptr;
    QCheckBox* m_cache = nullptr;
    QCheckBox* m_history = nullptr;
    QCheckBox* m_cookies = nullptr;
    QCheckBox* m_recent = nullptr;
    QCheckBox* m_permanent = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_scan = nullptr;
    QPushButton* m_clean = nullptr;
    QTreeWidget* m_tree = nullptr;
    QFutureWatcher<PrivacyScanResult> m_scanWatcher;
    QFutureWatcher<PrivacyCleanResult> m_cleanWatcher;
    PrivacyScanResult m_result;
    bool m_busy = false;
};

}  // namespace rivadisk::ui
