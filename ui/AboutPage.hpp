// RivaDisk - GPLv3 - see LICENSE
// Backend diagnostics and license/credits. Doubles as the Settings page in M1:
// it answers "which platform code is running and what can it do?".

#pragma once

#include <QWidget>

#include "core/IPlatformFactory.hpp"
#include "core/ISystemUtils.hpp"

namespace rivadisk::ui {

class AboutPage final : public QWidget {
    Q_OBJECT

public:
    AboutPage(const IPlatformFactory* factory, const ISystemUtils* systemUtils,
              QWidget* parent = nullptr);

private:
    static QString yesNo(bool value);
};

}  // namespace rivadisk::ui
