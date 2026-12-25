// RivaDisk - GPLv3 - see LICENSE

#include "ui/AiExplainDialog.hpp"

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>

#include <utility>

#include "core/Formatting.hpp"

namespace rivadisk::ui {
namespace {

QString bytesText(quint64 bytes) {
    return QString::fromStdString(formatByteCount(bytes));
}

}  // namespace

AiExplainDialog::AiExplainDialog(AiExplainer* explainer, AiExplainContext context, QWidget* parent)
    : QDialog(parent), m_explainer(explainer), m_context(std::move(context)) {
    setWindowTitle(tr("Explain with AI"));
    resize(620, 560);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(10);

    auto* heading = new QLabel(tr("Explain this item"));
    heading->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(heading);

    auto* card = new QFrame();
    card->setObjectName(QStringLiteral("card"));
    auto* form = new QFormLayout(card);
    form->setContentsMargins(14, 12, 14, 12);
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(6);
    QString name = QFileInfo(m_context.path).fileName();
    if (name.isEmpty()) name = m_context.name;
    if (name.isEmpty()) name = m_context.path;
    form->addRow(tr("Name"), new QLabel(name));
    form->addRow(tr("Kind"), new QLabel(m_context.directory ? tr("Directory") : tr("File")));
    form->addRow(tr("Size"), new QLabel(bytesText(m_context.bytes)));
    if (m_context.ruleId.isEmpty()) {
        form->addRow(tr("Context"), new QLabel(tr("Filesystem selection")));
    } else {
        form->addRow(tr("Rule"), new QLabel(m_context.ruleId));
        form->addRow(tr("Category / risk"),
                     new QLabel(QStringLiteral("%1 · %2").arg(m_context.category,
                                                              m_context.risk)));
    }
    layout->addWidget(card);

    auto* privacy = new QLabel(
        tr("Privacy: only the basename, size/type and rule metadata above are sent to the "
           "configured endpoint. File contents and full paths are never included."));
    privacy->setObjectName(QStringLiteral("muted"));
    privacy->setWordWrap(true);
    layout->addWidget(privacy);

    m_status = new QLabel(tr("Preparing request…"));
    m_status->setObjectName(QStringLiteral("muted"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    m_output = new QTextBrowser();
    m_output->setOpenExternalLinks(true);
    m_output->setPlaceholderText(tr("The explanation will appear here."));
    layout->addWidget(m_output, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    m_retry = buttons->addButton(tr("Explain again"), QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);

    connect(m_retry, &QPushButton::clicked, this, &AiExplainDialog::start);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (m_explainer != nullptr) {
        connect(m_explainer, &AiExplainer::finished, this, &AiExplainDialog::onFinished);
    }

    QTimer::singleShot(0, this, &AiExplainDialog::start);
}

AiExplainDialog::~AiExplainDialog() {
    if (m_explainer != nullptr) m_explainer->cancel();
}

void AiExplainDialog::start() {
    if (m_waiting) return;
    if (m_explainer == nullptr) {
        m_status->setText(tr("The AI service is unavailable."));
        m_retry->setEnabled(false);
        return;
    }
    QString reason;
    if (!m_explainer->configured(&reason)) {
        m_status->setText(reason);
        m_output->setPlainText(
            tr("Open Settings, enable the optional AI explainer, and enter an "
               "OpenAI-compatible Base URL and model. RivaDisk remains fully usable without it."));
        m_retry->setEnabled(false);
        return;
    }
    m_waiting = true;
    m_retry->setEnabled(false);
    m_status->setText(tr("Contacting the configured endpoint…"));
    m_output->clear();
    m_explainer->explain(m_context);
}

void AiExplainDialog::onFinished(const AiReply& reply) {
    if (!m_waiting) return;
    m_waiting = false;
    m_retry->setEnabled(true);
    if (reply.ok) {
        m_status->setText(reply.model.isEmpty()
                              ? tr("Explanation received.")
                              : tr("Explanation received from %1.").arg(reply.model));
        m_output->setPlainText(reply.text);
    } else {
        m_status->setText(tr("Could not get an explanation."));
        m_output->setPlainText(reply.error);
    }
}

}  // namespace rivadisk::ui
