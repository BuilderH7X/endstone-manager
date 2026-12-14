#pragma once

#include <QHash>
#include <QList>
#include <QTranslator>

struct LanguageChoice {
    QString code, name;
};

const QList<LanguageChoice> &interfaceLanguages();

class InterfaceTranslator final : public QTranslator {
public:
    explicit InterfaceTranslator(const QString &code);
    bool isEmpty() const override;
    QString translate(const char *context, const char *sourceText, const char *disambiguation, int n) const override;

private:
    QHash<QString, QString> messages_;
};

