// RivaDisk - GPLv3 - see LICENSE
// Fixed navigation rail: brand block, grouped pages, footer items. Emits a
// stable page id; MainWindow owns the stack and decides what each id shows.

#pragma once

#include <QFrame>
#include <QList>
#include <QString>

class QButtonGroup;
class QPushButton;
class QVBoxLayout;

namespace rivadisk::ui {

class Sidebar final : public QFrame {
    Q_OBJECT

public:
    explicit Sidebar(QWidget* parent = nullptr);

    void setCurrentPage(const QString& pageId);

signals:
    void pageSelected(const QString& pageId);

private:
    struct NavEntry {
        QString id;
        QString label;
        QString glyph;
    };

    QPushButton* addNavButton(const NavEntry& entry);
    void addGroup(const QString& title, const QList<NavEntry>& entries);

    QVBoxLayout* m_body = nullptr;
    QButtonGroup* m_group = nullptr;
};

}  // namespace rivadisk::ui
