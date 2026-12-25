// RivaDisk - GPLv3 - see LICENSE

#include "ui/StartupPage.hpp"

#include <QAbstractItemView>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QtConcurrent>

#include "core/StartupTypes.hpp"

#include "core/IStartupManager.hpp"
namespace rivadisk::ui {
namespace {

QString kindName(StartupKind kind) {
    switch (kind) {
        case StartupKind::XdgAutostart: return QObject::tr("XDG autostart");
        case StartupKind::SystemdUser: return QObject::tr("systemd user");
        case StartupKind::RegistryRun: return QObject::tr("Registry Run");
        case StartupKind::StartupFolder: return QObject::tr("Startup folder");
        case StartupKind::LaunchAgent: return QObject::tr("LaunchAgent");
    }
    return {};
}

QString scopeName(StartupScope scope) {
    return scope == StartupScope::User ? QObject::tr("User") : QObject::tr("System");
}

QFrame* card() {
    auto* frame = new QFrame();
    frame->setObjectName(QStringLiteral("card"));
    return frame;
}

}  // namespace

StartupPage::StartupPage(IStartupManager* manager, QWidget* parent)
    : QWidget(parent), m_manager(manager) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(12);
    auto* heading = new QLabel(tr("Startup Items"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);
    auto* subtitle = new QLabel(tr("See what starts with your session. User entries can be "
                                   "disabled reversibly; system entries are read-only."));
    subtitle->setWordWrap(true);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    layout->addWidget(subtitle);

    auto* tools = card();
    auto* toolsLayout = new QHBoxLayout(tools);
    toolsLayout->setContentsMargins(12, 8, 12, 8);
    m_refresh = new QPushButton(tr("Refresh"));
    connect(m_refresh, &QPushButton::clicked, this, &StartupPage::refresh);
    toolsLayout->addWidget(m_refresh);
    toolsLayout->addStretch(1);
    m_status = new QLabel(tr("Ready"));
    toolsLayout->addWidget(m_status);
    layout->addWidget(tools);

    auto* summaryCard = card();
    auto* summaryLayout = new QHBoxLayout(summaryCard);
    summaryLayout->setContentsMargins(12, 8, 12, 8);
    m_summary = new QLabel(tr("No startup inventory yet"));
    summaryLayout->addWidget(m_summary, 1);
    layout->addWidget(summaryCard);

    m_table = new QTableWidget();
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels(
        {tr("Enabled"), tr("Name"), tr("Command"), tr("Source"), tr("Scope"), tr("Path")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 70);
    m_table->setColumnWidth(1, 180);
    m_table->setColumnWidth(2, 240);
    m_table->setColumnWidth(3, 120);
    m_table->setColumnWidth(4, 70);
    layout->addWidget(m_table, 1);

    connect(&m_watcher, &QFutureWatcher<StartupListResult>::finished, this,
            &StartupPage::onFinished);
    connect(m_table, &QTableWidget::cellChanged, this, &StartupPage::onItemChanged);
    if (m_manager != nullptr) {
        refresh();
    } else {
        m_status->setText(tr("Startup management is unavailable on this platform."));
        m_refresh->setEnabled(false);
    }
}

StartupPage::~StartupPage() {
    if (m_manager != nullptr) m_manager->requestCancel();
    if (m_watcher.isRunning()) m_watcher.waitForFinished();
}

void StartupPage::refresh() {
    if (m_busy) return;
    if (m_manager == nullptr) {
        m_status->setText(tr("Startup management is unavailable on this platform."));
        m_refresh->setEnabled(false);
        return;
    }
    m_busy = true;
    m_refresh->setEnabled(false);
    m_status->setText(tr("Reading startup entries…"));
    m_watcher.setFuture(QtConcurrent::run([this] { return m_manager->listEntries(); }));
}

void StartupPage::onFinished() {
    const StartupListResult result = m_watcher.result();
    m_entries = result.entries;
    m_busy = false;
    m_refresh->setEnabled(true);
    m_status->setText(result.ok ? tr("Startup inventory complete") : tr("Startup inventory failed"));
    populate();
    emit startupListed(result.ok);
}

void StartupPage::populate() {
    m_populating = true;
    m_table->setRowCount(0);
    for (const auto& entry : m_entries) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        auto* enabled = new QTableWidgetItem();
        enabled->setFlags((enabled->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        if (!entry.canToggle) enabled->setFlags(enabled->flags() & ~Qt::ItemIsUserCheckable);
        enabled->setCheckState(entry.enabled ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(row, 0, enabled);
        m_table->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(entry.name)));
        m_table->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(entry.command)));
        m_table->setItem(row, 3, new QTableWidgetItem(kindName(entry.kind)));
        m_table->setItem(row, 4, new QTableWidgetItem(scopeName(entry.scope)));
        m_table->setItem(row, 5, new QTableWidgetItem(QString::fromStdString(entry.sourcePath.string())));
    }
    m_populating = false;
    m_summary->setText(tr("%1 startup entries").arg(m_entries.size()));
}

void StartupPage::onItemChanged(int row, int column) {
    if (m_populating || column != 0 || row < 0 ||
        static_cast<std::size_t>(row) >= m_entries.size()) {
        return;
    }
    QTableWidgetItem* item = m_table->item(row, 0);
    const bool enabled = item->checkState() == Qt::Checked;
    const StartupActionResult result = m_manager->setEnabled(m_entries[static_cast<std::size_t>(row)],
                                                              enabled);
    if (!result.ok) {
        m_populating = true;
        item->setCheckState(m_entries[static_cast<std::size_t>(row)].enabled ? Qt::Checked
                                                                            : Qt::Unchecked);
        m_populating = false;
        m_status->setText(tr("Change failed: %1").arg(QString::fromStdString(result.error.message)));
    } else {
        m_entries[static_cast<std::size_t>(row)].enabled = enabled;
        m_status->setText(tr("Startup entry updated"));
    }
}

void StartupPage::setBusy(bool busy) {
    m_busy = busy;
    m_refresh->setEnabled(!busy);
}

}  // namespace rivadisk::ui
