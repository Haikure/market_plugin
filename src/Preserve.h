#pragma once

#include "OperationControl.h"

#include <QJsonObject>
#include <QStringList>

namespace market {
bool removeTree(const QString& path, const OperationControl& control = {});
QStringList preservedPaths(const QJsonObject& entry);
void copyPreservedData(const QString& source, const QString& destination, const QStringList& paths,
                       const QJsonObject& current, const QJsonObject& replacement, const OperationControl& control = {});
void refreshPreservedData(const QString& source, const QString& defaults, const QString& destination,
                          const QStringList& paths, const QJsonObject& current, const QJsonObject& replacement,
                          const OperationControl& control = {});
}
