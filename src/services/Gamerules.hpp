#pragma once

#include "server/ServerDefinition.hpp"

#include <optional>

bool gamerulesSupported(const ServerDefinition &server);
std::optional<QString> parseGameruleReading(const QString &line, const QString &rule);
