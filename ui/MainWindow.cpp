// RivaDisk - GPLv3 - see LICENSE

#include "ui/MainWindow.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QStackedWidget>
#include <QStatusBar>
#include <QWidget>

#include <utility>

#include "core/ApplicationInfo.hpp"
#include "ui/AboutPage.hpp"
#include "ui/AnalysisPage.hpp"
#include "ui/LargeFilesPage.hpp"
#include "ui/PlaceholderPage.hpp"
#include "ui/ScanStore.hpp"
#include "ui/Sidebar.hpp"

namespace rivadisk::ui {
namespace {

QString utf8(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

QWidget* makePage(QWidget* parent, const QString& title, const QString& subtitle,
                  const QString& milestone, const QStringList& items) {
    return new PlaceholderPage(title, subtitle, milestone, items, parent);
}

}  // namespace

MainWindow::MainWindow(std::unique_ptr<IPlatformFactory> factory, QWidget* parent)
    : QMainWindow(parent), m_factory(std::move(factory)) {
    setWindowTitle(QStringLiteral("%1 — %2").arg(
        utf8(kApplicationName), tr("Disk Analyzer & Deep Cleaner")));
    resize(1280, 820);
    setMinimumSize(980, 640);

    m_scanner = m_factory->createDiskScanner();
    m_cleanup = m_factory->createCleanupEngine();
    m_duplicates = m_factory->createDuplicateFinder();
    m_systemUtils = m_factory->createSystemUtils();
    m_scanStore = new ScanStore(this);

    auto* central = new QWidget(this);
    auto* layout = new QHBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_sidebar = new Sidebar(central);
    m_stack = new QStackedWidget(central);
    layout->addWidget(m_sidebar);
    layout->addWidget(m_stack, 1);
    setCentralWidget(central);

    buildPages();

    connect(m_sidebar, &Sidebar::pageSelected, this, &MainWindow::showPage);

    statusBar()->setSizeGripEnabled(false);
    statusBar()->layout()->setContentsMargins(14, 2, 14, 2);

    m_statusBackend = new QLabel(tr("Backend: %1 (%2)")
                                     .arg(utf8(m_factory->displayName()),
                                          utf8(m_factory->backendId())));
    statusBar()->addWidget(m_statusBackend);

    m_statusScope = new QLabel(tr("Scanner: %1").arg(utf8(m_scanner->backendName())));
    statusBar()->addPermanentWidget(m_statusScope);

    auto* license = new QLabel(tr("GPL-3.0-or-later · inspired by MangoDisk"));
    statusBar()->addPermanentWidget(license);

    showPage(QStringLiteral("analysis"));
}

MainWindow::~MainWindow() {
    // Destroy pages first: AnalysisPage waits for a running scan while the
    // scanner owned by this window is still alive.
    delete takeCentralWidget();
}

void MainWindow::buildPages() {
    m_analysisPage = new AnalysisPage(m_scanner.get(), m_systemUtils.get(), m_scanStore, m_stack);
    m_pageIndex.insert(QStringLiteral("analysis"), m_stack->addWidget(m_analysisPage));

    m_pageIndex.insert(
        QStringLiteral("cleanup"),
        m_stack->addWidget(makePage(
            m_stack, tr("Deep Cleanup"),
            tr("Declarative caches, logs and build artifacts, measured before anything is removed."),
            tr("M3"),
            {tr("TOML rule loader with schema validation and unknown-key rejection."),
             tr("Applicability + matcher engine (age, size, extension, path segment, depth)."),
             tr("Dry-run plan with per-item selection and estimated reclaimable bytes."),
             tr("Safety-gated deleter: protected paths, no symlink following, per-item failures.")})));

    auto* largeFiles = new LargeFilesPage(m_systemUtils.get(), m_scanStore, m_stack);
    connect(largeFiles, &LargeFilesPage::scanRequested, this, [this] {
        showPage(QStringLiteral("analysis"));
        if (m_analysisPage != nullptr) {
            m_analysisPage->startScan();
        }
    });
    m_pageIndex.insert(QStringLiteral("large-files"), m_stack->addWidget(largeFiles));

    m_pageIndex.insert(
        QStringLiteral("duplicates"),
        m_stack->addWidget(makePage(
            m_stack, tr("Duplicate Files"),
            tr("Group files by content, not by name, and keep at least one copy."), tr("M4"),
            {tr("Size bucketing, then prefix and full-content hashing (BLAKE3)."),
             tr("Bounded hash cache keyed by device + inode; hard links collapsed."),
             tr("Smart selection keeps one verified copy per group.")})));

    m_pageIndex.insert(
        QStringLiteral("privacy"),
        m_stack->addWidget(makePage(
            m_stack, tr("Privacy Cleanup"),
            tr("Browser history, cookies, recent items and other activity traces."), tr("M5"),
            {tr("Chromium and Firefox profile discovery using their own databases."),
             tr("Close-running-browser guard before any database mutation."),
             tr("Every removal is previewed and logged in History.")})));

    m_pageIndex.insert(
        QStringLiteral("uninstall"),
        m_stack->addWidget(makePage(
            m_stack, tr("Uninstaller"),
            tr("Remove applications together with their caches, config and leftovers."), tr("M5"),
            {tr("Package inventory from the native source (deb/rpm/flatpak/snap, MSI/AppX)."),
             tr("Leftover scan constrained to known app-data roots."),
             tr("Running-process guard; explicit confirmation before deletion.")})));

    m_pageIndex.insert(
        QStringLiteral("startup"),
        m_stack->addWidget(makePage(
            m_stack, tr("Startup Items"),
            tr("See and disable what starts with your session or system."), tr("M5"),
            {tr("Linux: XDG autostart entries and systemd user units."),
             tr("Windows: Run/RunOnce keys, startup folders and services."),
             tr("Disable first, delete later; every change is reversible.")})));

    m_pageIndex.insert(
        QStringLiteral("optimize"),
        m_stack->addWidget(makePage(
            m_stack, tr("Optimization"),
            tr("Adjust system settings for speed, privacy or preferences."), tr("M5"),
            {tr("Reversible setting changes with a recorded previous value."),
             tr("Platform-specific catalogue, never a blind command runner.")})));

    m_pageIndex.insert(
        QStringLiteral("maintenance"),
        m_stack->addWidget(makePage(
            m_stack, tr("Maintenance"), tr("Guided repairs for common problems."), tr("M6"),
            {tr("Cache/database/index rebuild tasks exposed as explicit steps."),
             tr("Each step reports what it changed and how to undo it.")})));

    m_pageIndex.insert(
        QStringLiteral("history"),
        m_stack->addWidget(makePage(
            m_stack, tr("History"),
            tr("Every cleanup and system change, with released bytes and failures."), tr("M6"),
            {tr("Append-only JSON history under the application data directory."),
             tr("Failure entries keep the path, stage and native error."),
             tr("Compare two scans to see what grew or shrank.")})));

    m_pageIndex.insert(
        QStringLiteral("settings"),
        m_stack->addWidget(new AboutPage(m_factory.get(), m_systemUtils.get(), m_stack)));
}

void MainWindow::showPage(const QString& pageId) {
    const auto it = m_pageIndex.constFind(pageId);
    if (it == m_pageIndex.constEnd()) {
        return;
    }
    m_stack->setCurrentIndex(it.value());
    m_sidebar->setCurrentPage(pageId);
}

}  // namespace rivadisk::ui
