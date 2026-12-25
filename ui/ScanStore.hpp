// RivaDisk - GPLv3 - see LICENSE
// Latest scan shared by Space Analysis and Large Files without copying the tree.

#pragma once

#include <QObject>

#include <memory>
#include <utility>

#include "core/IDiskScanner.hpp"

namespace rivadisk::ui {

class ScanStore final : public QObject {
    Q_OBJECT

public:
    explicit ScanStore(QObject* parent = nullptr) : QObject(parent) {}

    void setResult(std::shared_ptr<const ScanResult> result) {
        m_result = std::move(result);
        emit resultChanged();
    }

    [[nodiscard]] const std::shared_ptr<const ScanResult>& result() const noexcept {
        return m_result;
    }
    [[nodiscard]] bool hasResult() const noexcept { return m_result != nullptr; }

signals:
    void resultChanged();

private:
    std::shared_ptr<const ScanResult> m_result;
};

}  // namespace rivadisk::ui
