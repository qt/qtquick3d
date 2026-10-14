// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGSCENEDESCRIPTION_V2_QML_P_H
#define QSSGSCENEDESCRIPTION_V2_QML_P_H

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

/*
One-way QML export for the v2 scene description.

A Component is written as a single QML document whose root element is the
first root node of the description (or a wrapping Node when there are several
roots, or the first resource when there are none). Resources and custom
objects are declared as child objects of the root, ahead of the node tree, so
that object references can be expressed as QML ids in the usual way.
Properties an object declares itself (Property::IsDeclared) are written as
QML property declarations, typed after their values.

The export is one way; there is no importer for QML. It reads only the
description, never the live objects, so it works for attached and detached
Components alike. Types are resolved through the QML type registry, which
registers the modules linked into the process (QtQuick3D, QtQuick.Timeline)
when needed; when a type cannot be resolved, enum values are written as
plain integers and the type is assumed to live in QtQuick3D.

Some metadata has a QML form. A node whose "materialVariants" lists variant
names declares them (materialVariants) and a materialVariant property
selecting one, and the models below it whose "variantMaterials" map a
variant name to material ids bind their materials to that selection, as
the asset importers record an asset's variants. A Timeline's "fps" is
written as its framesPerSecond property.
*/

#include <QtQuick3DAssetUtils/private/qtquick3dassetutilsglobal_p.h>

#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qurl.h>

QT_BEGIN_NAMESPACE

class QDir;
class QIODevice;
class QJsonObject;
class QTextStream;

namespace QSSGSceneDescV2 {

class Component;

struct QmlExportOptions
{
    // When set, local file URLs are written relative to this directory URL
    // (typically the directory the QML document is written to). Other URLs,
    // and file URLs that cannot be made relative, are written as-is.
    QUrl baseUrl;
    // Emit a leading comment stating that the file was generated.
    bool writeHeaderComment = true;
    // Write the component's custom objects (Component::customObjects()) as
    // elements. Tools that keep their own bookkeeping in custom objects turn
    // this off so it does not end up in the exported scene.
    bool writeCustomObjects = true;
    // Keyframe groups with more keys than this are written to binary keyframe
    // files (QtQuick.Timeline's keyframeSource) in an "animations" directory
    // under baseUrl, when their keys fit that format (see
    // KeyframeGroup::isPackable()); the others are written as Keyframe
    // elements. Negative means never; binary files also need a local baseUrl.
    int keyframeFileThreshold = -1;
    // When set, receives the local paths of the files written besides the
    // document (keyframe files and payloads, which are written under baseUrl
    // by their names; see Component::setPayload()).
    QStringList *writtenFiles = nullptr;
    // Leave out properties holding their type's default value.
    bool omitDefaultValues = false;
    // How vector and quaternion values are written: whole
    // (position: Qt.vector3d(1, 2, 3)) or one line per component
    // (position.x: 1), optionally keeping quaternions whole.
    enum class ValueComponents : quint8 { Whole, Expanded, ExpandedExceptQuaternions };
    ValueComponents valueComponents = ValueComponents::Whole;
    // Bind the layers of the spatial nodes below the root to the root's, so
    // that layers given to an instance of the document apply to all of it.
    // Nodes with layers of their own keep them.
    bool bindLayersToRoot = false;
    // Write the timelines without their animations, so they stay disabled,
    // and list them on the root (timelineMap by name, and timelineList) for
    // the application to drive.
    bool manualTimelines = false;
};

// Writes the description as a QML document to stream. Returns false if the
// description is empty, or has no root and no resource that can be declared
// as the root element (nothing to export).
bool Q_QUICK3DASSETUTILS_EXPORT writeQml(const Component &component, QTextStream &stream,
                                         const QmlExportOptions &options = {});

// Convenience overloads.
bool Q_QUICK3DASSETUTILS_EXPORT writeQml(const Component &component, QIODevice *device,
                                         const QmlExportOptions &options = {});
QString Q_QUICK3DASSETUTILS_EXPORT toQml(const Component &component, const QmlExportOptions &options = {});

// Writes an imported asset as balsam does: a component named after
// sourceFile, in savePath with its files, following the asset importer
// options (expandValueComponents, designStudioWorkarounds,
// useBinaryKeyframes and manualAnimations). The QML file is appended to
// generatedFiles. Returns an error message, empty on success.
QString Q_QUICK3DASSETUTILS_EXPORT writeAssetQml(const Component &component, const QString &sourceFile,
                                                 const QDir &savePath, const QJsonObject &options,
                                                 QStringList *generatedFiles = nullptr);

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_QML_P_H
