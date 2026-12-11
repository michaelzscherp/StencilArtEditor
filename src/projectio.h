#pragma once

#include "document.h"

namespace artgui {

bool saveProject(const QString &path, const DocumentState &state, QString *error);
bool loadProject(const QString &path, DocumentState *state, QString *error);
bool validImageSize(const QSize &size);

} // namespace artgui
