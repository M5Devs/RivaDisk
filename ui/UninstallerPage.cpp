// RivaDisk - GPLv3 - see LICENSE

#include "ui/UninstallerPage.hpp"

#include <QAbstractItemView>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/Formatting.hpp"
#include "core/ISystemUtils.hpp"
#include "core/ITrashService.hpp"

#include "core/IAppManager.hpp"
namespace rivadisk::ui {
namespace {

QString qbytes(ByteCount bytes) {
    const std::string text = formatByteCount(bytes);
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

QFrame* card() {
    auto* frame = new QFrame();
    frame->setObjectName(QStringLiteral("card"));
    return frame;
}

QString sourceName(AppSource source) {
    switch (source) {
        case AppSource::Desktop: return QObject::tr("Desktop entry");
        case AppSource::Flatpak: return QObject::tr("Flatpak");
        case AppSource::Snap: return QObject::tr("Snap");
        case AppSource::Package: return QObject::tr("Package");
        case AppSource::AppImage: return QObject::tr("AppImage");
        case AppSource::MacBundle: return QObject::tr("Application bundle");
        case AppSource::Registry: return QObject::tr("Registry");
        case AppSource::Other: return QObject::tr("Other");
    }
    return {};
}

QString leftoverName(AppLeftoverKind kind) {
    switch (kind) {
        case AppLeftoverKind::Cache: return QObject::tr("Cache");
        case AppLeftoverKind::Config: return QObject::tr("Config");
        case AppLeftoverKind::Data: return QObject::tr("Data");
        case AppLeftoverKind::State: return QObject::tr("State");
        case AppLeftoverKind::FlatpakData: return QObject::tr("Flatpak data");
        case AppLeftoverKind::SnapData: return QObject::tr("Snap data");
    }
    return {};
}

}  // namespace

UninstallerPage::UninstallerPage(IAppManager* apps, ITrashService* trash,
                                 ISystemUtils* systemUtils, QWidget* parent)
    : QWidget(parent), m_apps(apps), m_trash(trash), m_systemUtils(systemUtils) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(12);
    auto* heading = new QLabel(tr("Uninstaller"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);
    auto* subtitle = new QLabel(tr("Inventory installed applications and find their leftover "
                                   "cache, config and data directories. Leftovers go to Trash."));
    subtitle->setWordWrap(true);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    layout->addWidget(subtitle);

    auto* tools = card();
    auto* toolsLayout = new QHBoxLayout(tools);
    toolsLayout->setContentsMargins(12, 8, 12, 8);
    m_refresh = new QPushButton(tr("Refresh apps"));
    connect(m_refresh, &QPushButton::clicked, this, &UninstallerPage::refreshApps);
    toolsLayout->addWidget(m_refresh);
    m_scan = new QPushButton(tr("Scan leftovers"));
    m_scan->setObjectName(QStringLiteral("primaryButton"));
    connect(m_scan, &QPushButton::clicked, this, &UninstallerPage::scanLeftovers);
    toolsLayout->addWidget(m_scan);
    m_openButton = new QPushButton(tr("Open app location"));
    connect(m_openButton, &QPushButton::clicked, this, &UninstallerPage::openSelectedApp);
    toolsLayout->addWidget(m_openButton);
    toolsLayout->addStretch(1);
    m_trashButton = new QPushButton(tr("Move leftovers to Trash"));
    connect(m_trashButton, &QPushButton::clicked, this, &UninstallerPage::moveSelectedToTrash);
    toolsLayout->addWidget(m_trashButton);
    layout->addWidget(tools);

    auto* summaryCard = card();
    auto* summaryLayout = new QHBoxLayout(summaryCard);
    summaryLayout->setContentsMargins(12, 8, 12, 8);
    m_summary = new QLabel(tr("No application inventory yet"));
    summaryLayout->addWidget(m_summary, 1);
    m_status = new QLabel(tr("Ready"));
    summaryLayout->addWidget(m_status);
    layout->addWidget(summaryCard);

    auto* split = new QSplitter(Qt::Horizontal);
    auto* appCard = card();
    auto* appLayout = new QVBoxLayout(appCard);
    appLayout->setContentsMargins(12, 10, 12, 10);
    appLayout->addWidget(new QLabel(tr("Installed applications")));
    m_appTable = new QTableWidget();
    m_appTable->setColumnCount(4);
    m_appTable->setHorizontalHeaderLabels({tr("Name"), tr("Version"), tr("Source"), tr("Publisher")});
    m_appTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_appTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_appTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_appTable->horizontalHeader()->setStretchLastSection(true);
    m_appTable->verticalHeader()->setVisible(false);
    appLayout->addWidget(m_appTable, 1);
    split->addWidget(appCard);

    auto* leftoverCard = card();
    auto* leftoverLayout = new QVBoxLayout(leftoverCard);
    leftoverLayout->setContentsMargins(12, 10, 12, 10);
    leftoverLayout->addWidget(new QLabel(tr("Leftover cache / config / data")));
    m_leftovers = new QTreeWidget();
    m_leftovers->setHeaderLabels({tr("Application"), tr("Kind"), tr("Size"), tr("Path")});
    m_leftovers->setRootIsDecorated(false);
    m_leftovers->setSelectionMode(QAbstractItemView::SingleSelection);
    m_leftovers->header()->setStretchLastSection(true);
    m_leftovers->setColumnWidth(0, 160);
    m_leftovers->setColumnWidth(1, 90);
    m_leftovers->setColumnWidth(2, 90);
    leftoverLayout->addWidget(m_leftovers, 1);
    split->addWidget(leftoverCard);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    layout->addWidget(split, 1);

    connect(&m_appWatcher, &QFutureWatcher<AppInventoryResult>::finished, this,
            &UninstallerPage::onAppsFinished);
    connect(&m_leftoverWatcher, &QFutureWatcher<AppLeftoverScanResult>::finished, this,
            &UninstallerPage::onLeftoversFinished);
    if (m_apps != nullptr) {
        refreshApps();
    } else {
        m_status->setText(tr("Application inventory is unavailable on this platform."));
        m_refresh->setEnabled(false);
        m_scan->setEnabled(false);
    }
}

UninstallerPage::~UninstallerPage() {
    if (m_apps != nullptr) m_apps->requestCancel();
    if (m_appWatcher.isRunning()) m_appWatcher.waitForFinished();
    if (m_leftoverWatcher.isRunning()) m_leftoverWatcher.waitForFinished();
}

void UninstallerPage::refreshApps() {
    if (m_busy || m_apps == nullptr) return;
    setBusy(true);
    m_status->setText(tr("Reading application inventory…"));
    m_appWatcher.setFuture(QtConcurrent::run([this] { return m_apps->listApplications(); }));
}

void UninstallerPage::onAppsFinished() {
    const AppInventoryResult result = m_appWatcher.result();
    m_allApps = result.apps;
    m_appTable->setRowCount(0);
    for (const auto& app : m_allApps) {
        const int row = m_appTable->rowCount();
        m_appTable->insertRow(row);
        m_appTable->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(app.name)));
        m_appTable->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(app.version)));
        m_appTable->setItem(row, 2, new QTableWidgetItem(sourceName(app.source)));
        m_appTable->setItem(row, 3, new QTableWidgetItem(QString::fromStdString(app.publisher)));
    }
    setBusy(false);
    m_status->setText(result.ok ? tr("Inventory complete") : tr("Inventory unavailable"));
    m_summary->setText(tr("%1 applications · %2 leftover items")
                           .arg(m_allApps.size())
                           .arg(m_allLeftovers.size()));
    emit inventoryFinished(result.ok);
}

std::vector<InstalledApp> UninstallerPage::selectedApps() const {
    std::vector<InstalledApp> apps;
    const auto rows = m_appTable->selectionModel()->selectedRows();
    if (rows.empty()) return m_allApps;
    for (const auto& index : rows) {
        if (index.row() >= 0 && static_cast<std::size_t>(index.row()) < m_allApps.size()) {
            apps.push_back(m_allApps[static_cast<std::size_t>(index.row())]);
        }
    }
    return apps;
}

void UninstallerPage::scanLeftovers() {
    if (m_busy || m_allApps.empty() || m_apps == nullptr) return;
    const auto apps = selectedApps();
    setBusy(true);
    m_status->setText(tr("Scanning app-data roots…"));
    m_leftoverWatcher.setFuture(
        QtConcurrent::run([this, apps] { return m_apps->scanLeftovers(apps); }));
}

void UninstallerPage::onLeftoversFinished() {
    const AppLeftoverScanResult result = m_leftoverWatcher.result();
    m_allLeftovers = result.leftovers;
    m_leftovers->clear();
    m_populating = true;
    for (const auto& leftover : m_allLeftovers) {
        auto* row = new QTreeWidgetItem(m_leftovers);
        row->setText(0, QString::fromStdString(leftover.appName));
        row->setText(1, leftoverName(leftover.kind));
        row->setText(2, qbytes(leftover.bytes));
        row->setText(3, QString::fromStdString(leftover.path.string()));
        row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
        row->setCheckState(0, leftover.selected ? Qt::Checked : Qt::Unchecked);
    }
    m_populating = false;
    setBusy(false);
    m_status->setText(result.ok ? tr("Leftover scan complete") : tr("Leftover scan failed"));
    m_summary->setText(tr("%1 applications · %2 leftover items · %3")
                           .arg(m_allApps.size())
                           .arg(m_allLeftovers.size())
                           .arg(qbytes(result.totalBytes)));
}

std::vector<AppLeftover> UninstallerPage::selectedLeftovers() const {
    std::vector<AppLeftover> selected;
    for (int i = 0; i < m_leftovers->topLevelItemCount(); ++i) {
        QTreeWidgetItem* row = m_leftovers->topLevelItem(i);
        if (row->checkState(0) == Qt::Checked && i >= 0 &&
            static_cast<std::size_t>(i) < m_allLeftovers.size()) {
            selected.push_back(m_allLeftovers[static_cast<std::size_t>(i)]);
        }
    }
    return selected;
}

void UninstallerPage::moveSelectedToTrash() {
    if (m_trash == nullptr) {
        QMessageBox::warning(this, tr("Trash unavailable"), tr("Nothing was moved."));
        return;
    }
    const auto selected = selectedLeftovers();
    if (selected.empty()) {
        QMessageBox::information(this, tr("No leftovers selected"),
                                 tr("Check at least one leftover item."));
        return;
    }
    if (QMessageBox::question(this, tr("Move leftovers to Trash"),
                              tr("Move %1 app-data directories to Trash?").arg(selected.size())) !=
        QMessageBox::Yes) {
        return;
    }
    std::size_t moved = 0;
    std::vector<std::string> failures;
    for (const auto& item : selected) {
        std::string error;
        if (m_trash->moveToTrash(item.path, &error)) {
            ++moved;
        } else {
            failures.push_back(item.path.string() + ": " + error);
        }
    }
    QMessageBox::information(this, tr("Leftovers"),
                             tr("%1 moved to Trash, %2 failures.")
                                 .arg(moved)
                                 .arg(failures.size()));
    scanLeftovers();
}

void UninstallerPage::openSelectedApp() {
    const auto rows = m_appTable->selectionModel()->selectedRows();
    if (rows.empty() || m_systemUtils == nullptr) return;
    const int row = rows.first().row();
    if (row < 0 || static_cast<std::size_t>(row) >= m_allApps.size()) return;
    m_systemUtils->openInFileManager(m_allApps[static_cast<std::size_t>(row)].execPath);
}

void UninstallerPage::setBusy(bool busy) {
    m_busy = busy;
    m_refresh->setEnabled(!busy);
    m_scan->setEnabled(!busy && !m_allApps.empty());
    m_trashButton->setEnabled(!busy);
    m_openButton->setEnabled(!busy);
}

void UninstallerPage::updateStatus() {
    m_status->setText(tr("Ready"));
}

}  // namespace rivadisk::ui
