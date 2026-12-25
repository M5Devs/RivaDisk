// RivaDisk - GPLv3 - see LICENSE
// Installed-application inventory plus app-data leftover scanning. Removal of
// leftovers is Trash-first; package uninstallation itself remains explicit and
// outside this page's automatic path.

#pragma once
#include <vector>

#include <QFutureWatcher>
#include <QWidget>

#include "core/AppTypes.hpp"

class QLabel;
class QPushButton;
class QTableWidget;
class QTreeWidget;

namespace rivadisk {
class IAppManager;
class ITrashService;
class ISystemUtils;
}

namespace rivadisk::ui {

class UninstallerPage final : public QWidget {
    Q_OBJECT

public:
    UninstallerPage(IAppManager* apps, ITrashService* trash, ISystemUtils* systemUtils,
                    QWidget* parent = nullptr);
    ~UninstallerPage() override;

public slots:
    void refreshApps();
    void scanLeftovers();
    void moveSelectedToTrash();
    void openSelectedApp();

signals:
    void inventoryFinished(bool ok);

private slots:
    void onAppsFinished();
    void onLeftoversFinished();

private:
    void setBusy(bool busy);
    void updateStatus();
    [[nodiscard]] std::vector<AppLeftover> selectedLeftovers() const;
    [[nodiscard]] std::vector<InstalledApp> selectedApps() const;

    IAppManager* m_apps = nullptr;
    ITrashService* m_trash = nullptr;
    ISystemUtils* m_systemUtils = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_summary = nullptr;
    QPushButton* m_refresh = nullptr;
    QPushButton* m_scan = nullptr;
    QPushButton* m_trashButton = nullptr;
    QPushButton* m_openButton = nullptr;
    QTableWidget* m_appTable = nullptr;
    QTreeWidget* m_leftovers = nullptr;
    QFutureWatcher<AppInventoryResult> m_appWatcher;
    QFutureWatcher<AppLeftoverScanResult> m_leftoverWatcher;
    std::vector<InstalledApp> m_allApps;
    std::vector<AppLeftover> m_allLeftovers;
    bool m_busy = false;
    bool m_populating = false;
};

}  // namespace rivadisk::ui
