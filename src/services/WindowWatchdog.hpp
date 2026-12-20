#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QCoreApplication;
class QWidget;

struct WindowIncident {
    QString className;
    QString objectName;
    QString eventName;
    bool hadParent = false;
    bool isDialog = false;
    bool visible = false;
};

class TopLevelWindowGuard final : public QObject {
public:
    explicit TopLevelWindowGuard(QObject *parent = nullptr);
    ~TopLevelWindowGuard() override;

    void attach(QCoreApplication *app);
    void detach();
    void allow(QWidget *widget);
    void setAllowDialogs(bool allow);

    QList<WindowIncident> incidents() const { return incidents_; }
    void clear();

    static int countOwnProcessVisibleTopLevelWindows();
    static QStringList describeOwnProcessVisibleTopLevelWindows();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool isExpectedTopLevel(const QWidget *widget) const;

    QCoreApplication *app_ = nullptr;
    QList<QPointer<QWidget>> allowed_;
    QList<WindowIncident> incidents_;
    bool allowDialogs_ = true;
};
