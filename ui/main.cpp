// RivaDisk - GPLv3 - see LICENSE

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QMessageBox>
#include <QTimer>

#include <iostream>
#include <memory>
#include <string_view>

#include "core/ApplicationInfo.hpp"
#include "core/IPlatformFactory.hpp"
#include "ui/MainWindow.hpp"
#include "ui/Theme.hpp"

int main(int argc, char* argv[]) {
    // Answered before QApplication so `--version` works on a headless machine
    // (QApplication aborts when no platform plugin can be loaded).
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--version" || argument == "-v") {
            std::cout << rivadisk::kApplicationName << ' ' << rivadisk::kApplicationVersion
                      << " (" << rivadisk::kApplicationLicense << ")\n";
            return 0;
        }
    }

    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QString::fromUtf8(
        rivadisk::kApplicationName.data(), static_cast<int>(rivadisk::kApplicationName.size())));
    QCoreApplication::setApplicationVersion(QString::fromUtf8(
        rivadisk::kApplicationVersion.data(), static_cast<int>(rivadisk::kApplicationVersion.size())));
    QCoreApplication::setOrganizationName(QStringLiteral("RivaDisk Project"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("RivaDisk"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("RivaDisk — disk analyzer and deep cleaner"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption smokeOption(
        QStringLiteral("smoke-test"),
        QStringLiteral("Open the main window and exit immediately (used by CI)."));
    const QCommandLineOption screenshotOption(
        QStringLiteral("screenshot"),
        QStringLiteral("Save a screenshot of the main window and exit."),
        QStringLiteral("path"));
    parser.addOption(smokeOption);
    parser.addOption(screenshotOption);
    parser.process(app);

    app.setStyleSheet(rivadisk::ui::applicationStyleSheet());

    std::unique_ptr<rivadisk::IPlatformFactory> factory = rivadisk::createPlatformFactory();
    if (!factory) {
        QMessageBox::critical(nullptr, QObject::tr("RivaDisk"),
                              QObject::tr("No platform backend is available in this build."));
        return 1;
    }

    rivadisk::ui::MainWindow window(std::move(factory));
    window.show();

    if (parser.isSet(screenshotOption)) {
        const QString path = parser.value(screenshotOption);
        QTimer::singleShot(400, &app, [&window, &app, path] {
            if (!window.grab().save(path)) {
                qWarning("could not save screenshot to %s", qPrintable(path));
            }
            app.quit();
        });
    } else if (parser.isSet(smokeOption)) {
        QTimer::singleShot(200, &app, &QCoreApplication::quit);
    }

    return app.exec();
}
