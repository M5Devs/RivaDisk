// RivaDisk - GPLv3 - see LICENSE

#include "ui/HistoryPage.hpp"

#include <QColor>
#include <QDateTime>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "core/Formatting.hpp"
#include "core/HistoryLog.hpp"
#include "core/ISystemUtils.hpp"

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

QString actionText(HistoryAction action) {
    switch (action) {
        case HistoryAction::Scan: return QObject::tr("Scan");
        case HistoryAction::Cleanup: return QObject::tr("Cleanup");
        case HistoryAction::Maintenance: return QObject::tr("Maintenance");
    }
    return {};
}

QString displayTime(const std::string& timestamp) {
    const QDateTime parsed = QDateTime::fromString(QString::fromStdString(timestamp), Qt::ISODate);
    return parsed.isValid() ? parsed.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                            : QString::fromStdString(timestamp);
}

}  // namespace

HistoryPage::HistoryPage(HistoryLog* log, ISystemUtils* systemUtils, QWidget* parent)
    : QWidget(parent), m_log(log), m_systemUtils(systemUtils) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(10);

    auto* heading = new QLabel(tr("History"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);

    auto* subtitle = new QLabel(
        tr("Scans, cleanups and maintenance actions recorded in this session and in a local "
           "append-only JSON log. Nothing leaves the machine."));
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    layout->addWidget(subtitle);

    auto* toolbar = makeCard();
    auto* toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(12, 10, 12, 10);
    toolbarLayout->setSpacing(8);
    m_status = new QLabel(tr("Loading history…"));
    m_status->setObjectName(QStringLiteral("muted"));
    m_status->setWordWrap(true);
    toolbarLayout->addWidget(m_status, 1);
    m_refresh = new QPushButton(tr("Refresh"));
    m_refresh->setObjectName(QStringLiteral("ghostButton"));
    toolbarLayout->addWidget(m_refresh);
    m_openFolder = new QPushButton(tr("Open log folder"));
    m_openFolder->setObjectName(QStringLiteral("ghostButton"));
    toolbarLayout->addWidget(m_openFolder);
    m_clear = new QPushButton(tr("Clear log…"));
    m_clear->setObjectName(QStringLiteral("ghostButton"));
    toolbarLayout->addWidget(m_clear);
    layout->addWidget(toolbar);

    auto* card = makeCard();
    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(10, 10, 10, 10);
    m_table = new QTableWidget(0, 7);
    m_table->setHorizontalHeaderLabels(
        {tr("Time"), tr("Action"), tr("Title"), tr("Details"), tr("Size"), tr("Path"),
         tr("Status")});
    m_table->setAlternatingRowColors(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Fixed);
    m_table->horizontalHeader()->resizeSection(0, 142);
    m_table->horizontalHeader()->resizeSection(1, 92);
    m_table->horizontalHeader()->resizeSection(4, 92);
    m_table->horizontalHeader()->resizeSection(6, 92);
    cardLayout->addWidget(m_table, 1);
    layout->addWidget(card, 1);

    connect(m_refresh, &QPushButton::clicked, this, &HistoryPage::refresh);
    connect(m_clear, &QPushButton::clicked, this, &HistoryPage::clearLog);
    connect(m_openFolder, &QPushButton::clicked, this, &HistoryPage::openLogFolder);

    refresh();
}

void HistoryPage::refresh() {
    if (m_log == nullptr) {
        m_status->setText(tr("History is unavailable."));
        return;
    }
    const HistoryLoadResult result = m_log->load();
    m_table->setRowCount(0);
    if (!result.ok) {
        m_status->setText(tr("Could not read history: %1").arg(QString::fromStdString(result.error)));
        return;
    }
    const auto& entries = m_log->entries();
    m_table->setSortingEnabled(false);
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        const HistoryEntry& entry = *it;
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        m_table->setItem(row, 0, new QTableWidgetItem(displayTime(entry.timestamp)));
        m_table->setItem(row, 1, new QTableWidgetItem(actionText(entry.action)));
        m_table->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(entry.title)));
        m_table->setItem(row, 3, new QTableWidgetItem(QString::fromStdString(entry.detail)));
        auto* sizeItem = new QTableWidgetItem(entry.bytes == 0 ? QStringLiteral("-")
                                                               : bytesText(entry.bytes));
        sizeItem->setData(Qt::UserRole, static_cast<qulonglong>(entry.bytes));
        m_table->setItem(row, 4, sizeItem);
        m_table->setItem(row, 5, new QTableWidgetItem(QString::fromStdString(entry.path.string())));
        QString status = entry.ok ? tr("OK") : tr("Failed");
        if (entry.dryRun) status += tr(" · dry run");
        auto* statusItem = new QTableWidgetItem(status);
        if (!entry.ok) statusItem->setForeground(QColor(QStringLiteral("#ff8a8a")));
        m_table->setItem(row, 6, statusItem);
        if (!entry.detail.empty()) m_table->item(row, 3)->setToolTip(QString::fromStdString(entry.detail));
        if (!entry.path.empty()) m_table->item(row, 5)->setToolTip(QString::fromStdString(entry.path.string()));
    }
    m_table->setSortingEnabled(true);
    QString status = tr("%1 entries · %2").arg(entries.size()).arg(QString::fromStdString(m_log->path().string()));
    if (result.malformedLines) status += tr(" · %1 malformed line(s) skipped").arg(result.problems.size());
    m_status->setText(status);
    m_clear->setEnabled(!entries.empty());
    m_openFolder->setEnabled(!m_log->path().empty());
}

void HistoryPage::clearLog() {
    if (m_log == nullptr) return;
    const auto answer = QMessageBox::question(
        this, tr("Clear history"),
        tr("Remove the local action history log? This cannot be undone."),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) return;
    std::string error;
    if (!m_log->clear(&error)) {
        QMessageBox::warning(this, tr("Clear history"), QString::fromStdString(error));
        return;
    }
    refresh();
}

void HistoryPage::openLogFolder() {
    if (m_log == nullptr || m_log->path().empty() || m_systemUtils == nullptr) return;
    const auto folder = m_log->path().parent_path();
    if (!folder.empty()) m_systemUtils->openInFileManager(folder);
}

}  // namespace rivadisk::ui
