// RivaDisk - GPLv3 - see LICENSE
// Startup entry manager: enumerate and toggle per-user autostart, systemd user
// units, registry Run keys and LaunchAgents.

#pragma once
#include <vector>

#include <QFutureWatcher>
#include <QWidget>

#include "core/StartupTypes.hpp"

class QLabel;
class QPushButton;
class QTableWidget;

namespace rivadisk {
class IStartupManager;
}

namespace rivadisk::ui {

class StartupPage final : public QWidget {
    Q_OBJECT

public:
    explicit StartupPage(IStartupManager* manager, QWidget* parent = nullptr);
    ~StartupPage() override;

public slots:
    void refresh();

signals:
    void startupListed(bool ok);

private slots:
    void onFinished();
    void onItemChanged(int row, int column);

private:
    void populate();
    void setBusy(bool busy);

    IStartupManager* m_manager = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_refresh = nullptr;
    QFutureWatcher<StartupListResult> m_watcher;
    std::vector<StartupEntry> m_entries;
    bool m_busy = false;
    bool m_populating = false;
};

}  // namespace rivadisk::ui
