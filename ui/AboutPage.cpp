// RivaDisk - GPLv3 - see LICENSE

#include "ui/AboutPage.hpp"

#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <QtGlobal>

#include "core/ApplicationInfo.hpp"
#include "core/Paths.hpp"

namespace rivadisk::ui {
namespace {

QString utf8(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

QFrame* makeCard() {
    auto* card = new QFrame();
    card->setObjectName(QStringLiteral("card"));
    return card;
}

QFormLayout* cardLayout(QFrame* card, const QString& title) {
    auto* outer = new QVBoxLayout(card);
    outer->setContentsMargins(18, 16, 18, 16);
    outer->setSpacing(8);

    auto* heading = new QLabel(title);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    outer->addWidget(heading);

    auto* form = new QFormLayout();
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(7);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);
    outer->addLayout(form);
    outer->addStretch(1);
    return form;
}

void addRow(QFormLayout* form, const QString& label, const QString& value) {
    auto* key = new QLabel(label);
    key->setObjectName(QStringLiteral("muted"));
    auto* wrapped = new QLabel(value);
    wrapped->setWordWrap(true);
    wrapped->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(key, wrapped);
}

}  // namespace

AboutPage::AboutPage(const IPlatformFactory* factory, const ISystemUtils* systemUtils,
                     QWidget* parent)
    : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(12);

    auto* heading = new QLabel(tr("Settings & About"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);

    auto* subtitle = new QLabel(tr("Backend selection is compile-time: the platform library picked by "
                                   "CMake is the only implementation linked into this binary."));
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    layout->addWidget(subtitle);

    auto* columns = new QGridLayout();
    columns->setHorizontalSpacing(12);
    columns->setVerticalSpacing(12);

    const SystemCapabilities caps = systemUtils->capabilities();

    auto* backendCard = makeCard();
    auto* backendForm = cardLayout(backendCard, tr("Platform backend"));
    addRow(backendForm, tr("Backend id"), utf8(factory->backendId()));
    addRow(backendForm, tr("Display name"), utf8(factory->displayName()));
    addRow(backendForm, tr("Operating system"),
           QStringLiteral("%1 %2").arg(QString::fromStdString(caps.osName),
                                       QString::fromStdString(caps.osVersion)));
    addRow(backendForm, tr("Architecture"), QString::fromStdString(caps.architecture));
    addRow(backendForm, tr("Privilege level"),
           systemUtils->isElevated() ? tr("elevated (administrator/root)")
                                     : tr("standard user"));

    auto* capabilityCard = makeCard();
    auto* capabilityForm = cardLayout(capabilityCard, tr("Capabilities"));
    addRow(capabilityForm, tr("MFT / USN scanning"), yesNo(caps.mftScanning));
    addRow(capabilityForm, tr("POSIX syscall scanning"), yesNo(caps.posixSyscalls));
    addRow(capabilityForm, tr("Privilege elevation"), yesNo(caps.privilegeElevation));
    addRow(capabilityForm, tr("Startup management"), yesNo(caps.startupManagement));
    addRow(capabilityForm, tr("Application uninstall"), yesNo(caps.applicationUninstall));
    addRow(capabilityForm, tr("Privacy cleanup"), yesNo(caps.privacyCleanup));
    addRow(capabilityForm, tr("Package inventory"), yesNo(caps.packageInventory));
    addRow(capabilityForm, tr("Rules directory"),
           QString::fromStdString(rulesDirectory().string()));

    auto* aboutCard = makeCard();
    auto* aboutForm = cardLayout(aboutCard, tr("License & credits"));
    addRow(aboutForm, tr("Application"),
           QStringLiteral("%1 %2").arg(utf8(kApplicationName), utf8(kApplicationVersion)));
    addRow(aboutForm, tr("License"), utf8(kApplicationLicense));
    addRow(aboutForm, tr("Qt runtime"), QString::fromLatin1(qVersion()));
    addRow(aboutForm, tr("Upstream inspiration"),
           QStringLiteral("%1 — %2").arg(utf8(kUpstreamProject), utf8(kUpstreamUrl)));
    addRow(aboutForm, tr("Data sources"),
           tr("Volume, home and privilege data are read locally; nothing is uploaded."));

    columns->addWidget(backendCard, 0, 0);
    columns->addWidget(capabilityCard, 0, 1);
    columns->addWidget(aboutCard, 1, 0, 1, 2);
    columns->setColumnStretch(0, 1);
    columns->setColumnStretch(1, 1);

    layout->addLayout(columns);
    layout->addStretch(1);
}

QString AboutPage::yesNo(bool value) {
    return value ? tr("available") : tr("not yet implemented");
}

}  // namespace rivadisk::ui
