// RivaDisk - GPLv3 - see LICENSE
// Honest "not built yet" page: states the milestone that will deliver the
// feature instead of showing fake controls.

#pragma once

#include <QStringList>
#include <QWidget>

namespace rivadisk::ui {

class PlaceholderPage final : public QWidget {
    Q_OBJECT

public:
    PlaceholderPage(const QString& title, const QString& subtitle, const QString& milestone,
                    const QStringList& plannedItems, QWidget* parent = nullptr);
};

}  // namespace rivadisk::ui
