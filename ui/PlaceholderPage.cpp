// RivaDisk - GPLv3 - see LICENSE

#include "ui/PlaceholderPage.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace rivadisk::ui {
namespace {

QLabel* wrappedLabel(const QString& text, const char* objectName) {
    auto* label = new QLabel(text);
    label->setWordWrap(true);
    label->setObjectName(QString::fromLatin1(objectName));
    return label;
}

}  // namespace

PlaceholderPage::PlaceholderPage(const QString& title, const QString& subtitle,
                                 const QString& milestone, const QStringList& plannedItems,
                                 QWidget* parent)
    : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(10);

    auto* titleRow = new QHBoxLayout();
    auto* heading = new QLabel(title);
    heading->setObjectName(QStringLiteral("pageTitle"));
    titleRow->addWidget(heading);
    titleRow->addStretch(1);

    auto* badge = new QLabel(milestone);
    badge->setObjectName(QStringLiteral("milestoneBadge"));
    titleRow->addWidget(badge, 0, Qt::AlignVCenter);
    layout->addLayout(titleRow);

    layout->addWidget(wrappedLabel(subtitle, "pageSubtitle"));

    auto* card = new QFrame();
    card->setObjectName(QStringLiteral("card"));
    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(18, 16, 18, 16);
    cardLayout->setSpacing(8);

    auto* plannedTitle = new QLabel(tr("Planned scope"));
    plannedTitle->setObjectName(QStringLiteral("sectionTitle"));
    cardLayout->addWidget(plannedTitle);

    for (const QString& item : plannedItems) {
        cardLayout->addWidget(wrappedLabel(QStringLiteral("•  %1").arg(item), "muted"));
    }

    layout->addWidget(card);
    layout->addStretch(1);
}

}  // namespace rivadisk::ui
