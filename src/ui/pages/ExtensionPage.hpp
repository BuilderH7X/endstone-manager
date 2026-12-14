#pragma once

#include <QWidget>

// In-process interface for reviewed modules compiled with the Manager.
class ExtensionPage : public QWidget {
public:
    static constexpr int interfaceVersion = 1;
    using QWidget::QWidget;
    virtual bool busy() const = 0;
};
