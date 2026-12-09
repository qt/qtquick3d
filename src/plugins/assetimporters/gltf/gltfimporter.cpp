// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "gltfimporter.h"
#include "gltfsceneconverter.h"

#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2edit_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2qml_p.h>
#include <QtQuick3DGltf/private/qssggltfparser_p.h>

#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qjsondocument.h>
#include <QtQml/qqmlfile.h>

QT_BEGIN_NAMESPACE

GltfImporter::GltfImporter()
{
    QFile optionFile(QStringLiteral(":/gltfimporter/options.json"));
    if (optionFile.open(QIODevice::ReadOnly)) {
        const QByteArray options = optionFile.readAll();
        m_options = QJsonDocument::fromJson(options).object();
    }
}

QString GltfImporter::name() const
{
    return QStringLiteral("gltf");
}

QStringList GltfImporter::inputExtensions() const
{
    if (qEnvironmentVariableIsSet("QT_QUICK3D_DISABLE_NATIVE_GLTF"))
        return {};
    return { QStringLiteral("gltf"), QStringLiteral("glb") };
}

QString GltfImporter::outputExtension() const
{
    return QStringLiteral(".qml");
}

QString GltfImporter::type() const
{
    return QStringLiteral("Scene");
}

QString GltfImporter::typeDescription() const
{
    return QObject::tr("glTF 2.0 Scene");
}

int GltfImporter::priority() const
{
    // Above the Assimp plugin, which also claims gltf/glb
    return 10;
}

QJsonObject GltfImporter::importOptions() const
{
    return m_options;
}

QString GltfImporter::import(const QUrl &url, const QJsonObject &options, QSSGSceneDescV2::Component &component)
{
    // Resolved the same way as in QSSGAssetImportManager
    const QString filePath = QQmlFile::isLocalFile(url) ? QQmlFile::urlToLocalFileOrQrc(url) : url.path();

    const QFileInfo sourceFile(filePath);
    if (!sourceFile.exists())
        return QLatin1String("File not found");

    QSSGGltfParser parser;
    QSSGGltfDocument document;
    if (!parser.parseFile(filePath, &document))
        return parser.errorMessage();

    GltfSceneConverter converter;
    const QString error = converter.convert(document, options, component);
    if (!error.isEmpty())
        return error;

    QSSGSceneDescV2::applyEdit(component, options, sourceFile.path());
    return QString();
}

QString GltfImporter::import(const QUrl &url, const QJsonObject &options, QSSGSceneDesc::Scene &scene)
{
    Q_UNUSED(url)
    Q_UNUSED(options)
    Q_UNUSED(scene)
    return QStringLiteral("The glTF importer builds a v2 scene description only");
}

QString GltfImporter::import(const QString &sourceFile, const QDir &savePath, const QJsonObject &options,
                             QStringList *generatedFiles)
{
    QSSGSceneDescV2::Component component;
    const QString errorString = import(QUrl::fromLocalFile(sourceFile), options, component);
    if (!errorString.isEmpty())
        return errorString;
    return QSSGSceneDescV2::writeAssetQml(component, sourceFile, savePath, options, generatedFiles);
}

QT_END_NAMESPACE
