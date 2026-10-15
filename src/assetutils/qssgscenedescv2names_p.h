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

#include <QtCore/qstring.h>

QT_BEGIN_NAMESPACE

namespace QSSGSceneDescV2 {

// A valid QML id made from a name: other characters become underscores, a
// leading run of capitals is lowered, and keywords get a trailing
// underscore.
Q_QUICK3DASSETUTILS_EXPORT QString qmlId(const QString &name);
// A QML component (type) name made from a file or object name.
Q_QUICK3DASSETUTILS_EXPORT QString qmlComponentName(const QString &name);

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_NAMES_P_H
