#pragma once

#include <QObject>

class QDialog;

namespace dialogs {

enum class Profile {
    Confirmation,
    Settings,
    Diagnostics,
    Alert,
    Utility
};

/**
 * @brief Lightweight reusable event filter that attaches Stage 1 AnimationEngine
 *        open transitions to QDialog instances without modifying modality, Escape,
 *        default buttons, focus restoration, or exec() result codes.
 */
class DialogTransition final : public QObject {
public:
    static void attach(QDialog *dialog, Profile profile = Profile::Utility);
    static void setEnabled(QDialog *dialog, bool enabled);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    explicit DialogTransition(QDialog *dialog, Profile profile);
    void playOpen();
    void cancelRunning();

    QDialog *dialog_ = nullptr;
    Profile profile_ = Profile::Utility;
    bool enabled_ = true;
};

} // namespace dialogs
