// RivaDisk - GPLv3 - see LICENSE

#include "ui/Sidebar.hpp"

#include <QButtonGroup>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/ApplicationInfo.hpp"

namespace rivadisk::ui {
namespace {

QString versionLine() {
    return QStringLiteral("v%1  ·  GPLv3")
        .arg(QString::fromUtf8(kApplicationVersion.data(),
                               static_cast<int>(kApplicationVersion.size())));
}

}  // namespace

Sidebar::Sidebar(QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("sidebar"));
    setFixedWidth(236);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 18, 12, 12);
    layout->setSpacing(2);

    auto* brand = new QLabel(QString::fromUtf8(kApplicationName.data(),
                                               static_cast<int>(kApplicationName.size())));
    brand->setObjectName(QStringLiteral("brandTitle"));
    layout->addWidget(brand);

    auto* subtitle = new QLabel(tr("Disk analyzer & deep cleaner"));
    subtitle->setObjectName(QStringLiteral("brandSubtitle"));
    layout->addWidget(subtitle);

    layout->addSpacing(10);

    m_body = new QVBoxLayout();
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(1);
    layout->addLayout(m_body);

    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);

    addGroup(tr("STORAGE"), {
        {QStringLiteral("analysis"), tr("Space Analysis"), QStringLiteral("▦")},
        {QStringLiteral("cleanup"), tr("Deep Cleanup"), QStringLiteral("◍")},
        {QStringLiteral("large-files"), tr("Large Files"), QStringLiteral("≡")},
        {QStringLiteral("duplicates"), tr("Duplicate Files"), QStringLiteral("▣")},
    });
    addGroup(tr("PRIVACY"), {
        {QStringLiteral("privacy"), tr("Privacy Cleanup"), QStringLiteral("◈")},
    });
    addGroup(tr("SYSTEM"), {
        {QStringLiteral("uninstall"), tr("Uninstaller"), QStringLiteral("✕")},
        {QStringLiteral("startup"), tr("Startup Items"), QStringLiteral("↑")},
        {QStringLiteral("optimize"), tr("Optimization"), QStringLiteral("⚙")},
        {QStringLiteral("maintenance"), tr("Maintenance"), QStringLiteral("+")},
    });

    layout->addStretch(1);

    addGroup(QString(), {
        {QStringLiteral("history"), tr("History"), QStringLiteral("↺")},
        {QStringLiteral("settings"), tr("Settings"), QStringLiteral("⚙")},
    });

    auto* version = new QLabel(versionLine());
    version->setObjectName(QStringLiteral("versionLabel"));
    layout->addWidget(version);
}

QPushButton* Sidebar::addNavButton(const NavEntry& entry) {
    auto* button = new QPushButton(
        QStringLiteral("%1   %2").arg(entry.glyph, entry.label));
    button->setObjectName(QStringLiteral("navButton"));
    button->setCheckable(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setProperty("pageId", entry.id);
    button->setToolTip(entry.label);

    const QString pageId = entry.id;
    connect(button, &QPushButton::clicked, this, [this, pageId] { emit pageSelected(pageId); });

    m_group->addButton(button);
    m_body->addWidget(button);
    return button;
}

void Sidebar::addGroup(const QString& title, const QList<NavEntry>& entries) {
    if (!title.isEmpty()) {
        auto* label = new QLabel(title);
        label->setObjectName(QStringLiteral("navGroupLabel"));
        m_body->addWidget(label);
    }
    for (const NavEntry& entry : entries) {
        addNavButton(entry);
    }
    m_body->addSpacing(8);
}

void Sidebar::setCurrentPage(const QString& pageId) {
    const QList<QAbstractButton*> buttons = m_group->buttons();
    for (QAbstractButton* button : buttons) {
        if (button->property("pageId").toString() == pageId) {
            button->setChecked(true);
            return;
        }
    }
}

}  // namespace rivadisk::ui
