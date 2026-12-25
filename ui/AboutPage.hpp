// RivaDisk - GPLv3 - see LICENSE
// Backend diagnostics and license/credits. Doubles as the Settings page in M1:
// it answers "which platform code is running and what can it do?".

#pragma once

#include <QWidget>

#include "core/IPlatformFactory.hpp"
#include "core/ISystemUtils.hpp"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace rivadisk::ui {

class AiExplainer;

class AboutPage final : public QWidget {
    Q_OBJECT

public:
    AboutPage(const IPlatformFactory* factory, const ISystemUtils* systemUtils,
              QWidget* parent = nullptr, AiExplainer* aiExplainer = nullptr);

private slots:
    void saveAiSettings();
    void showLicense();

private:
    static QString yesNo(bool value);
    [[nodiscard]] static QString licenseText();

    AiExplainer* m_aiExplainer = nullptr;
    QCheckBox* m_aiEnabled = nullptr;
    QLineEdit* m_aiBaseUrl = nullptr;
    QLineEdit* m_aiModel = nullptr;
    QLineEdit* m_aiApiKey = nullptr;
    QLabel* m_aiStatus = nullptr;
    QPushButton* m_aiSave = nullptr;
};

}  // namespace rivadisk::ui
