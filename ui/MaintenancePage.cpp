// RivaDisk - GPLv3 - see LICENSE

#include "ui/MaintenancePage.hpp"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <sstream>

#include "core/ApplicationInfo.hpp"
#include "core/Formatting.hpp"
#include "core/HistoryLog.hpp"
#include "core/ISystemUtils.hpp"
#include "core/ITrashService.hpp"
#include "core/Paths.hpp"

namespace rivadisk::ui {
namespace {

QFrame* makeCard() {
    auto* card = new QFrame();
    card->setObjectName(QStringLiteral("card"));
    return card;
}

QString bytesText(ByteCount bytes) {
    return QString::fromStdString(formatByteCount(bytes));
}

}  // namespace

MaintenancePage::MaintenancePage(ISystemUtils* systemUtils, ITrashService* trash,
                                 HistoryLog* history, QWidget* parent)
    : QWidget(parent), m_systemUtils(systemUtils), m_trash(trash), m_history(history) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(10);

    auto* heading = new QLabel(tr("Maintenance & System Info"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);

    auto* subtitle = new QLabel(
        tr("Host diagnostics and a small set of safe, local maintenance actions. RivaDisk does "
           "not run shell commands or change system settings from this page."));
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    layout->addWidget(subtitle);

    auto* toolbar = makeCard();
    auto* toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(12, 10, 12, 10);
    toolbarLayout->setSpacing(8);
    m_refresh = new QPushButton(tr("Refresh mounts & info"));
    m_refresh->setObjectName(QStringLiteral("primaryButton"));
    toolbarLayout->addWidget(m_refresh);
    m_openTrash = new QPushButton(tr("Open Trash"));
    m_openTrash->setObjectName(QStringLiteral("ghostButton"));
    toolbarLayout->addWidget(m_openTrash);
    m_openAppData = new QPushButton(tr("Open app data"));
    m_openAppData->setObjectName(QStringLiteral("ghostButton"));
    toolbarLayout->addWidget(m_openAppData);
    m_openRules = new QPushButton(tr("Open rules folder"));
    m_openRules->setObjectName(QStringLiteral("ghostButton"));
    toolbarLayout->addWidget(m_openRules);
    toolbarLayout->addStretch(1);
    m_export = new QPushButton(tr("Export diagnostics…"));
    m_export->setObjectName(QStringLiteral("ghostButton"));
    toolbarLayout->addWidget(m_export);
    layout->addWidget(toolbar);

    m_status = new QLabel();
    m_status->setObjectName(QStringLiteral("muted"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto* columns = new QHBoxLayout();
    columns->setSpacing(12);

    auto* infoCard = makeCard();
    auto* infoForm = new QFormLayout(infoCard);
    infoForm->setContentsMargins(16, 14, 16, 14);
    infoForm->setHorizontalSpacing(18);
    infoForm->setVerticalSpacing(6);
    m_os = new QLabel();
    m_backend = new QLabel();
    m_home = new QLabel();
    m_temp = new QLabel();
    m_appData = new QLabel();
    m_rules = new QLabel();
    m_trashPath = new QLabel();
    for (QLabel* label : {m_os, m_backend, m_home, m_temp, m_appData, m_rules, m_trashPath}) {
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
    infoForm->addRow(tr("Operating system"), m_os);
    infoForm->addRow(tr("Backend"), m_backend);
    infoForm->addRow(tr("Home"), m_home);
    infoForm->addRow(tr("Temp"), m_temp);
    infoForm->addRow(tr("App data"), m_appData);
    infoForm->addRow(tr("Rules"), m_rules);
    infoForm->addRow(tr("Trash"), m_trashPath);
    columns->addWidget(infoCard, 1);

    auto* volumesCard = makeCard();
    auto* volumesLayout = new QVBoxLayout(volumesCard);
    volumesLayout->setContentsMargins(10, 10, 10, 10);
    auto* volumesTitle = new QLabel(tr("Mounted volumes"));
    volumesTitle->setObjectName(QStringLiteral("sectionTitle"));
    volumesLayout->addWidget(volumesTitle);
    m_volumes = new QTableWidget(0, 5);
    m_volumes->setHorizontalHeaderLabels(
        {tr("Mount"), tr("Filesystem"), tr("Total"), tr("Free"), tr("Device")});
    m_volumes->setAlternatingRowColors(true);
    m_volumes->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_volumes->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_volumes->verticalHeader()->setVisible(false);
    m_volumes->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_volumes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_volumes->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_volumes->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_volumes->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_volumes->horizontalHeader()->resizeSection(1, 90);
    m_volumes->horizontalHeader()->resizeSection(2, 92);
    m_volumes->horizontalHeader()->resizeSection(3, 92);
    volumesLayout->addWidget(m_volumes, 1);
    columns->addWidget(volumesCard, 1);
    layout->addLayout(columns, 1);

    auto* diagnosticsCard = makeCard();
    auto* diagnosticsLayout = new QVBoxLayout(diagnosticsCard);
    diagnosticsLayout->setContentsMargins(14, 12, 14, 12);
    auto* diagnosticsTitle = new QLabel(tr("Diagnostics"));
    diagnosticsTitle->setObjectName(QStringLiteral("sectionTitle"));
    diagnosticsLayout->addWidget(diagnosticsTitle);
    m_diagnostics = new QPlainTextEdit();
    m_diagnostics->setReadOnly(true);
    m_diagnostics->setMinimumHeight(110);
    diagnosticsLayout->addWidget(m_diagnostics);
    layout->addWidget(diagnosticsCard);

    connect(m_refresh, &QPushButton::clicked, this, &MaintenancePage::refresh);
    connect(m_openTrash, &QPushButton::clicked, this, &MaintenancePage::openTrash);
    connect(m_openAppData, &QPushButton::clicked, this, &MaintenancePage::openAppData);
    connect(m_openRules, &QPushButton::clicked, this, &MaintenancePage::openRules);
    connect(m_export, &QPushButton::clicked, this, &MaintenancePage::exportDiagnostics);

    refresh();
}

void MaintenancePage::refresh() {
    if (m_systemUtils == nullptr) {
        m_status->setText(tr("System information is unavailable."));
        return;
    }
    const SystemCapabilities caps = m_systemUtils->capabilities();
    m_os->setText(QStringLiteral("%1 %2 · %3").arg(QString::fromStdString(caps.osName),
                                                   QString::fromStdString(caps.osVersion),
                                                   QString::fromStdString(caps.architecture)));
    m_backend->setText(QString::fromUtf8(m_systemUtils->backendName().data(),
                                         static_cast<int>(m_systemUtils->backendName().size())));
    m_home->setText(QString::fromStdString(m_systemUtils->homeDirectory().string()));
    m_temp->setText(QString::fromStdString(m_systemUtils->tempDirectory().string()));
    m_appData->setText(QString::fromStdString(applicationDataDirectory().string()));
    m_rules->setText(QString::fromStdString(rulesDirectory().string()));
    const std::filesystem::path trashLocation =
        m_trash != nullptr ? m_trash->location() : std::filesystem::path{};
    m_trashPath->setText(trashLocation.empty() ? tr("Platform shell (no direct path)")
                                               : QString::fromStdString(trashLocation.string()));
    const bool trashAvailable = m_trash != nullptr && m_trash->isAvailable();
    m_openTrash->setEnabled(trashAvailable && !trashLocation.empty());

    const std::vector<VolumeInfo> volumes = m_systemUtils->volumes();
    m_volumes->setRowCount(0);
    std::ostringstream diagnostics;
    diagnostics << "RivaDisk " << kApplicationVersion << '\n';
    diagnostics << "backend=" << m_systemUtils->backendName() << '\n';
    diagnostics << "os=" << caps.osName << ' ' << caps.osVersion << " arch=" << caps.architecture
                << '\n';
    diagnostics << "elevated=" << (m_systemUtils->isElevated() ? "yes" : "no") << '\n';
    diagnostics << "rules=" << rulesDirectory().string() << '\n';
    diagnostics << "appData=" << applicationDataDirectory().string() << '\n';
    diagnostics << "trash=" << (trashLocation.empty() ? "(shell)" : trashLocation.string())
                << '\n';
    diagnostics << "volumes=" << volumes.size() << '\n';
    for (const VolumeInfo& volume : volumes) {
        const int row = m_volumes->rowCount();
        m_volumes->insertRow(row);
        m_volumes->setItem(row, 0,
                           new QTableWidgetItem(QString::fromStdString(volume.mountPoint.string())));
        m_volumes->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(volume.fileSystem)));
        m_volumes->setItem(row, 2, new QTableWidgetItem(bytesText(volume.totalBytes)));
        m_volumes->setItem(row, 3, new QTableWidgetItem(bytesText(volume.freeBytes)));
        m_volumes->setItem(row, 4, new QTableWidgetItem(QString::fromStdString(volume.device)));
        diagnostics << "volume " << volume.mountPoint.string() << " fs=" << volume.fileSystem
                    << " total=" << volume.totalBytes << " free=" << volume.freeBytes << '\n';
    }
    m_diagnostics->setPlainText(QString::fromStdString(diagnostics.str()));
    m_status->setText(tr("Host information refreshed. %1 volume(s) reported.")
                          .arg(volumes.size()));
    if (m_openTrash->isEnabled() == false) {
        m_openTrash->setToolTip(tr("This backend does not expose a user Trash directory."));
    }
    m_openAppData->setEnabled(!applicationDataDirectory().empty());
    m_openRules->setEnabled(!rulesDirectory().empty());
}

void MaintenancePage::record(HistoryAction action, const QString& title, const QString& detail,
                             const std::filesystem::path& path, bool ok) {
    if (m_history == nullptr) return;
    HistoryEntry entry;
    entry.action = action;
    entry.title = title.toStdString();
    entry.detail = detail.toStdString();
    entry.path = path;
    entry.ok = ok;
    std::string error;
    (void)m_history->append(entry, &error);
}

void MaintenancePage::openTrash() {
    if (m_trash == nullptr || m_systemUtils == nullptr) return;
    const auto location = m_trash->location();
    if (location.empty()) {
        m_status->setText(tr("The platform does not expose a Trash directory."));
        record(HistoryAction::Maintenance, tr("Open Trash"), tr("No direct Trash path"),
               location, false);
        return;
    }
    const bool opened = m_systemUtils->openInFileManager(location);
    m_status->setText(opened ? tr("Opened Trash in the file manager.")
                             : tr("Could not open the Trash directory."));
    record(HistoryAction::Maintenance, tr("Open Trash"),
           opened ? tr("Opened the user Trash") : tr("Failed to open Trash"), location, opened);
}

void MaintenancePage::openAppData() {
    if (m_systemUtils == nullptr) return;
    const auto path = applicationDataDirectory();
    std::error_code error;
    std::filesystem::create_directories(path, error);
    const bool opened = !error && m_systemUtils->openInFileManager(path);
    m_status->setText(opened ? tr("Opened the RivaDisk data folder.")
                             : tr("Could not open the RivaDisk data folder."));
    record(HistoryAction::Maintenance, tr("Open app data"),
           opened ? tr("Opened the application data directory") : tr("Failed to open app data"),
           path, opened);
}

void MaintenancePage::openRules() {
    if (m_systemUtils == nullptr) return;
    const auto path = rulesDirectory();
    const bool opened = m_systemUtils->openInFileManager(path);
    m_status->setText(opened ? tr("Opened the rules folder.")
                             : tr("Could not open the rules folder."));
    record(HistoryAction::Maintenance, tr("Open rules"),
           opened ? tr("Opened the cleanup rules directory") : tr("Failed to open rules"), path,
           opened);
}

void MaintenancePage::exportDiagnostics() {
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export diagnostics"), QDir::home().filePath(QStringLiteral("rivadisk-diagnostics.txt")),
        tr("Text files (*.txt);;All files (*)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_status->setText(tr("Could not write diagnostics to %1.").arg(path));
        record(HistoryAction::Maintenance, tr("Export diagnostics"), tr("Write failed"),
               path.toStdString(), false);
        return;
    }
    file.write(m_diagnostics->toPlainText().toUtf8());
    file.close();
    m_status->setText(tr("Diagnostics exported to %1.").arg(path));
    record(HistoryAction::Maintenance, tr("Export diagnostics"), tr("Diagnostics exported"),
           path.toStdString(), true);
}

}  // namespace rivadisk::ui
