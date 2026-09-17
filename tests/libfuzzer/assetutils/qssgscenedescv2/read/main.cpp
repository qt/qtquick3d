// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2qml_p.h>

#include <QtCore/QByteArray>

// At fuzzing rates the warnings alone would dominate the run time.
static QtMessageHandler mh = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &) { });

extern "C" int LLVMFuzzerTestOneInput(const char *Data, size_t Size)
{
    // No QGuiApplication and no QML engine: reading a description needs
    // neither, and the QML writer resolves types without one.
    const QByteArray blob = QByteArray::fromRawData(Data, qsizetype(Size));
    std::unique_ptr<QSSGSceneDescV2::Component> component = QSSGSceneDescV2::Component::fromCbor(blob);
    if (!component)
        return 0;

    // Whatever was read has to write back out, both as CBOR and as QML,
    // since both writers trust the model the reader built.
    (void)component->toCbor();
    (void)QSSGSceneDescV2::toQml(*component);
    return 0;
}
