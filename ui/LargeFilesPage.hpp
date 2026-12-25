// RivaDisk - GPLv3 - see LICENSE
// Large Files page: sortable/filterable Top-N view over the latest scan.

#pragma once

#include <QWidget>

#include "ui/AiExplainer.hpp"

class QComboBox;
class QLabel;
class QPoint;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace rivadisk {
class ISystemUtils;
}

namespace rivadisk::ui {

class ScanStore;

class LargeFilesPage final : public QWidget {
    Q_OBJECT

public:
    explicit LargeFilesPage(ISystemUtils* systemUtils, ScanStore* store,
                            QWidget* parent = nullptr);

signals:
    void scanRequested();
    void explainRequested(const rivadisk::ui::AiExplainContext& context);

private slots:
    void rebuild();
    void openSelected();
    void copySelectedPath();
    void showContextMenu(const QPoint& position);
    void explainSelected();

private:
    void fillTable();
    [[nodiscard]] QString selectedPath() const;
    [[nodiscard]] bool openPath(const QString& path);

    ISystemUtils* m_systemUtils = nullptr;
    ScanStore* m_store = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_category = nullptr;
    QComboBox* m_minSize = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_scanNow = nullptr;
    QPushButton* m_explain = nullptr;
};

}  // namespace rivadisk::ui
