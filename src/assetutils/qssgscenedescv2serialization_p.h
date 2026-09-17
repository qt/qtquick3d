// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGSCENEDESCRIPTION_V2_SERIALIZATION_P_H
#define QSSGSCENEDESCRIPTION_V2_SERIALIZATION_P_H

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

// Helpers shared by the translation units of the v2 scene description. Not
// exported.

#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>

#include <QtCore/qeasingcurve.h>

QT_BEGIN_NAMESPACE

class QCborStreamReader;
class QCborStreamWriter;

namespace QSSGSceneDescV2 {

// A property value as the [flags, typeTag, payload] array (see the encoding
// notes in qssgscenedescv2.cpp).
void writeValue(QCborStreamWriter &writer, const Property &property);
void readValue(QCborStreamReader &reader, Property &property);

// Chunked string reads that leave the reader on the next item.
QString readString(QCborStreamReader &reader);
QByteArray readByteArray(QCborStreamReader &reader);

// An easing curve as a readable map:
//   { "type": <QEasingCurve::Type key>, "amplitude"?, "period"?, "overshoot"?,
//     "bezier"?: [c1x, c1y, c2x, c2y, x, y, ...] }
// Parameters are written only when they differ from the type's defaults. A
// TCB spline is written as the equivalent bezier spline. A custom easing
// function cannot be stored and is written as Linear, with a warning.
void writeEasing(QCborStreamWriter &writer, const QEasingCurve &curve);
QEasingCurve readEasing(QCborStreamReader &reader);
// The easing curve as it is stored (the conversions above applied).
QEasingCurve normalizedEasing(const QEasingCurve &curve);

// What a document may put into QML text: a type or property name is an
// identifier, a module URI or a grouped property is dotted identifiers
// ("QtQuick3D.Helpers", "font.pixelSize"). Names from a document are checked
// before they go into QML, so a crafted one cannot add QML of its own.
bool isQmlIdentifier(QByteArrayView name);
bool isDottedQmlIdentifier(QByteArrayView name);

// QMetaType::fromName() for a type name read from a document.
QMetaType metaTypeFromName(QByteArrayView name);

// Registers the Object subclasses the v2 format itself provides.
void registerBuiltinTypes();

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_SERIALIZATION_P_H
