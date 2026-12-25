// RivaDisk - GPLv3 - see LICENSE

#include "ui/AboutPage.hpp"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QtGlobal>

#include "core/ApplicationInfo.hpp"
#include "core/Paths.hpp"
#include "ui/AiExplainer.hpp"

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
                     QWidget* parent, AiExplainer* aiExplainer)
    : QWidget(parent), m_aiExplainer(aiExplainer) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(12);

    auto* heading = new QLabel(tr("Settings & About"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);

    auto* subtitle = new QLabel(
        tr("RivaDisk works locally by default. The optional AI explainer only sends item "
           "metadata, never file contents. The platform backend is selected at compile time."));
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

    auto* aiCard = makeCard();
    auto* aiLayout = new QVBoxLayout(aiCard);
    aiLayout->setContentsMargins(18, 16, 18, 16);
    aiLayout->setSpacing(7);
    auto* aiTitle = new QLabel(tr("Optional AI explainer"));
    aiTitle->setObjectName(QStringLiteral("sectionTitle"));
    aiLayout->addWidget(aiTitle);
    auto* aiDescription = new QLabel(
        tr("Use any OpenAI-compatible chat-completions endpoint. Disabled by default. "
           "RivaDisk sends only the item basename, size/type and cleanup-rule metadata."));
    aiDescription->setObjectName(QStringLiteral("muted"));
    aiDescription->setWordWrap(true);
    aiLayout->addWidget(aiDescription);

    auto* aiForm = new QFormLayout();
    aiForm->setHorizontalSpacing(18);
    aiForm->setVerticalSpacing(7);
    m_aiEnabled = new QCheckBox(tr("Enable AI explanations"));
    m_aiBaseUrl = new QLineEdit();
    m_aiBaseUrl->setPlaceholderText(QStringLiteral("https://api.openai.com/v1"));
    m_aiModel = new QLineEdit();
    m_aiModel->setPlaceholderText(QStringLiteral("gpt-4o-mini"));
    m_aiApiKey = new QLineEdit();
    m_aiApiKey->setEchoMode(QLineEdit::Password);
    m_aiApiKey->setPlaceholderText(tr("API key (optional for local models)"));
    aiForm->addRow(QString(), m_aiEnabled);
    aiForm->addRow(tr("Base URL"), m_aiBaseUrl);
    aiForm->addRow(tr("Model"), m_aiModel);
    aiForm->addRow(tr("API key"), m_aiApiKey);
    aiLayout->addLayout(aiForm);

    m_aiStatus = new QLabel();
    m_aiStatus->setObjectName(QStringLiteral("muted"));
    m_aiStatus->setWordWrap(true);
    aiLayout->addWidget(m_aiStatus);

    auto* aiButtons = new QHBoxLayout();
    m_aiSave = new QPushButton(tr("Save AI settings"));
    m_aiSave->setObjectName(QStringLiteral("primaryButton"));
    aiButtons->addWidget(m_aiSave);
    aiButtons->addStretch(1);
    auto* aiPrivacy = new QLabel(tr("Stored locally in QSettings."));
    aiPrivacy->setObjectName(QStringLiteral("muted"));
    aiButtons->addWidget(aiPrivacy);
    aiLayout->addLayout(aiButtons);

    if (m_aiExplainer != nullptr) {
        const AiConfig config = m_aiExplainer->config();
        m_aiEnabled->setChecked(config.enabled);
        m_aiBaseUrl->setText(config.baseUrl);
        m_aiModel->setText(config.model);
        m_aiApiKey->setText(config.apiKey);
        m_aiStatus->setText(config.enabled ? tr("Enabled — requests are sent only when you click "
                                               "Explain with AI.")
                                          : tr("Disabled (default). No network request is made."));
    } else {
        m_aiEnabled->setEnabled(false);
        m_aiBaseUrl->setEnabled(false);
        m_aiModel->setEnabled(false);
        m_aiApiKey->setEnabled(false);
        m_aiSave->setEnabled(false);
        m_aiStatus->setText(tr("AI explainer service is unavailable."));
    }

    auto* licenseCard = makeCard();
    auto* licenseForm = cardLayout(licenseCard, tr("License & credits"));
    addRow(licenseForm, tr("Application"),
           QStringLiteral("%1 %2").arg(utf8(kApplicationName), utf8(kApplicationVersion)));
    addRow(licenseForm, tr("License"), utf8(kApplicationLicense));
    addRow(licenseForm, tr("Qt runtime"), QString::fromLatin1(qVersion()));
    addRow(licenseForm, tr("Upstream inspiration"),
           QStringLiteral("%1 — %2").arg(utf8(kUpstreamProject), utf8(kUpstreamUrl)));
    addRow(licenseForm, tr("Provenance"),
           tr("RivaDisk is an independent GPLv3 reimplementation inspired by MangoDisk. "
              "The cleanup-rule vocabulary follows the upstream project; no upstream source is "
              "bundled in this binary."));
    auto* licenseButton = new QPushButton(tr("View GPLv3 license"));
    licenseForm->addRow(QString(), licenseButton);

    columns->addWidget(backendCard, 0, 0);
    columns->addWidget(capabilityCard, 0, 1);
    columns->addWidget(aiCard, 1, 0, 1, 2);
    columns->addWidget(licenseCard, 2, 0, 1, 2);
    columns->setColumnStretch(0, 1);
    columns->setColumnStretch(1, 1);

    layout->addLayout(columns);
    layout->addStretch(1);

    connect(m_aiSave, &QPushButton::clicked, this, &AboutPage::saveAiSettings);
    connect(licenseButton, &QPushButton::clicked, this, &AboutPage::showLicense);
}

void AboutPage::saveAiSettings() {
    if (m_aiExplainer == nullptr) return;
    AiConfig config;
    config.enabled = m_aiEnabled->isChecked();
    config.baseUrl = m_aiBaseUrl->text();
    config.model = m_aiModel->text();
    config.apiKey = m_aiApiKey->text();
    QString validationError;
    if (config.enabled && !config.valid(&validationError)) {
        m_aiStatus->setText(validationError);
        return;
    }
    QString error;
    if (!m_aiExplainer->saveConfig(config, &error)) {
        m_aiStatus->setText(error);
        return;
    }
    m_aiStatus->setText(config.enabled
                            ? tr("Saved. AI explanations are enabled for the configured endpoint.")
                            : tr("Saved. AI explanations are disabled."));
}

void AboutPage::showLicense() {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("GNU General Public License v3"));
    dialog.resize(760, 620);
    auto* layout = new QVBoxLayout(&dialog);
    auto* browser = new QTextBrowser(&dialog);
    const QString text = licenseText();
    browser->setPlainText(text.isEmpty() ? tr("The LICENSE file could not be found in this build.")
                                         : text);
    layout->addWidget(browser, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

QString AboutPage::licenseText() {
    const QStringList candidates{
        QDir(QString::fromStdString(rulesDirectory().parent_path().string()))
            .filePath(QStringLiteral("LICENSE")),
        QDir(QString::fromStdString(rulesDirectory().parent_path().parent_path().string()))
            .filePath(QStringLiteral("doc/rivadisk/LICENSE")),
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("../share/doc/RivaDisk/LICENSE")),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("LICENSE")),
        QDir::current().filePath(QStringLiteral("LICENSE")),
    };
    for (const QString& candidate : candidates) {
        QFile file(candidate);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return QString::fromUtf8(file.readAll());
        }
    }
    return {};
}

QString AboutPage::yesNo(bool value) {
    return value ? tr("available") : tr("unavailable");
}

}  // namespace rivadisk::ui
