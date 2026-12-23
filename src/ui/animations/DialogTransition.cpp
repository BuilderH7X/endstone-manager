#include "ui/animations/DialogTransition.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QDialog>
#include <QEvent>
#include <QPointer>
#include <QTimer>

namespace dialogs {

namespace {
constexpr const char *kFilterName = "emDialogTransition";

int durationFor(Profile profile)
{
    switch (profile) {
    case Profile::Confirmation: return design::motion::dialogOpenMs;
    case Profile::Alert:        return 160;
    case Profile::Settings:     return 200;
    case Profile::Diagnostics:  return 190;
    case Profile::Utility:      return design::motion::dialogOpenMs;
    }
    return design::motion::dialogOpenMs;
}
} // namespace

DialogTransition::DialogTransition(QDialog *dialog, Profile profile)
    : QObject(dialog), dialog_(dialog), profile_(profile)
{
    setObjectName(QString::fromLatin1(kFilterName));
    if (dialog_)
        dialog_->installEventFilter(this);
}

void DialogTransition::attach(QDialog *dialog, Profile profile)
{
    if (!dialog)
        return;
    if (auto *existing = static_cast<DialogTransition *>(
            dialog->findChild<QObject *>(QString::fromLatin1(kFilterName), Qt::FindDirectChildrenOnly))) {
        existing->profile_ = profile;
        return;
    }
    new DialogTransition(dialog, profile);
}

void DialogTransition::setEnabled(QDialog *dialog, bool enabled)
{
    if (!dialog)
        return;
    if (auto *existing = static_cast<DialogTransition *>(
            dialog->findChild<QObject *>(QString::fromLatin1(kFilterName), Qt::FindDirectChildrenOnly))) {
        existing->enabled_ = enabled;
        if (!enabled)
            existing->cancelRunning();
    }
}

bool DialogTransition::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != dialog_ || !dialog_)
        return false;
    if (event->type() == QEvent::Show) {
        QPointer<QDialog> guarded(dialog_);
        QTimer::singleShot(0, this, [this, guarded] {
            if (guarded && guarded->isVisible())
                playOpen();
        });
    } else if (event->type() == QEvent::Hide || event->type() == QEvent::Close) {
        cancelRunning();
    }
    return false;
}

void DialogTransition::cancelRunning()
{
    if (!dialog_)
        return;
    AnimationEngine::instance().cancel(dialog_, QStringLiteral("dialogOpacity"));
    AnimationEngine::instance().cancel(dialog_, QStringLiteral("dialogOpen"));
    if (dialog_->windowOpacity() < 0.999)
        dialog_->setWindowOpacity(1.0);
}

void DialogTransition::playOpen()
{
    if (!dialog_ || !enabled_)
        return;
    auto &motion = MotionController::instance();
    const int baseMs = durationFor(profile_);
    const int ms = motion.effectiveDuration(baseMs, MotionController::Scope::Dialog);
    if (ms <= 0 || !motion.shouldAnimateWidget(dialog_, MotionController::Scope::Dialog)) {
        dialog_->setWindowOpacity(1.0);
        return;
    }

    cancelRunning();
    const bool reduced = motion.effectiveQuality() == MotionQuality::Reduced;
    // Always avoid mutating top-level geometry/pos on non-frameless dialogs to prevent OS WM jumps.
    // Smooth windowOpacity fade works reliably across Windows and Linux without stealing focus.
    const double startOpacity = reduced ? 0.85 : 0.72;
    dialog_->setWindowOpacity(startOpacity);
    QPointer<QDialog> guarded(dialog_);
    AnimationEngine::instance().animateScalar(
        dialog_, QStringLiteral("dialogOpacity"), startOpacity, 1.0,
        MotionController::Scope::Dialog, ms,
        [guarded](double v) {
            if (guarded)
                guarded->setWindowOpacity(v);
        },
        [guarded] {
            if (guarded)
                guarded->setWindowOpacity(1.0);
        });
}

} // namespace dialogs
