// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <QDialog>

#include "ui/AiExplainer.hpp"

class QLabel;
class QPushButton;
class QTextBrowser;

namespace rivadisk::ui {

class AiExplainDialog final : public QDialog {
    Q_OBJECT

public:
    AiExplainDialog(AiExplainer* explainer, AiExplainContext context, QWidget* parent = nullptr);
    ~AiExplainDialog() override;

public slots:
    void start();

private slots:
    void onFinished(const AiReply& reply);

private:
    AiExplainer* m_explainer = nullptr;
    AiExplainContext m_context;
    QLabel* m_status = nullptr;
    QTextBrowser* m_output = nullptr;
    QPushButton* m_retry = nullptr;
    bool m_waiting = false;
};

}  // namespace rivadisk::ui
