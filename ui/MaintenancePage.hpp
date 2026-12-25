// RivaDisk - GPLv3 - see LICENSE
// Host diagnostics and safe maintenance actions. Every action is local, named
// explicitly and recorded in the action history.

#pragma once

#include <QWidget>

#include <filesystem>

#include "core/HistoryLog.hpp"

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace rivadisk {
class HistoryLog;
class ITrashService;
class ISystemUtils;
}

namespace rivadisk::ui {

class MaintenancePage final : public QWidget {
    Q_OBJECT

public:
    MaintenancePage(ISystemUtils* systemUtils, ITrashService* trash, HistoryLog* history,
                    QWidget* parent = nullptr);

public slots:
    void refresh();

private slots:
    void openTrash();
    void openAppData();
    void openRules();
    void exportDiagnostics();

private:
    void record(HistoryAction action, const QString& title, const QString& detail,
                const std::filesystem::path& path, bool ok);

    ISystemUtils* m_systemUtils = nullptr;
    ITrashService* m_trash = nullptr;
    HistoryLog* m_history = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_os = nullptr;
    QLabel* m_backend = nullptr;
    QLabel* m_home = nullptr;
    QLabel* m_temp = nullptr;
    QLabel* m_appData = nullptr;
    QLabel* m_rules = nullptr;
    QLabel* m_trashPath = nullptr;
    QPlainTextEdit* m_diagnostics = nullptr;
    QTableWidget* m_volumes = nullptr;
    QPushButton* m_refresh = nullptr;
    QPushButton* m_openTrash = nullptr;
    QPushButton* m_openAppData = nullptr;
    QPushButton* m_openRules = nullptr;
    QPushButton* m_export = nullptr;
};

}  // namespace rivadisk::ui
