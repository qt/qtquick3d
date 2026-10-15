// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGSCENEDESCRIPTION_V2_EDIT_P_H
#define QSSGSCENEDESCRIPTION_V2_EDIT_P_H

//
//  W A R N I N G
//  -------------
//
// This file is not part of the Qt API.  It exists purely as an
// implementation detail.  This header file may change from version to
// version without notice, or even be removed.
//
// We mean it.
//

#include <QtQuick3DAssetUtils/private/qtquick3dassetutilsglobal_p.h>

QT_BEGIN_NAMESPACE

class QJsonObject;
class QString;

namespace QSSGSceneDescV2 {

class Component;

// Applies the "editList" of an asset importer's options to the description
// it built. Each entry edits the properties of an object, adds a material or
// texture (replacing one of the same name), or deletes a node with its
// subtree. Objects are found by their objectName and a category ("Model",
// "Material", "Texture", "Light", "Camera", "Transform" for a plain node,
// and so on). A property value is a reference ({"<category>": "<name>"}), a
// list of them, a file ({"url": "<path>"}, relative to sourceDir; an
// image file of a texture is carried as a payload), an array of numbers
// for a vector or color property, or a plain value, which is converted to
// the property's type (enum values by their key).
Q_QUICK3DASSETUTILS_EXPORT void applyEdit(Component &component, const QJsonObject &changes,
                                          const QString &sourceDir);

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_EDIT_P_H
