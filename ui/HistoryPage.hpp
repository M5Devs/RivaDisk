// RivaDisk - GPLv3 - see LICENSE
// Action history: scans, cleanups and maintenance actions stored in a local
// append-only JSONL log.

#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

namespace rivadisk {
class HistoryLog;
class ISystemUtils;
}

namespace rivadisk::ui {

class HistoryPage final : public QWidget {
    Q_OBJECT

public:
    HistoryPage(HistoryLog* log, ISystemUtils* systemUtils, QWidget* parent = nullptr);

public slots:
    void refresh();

private slots:
    void clearLog();
    void openLogFolder();

private:
    HistoryLog* m_log = nullptr;
    ISystemUtils* m_systemUtils = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_refresh = nullptr;
    QPushButton* m_clear = nullptr;
    QPushButton* m_openFolder = nullptr;
};

}  // namespace rivadisk::ui
