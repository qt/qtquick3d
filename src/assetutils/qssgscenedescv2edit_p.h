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

#include <QtCore/qjsonobject.h>
#include <QtCore/qurl.h>
#include <QtCore/qvariantmap.h>

QT_BEGIN_NAMESPACE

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
// image file of a texture is carried as a payload unless
// referencesImageFiles(changes)), an array of numbers
// for a vector or color property, or a plain value, which is converted to
// the property's type (enum values by their key).
Q_QUICK3DASSETUTILS_EXPORT void applyEdit(Component &component, const QJsonObject &changes,
                                          const QString &sourceDir);

// The import option that has a texture refer to the image file it is made
// from instead of carrying the file as a payload. A live tree sets it, as a
// payload is copied to a temporary file and kept in memory for as long as
// the description lives; balsam does not, as it writes the images out next
// to the QML anyway.
Q_QUICK3DASSETUTILS_EXPORT bool referencesImageFiles(const QJsonObject &options);
// Returns options with that option set, or removed when on is false.
Q_QUICK3DASSETUTILS_EXPORT QJsonObject setReferencesImageFiles(QJsonObject options, bool on);
// The options to import file with: the importer's defaults for it, as
// QSSGAssetImportManager::getOptionsForFile() gives them, with the named
// values set over them. Other options keep their defaults.
Q_QUICK3DASSETUTILS_EXPORT QJsonObject assetImportOptions(const QString &file,
                                                          const QVariantMap &values);
// The URL of a file path, a qrc: URL for a resource path (":/...").
Q_QUICK3DASSETUTILS_EXPORT QUrl fileUrl(const QString &path);

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_EDIT_P_H
