// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGSCENEDESCRIPTION_V2_NAMES_P_H
#define QSSGSCENEDESCRIPTION_V2_NAMES_P_H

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

#include <QtCore/qset.h>
#include <QtCore/qstring.h>

QT_BEGIN_NAMESPACE

namespace QSSGSceneDescV2 {

// A valid QML id made from a name: other characters become underscores, a
// leading run of capitals is lowered, and keywords get a trailing
// underscore.
Q_QUICK3DASSETUTILS_EXPORT QString qmlId(const QString &name);
// A QML component (type) name made from a file or object name.
Q_QUICK3DASSETUTILS_EXPORT QString qmlComponentName(const QString &name);

// A payload's file name made from a file's base name and suffix: characters
// that are unsafe in a file name, or in the URL the QML refers to a payload
// by, become underscores, so the result is a valid payload name in a folder.
Q_QUICK3DASSETUTILS_EXPORT QString payloadFileName(const QString &base, const QString &suffix);

// The names an importer gives what it builds: QML ids made from object
// names, and payload names made from what a payload holds (a file name in a
// folder such as "meshes/"), each unique in the description. Payload names
// are safe on every file system, valid payload names (see
// Component::isValidPayloadName()) and unique regardless of case.
class Q_QUICK3DASSETUTILS_EXPORT ImportNames
{
public:
    QByteArray id(const QString &name);
    QString payload(const QString &folder, const QString &base, const QString &extension);

private:
    QSet<QByteArray> m_ids;
    QSet<QString> m_payloads;
};

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_NAMES_P_H
