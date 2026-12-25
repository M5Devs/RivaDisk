// RivaDisk - GPLv3 - see LICENSE

#include "ui/MainWindow.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QStackedWidget>
#include <QStatusBar>
#include <QWidget>

#include <utility>

#include "core/ApplicationInfo.hpp"
#include "core/HistoryLog.hpp"
#include "core/Paths.hpp"
#include "ui/AboutPage.hpp"
#include "ui/AiExplainDialog.hpp"
#include "ui/AiExplainer.hpp"
#include "ui/AnalysisPage.hpp"
#include "ui/CleanupPage.hpp"
#include "ui/DuplicatesPage.hpp"
#include "ui/HistoryPage.hpp"
#include "ui/LargeFilesPage.hpp"
#include "ui/MaintenancePage.hpp"
#include "ui/PrivacyPage.hpp"
#include "ui/StartupPage.hpp"
#include "ui/UninstallerPage.hpp"
#include "ui/ScanStore.hpp"
#include "ui/Sidebar.hpp"

namespace rivadisk::ui {
namespace {

QString utf8(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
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
    m_trash = m_factory->createTrashService();
    m_appManager = m_factory->createAppManager();
    m_startupManager = m_factory->createStartupManager();
    m_privacyCleaner = m_factory->createPrivacyCleaner();
    m_aiExplainer = std::make_unique<AiExplainer>(this);
    m_historyLog = std::make_unique<HistoryLog>(applicationDataDirectory() / "history.jsonl");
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
    m_analysisPage->setHistoryLog(m_historyLog.get());
    connect(m_analysisPage, &AnalysisPage::explainRequested, this, &MainWindow::showExplanation);
    m_pageIndex.insert(QStringLiteral("analysis"), m_stack->addWidget(m_analysisPage));

    m_cleanupPage = new CleanupPage(m_cleanup.get(), m_systemUtils.get(), m_stack);
    m_cleanupPage->setHistoryLog(m_historyLog.get());
    connect(m_cleanupPage, &CleanupPage::explainRequested, this, &MainWindow::showExplanation);
    m_pageIndex.insert(QStringLiteral("cleanup"), m_stack->addWidget(m_cleanupPage));

    auto* largeFiles = new LargeFilesPage(m_systemUtils.get(), m_scanStore, m_stack);
    connect(largeFiles, &LargeFilesPage::scanRequested, this, [this] {
        showPage(QStringLiteral("analysis"));
        if (m_analysisPage != nullptr) {
            m_analysisPage->startScan();
        }
    });
    connect(largeFiles, &LargeFilesPage::explainRequested, this, &MainWindow::showExplanation);
    m_pageIndex.insert(QStringLiteral("large-files"), m_stack->addWidget(largeFiles));

    m_duplicatesPage = new DuplicatesPage(m_duplicates.get(), m_systemUtils.get(),
                                           m_trash.get(), m_stack);
    m_pageIndex.insert(QStringLiteral("duplicates"), m_stack->addWidget(m_duplicatesPage));

    m_privacyPage = new PrivacyPage(m_privacyCleaner.get(), m_stack);
    m_pageIndex.insert(QStringLiteral("privacy"), m_stack->addWidget(m_privacyPage));

    m_uninstallerPage = new UninstallerPage(m_appManager.get(), m_trash.get(),
                                             m_systemUtils.get(), m_stack);
    m_pageIndex.insert(QStringLiteral("uninstall"), m_stack->addWidget(m_uninstallerPage));

    m_startupPage = new StartupPage(m_startupManager.get(), m_stack);
    m_pageIndex.insert(QStringLiteral("startup"), m_stack->addWidget(m_startupPage));

    m_maintenancePage = new MaintenancePage(m_systemUtils.get(), m_trash.get(),
                                              m_historyLog.get(), m_stack);
    m_pageIndex.insert(QStringLiteral("maintenance"), m_stack->addWidget(m_maintenancePage));

    m_historyPage = new HistoryPage(m_historyLog.get(), m_systemUtils.get(), m_stack);
    m_pageIndex.insert(QStringLiteral("history"), m_stack->addWidget(m_historyPage));

    m_pageIndex.insert(
        QStringLiteral("settings"),
        m_stack->addWidget(
            new AboutPage(m_factory.get(), m_systemUtils.get(), m_stack, m_aiExplainer.get())));
}

void MainWindow::showPage(const QString& pageId) {
    const auto it = m_pageIndex.constFind(pageId);
    if (it == m_pageIndex.constEnd()) {
        return;
    }
    if (pageId == QStringLiteral("history") && m_historyPage != nullptr) {
        m_historyPage->refresh();
    } else if (pageId == QStringLiteral("maintenance") && m_maintenancePage != nullptr) {
        m_maintenancePage->refresh();
    }
    m_stack->setCurrentIndex(it.value());
    m_sidebar->setCurrentPage(pageId);
}

void MainWindow::showExplanation(const AiExplainContext& context) {
    AiExplainDialog dialog(m_aiExplainer.get(), context, this);
    dialog.exec();
}

}  // namespace rivadisk::ui
