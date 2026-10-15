// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QtCore/qbuffer.h>
#include <QtCore/qdir.h>
#include <QtCore/qdiriterator.h>
#include <QtCore/qregularexpression.h>
#include <QtCore/qsharedpointer.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qtemporarydir.h>
#include <QtGui/qimage.h>
#include <QtQml/qqmlcomponent.h>
#include <QtQml/qqmlcontext.h>
#include <QtQml/qqmlengine.h>
#include <QtQml/qqmllist.h>
#include <QtQuick3D/private/qquick3dinstancing_p.h>
#include <QtQuick3D/private/qquick3dmodel_p.h>
#include <QtQuick3D/private/qquick3dnode_p.h>
#include <QtQuick3D/private/qquick3dtexture_p.h>
#include <QtQuick3DAssetImport/private/qssgassetimportmanager_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2qml_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderbuffermanager_p.h>

using namespace QSSGSceneDescV2;

class tst_SceneDescV2Import : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void liveMatchesQml_data();
    void liveMatchesQml();
    void embeddedTextureNames();

private:
    static void assets_data();
    QQmlEngine m_engine;
};

// The assets are shared with other tests and built in as resources, so they
// are extracted to have files the importers can read on every platform.
static QSharedPointer<QTemporaryDir> s_assets;

static QString dataFile(const QString &name)
{
    return s_assets->filePath(QStringLiteral("quick3d_visual/runtimeloader/data/") + name);
}

static QString assetFile(const QString &name)
{
    return s_assets->filePath(QStringLiteral("assetimport/resources/") + name);
}

// Has glTF read by the Assimp importer instead of the native one, while it
// lives.
class ImporterChoice
{
public:
    explicit ImporterChoice(bool assimp)
    {
        if (assimp)
            qputenv("QT_QUICK3D_DISABLE_NATIVE_GLTF", "1");
    }
    ~ImporterChoice() { qunsetenv("QT_QUICK3D_DISABLE_NATIVE_GLTF"); }
};

void tst_SceneDescV2Import::initTestCase()
{
    // Registers the QtQuick3D and QtQuick.Timeline types for Factory.
    QQmlComponent component(&m_engine);
    component.setData("import QtQuick3D; import QtQuick.Timeline; Node { }", QUrl());
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    s_assets = QTest::qExtractTestData(QStringLiteral("/assets"));
    QVERIFY(s_assets);
}

static QList<QQuick3DNode *> spatialChildren(QQuick3DObject *object)
{
    QList<QQuick3DNode *> nodes;
    for (QQuick3DObject *child : object->childItems()) {
        if (auto *node = qobject_cast<QQuick3DNode *>(child))
            nodes.append(node);
    }
    return nodes;
}

// A model loaded from QML has its source relative to the document.
static qsizetype meshSize(const QQuick3DModel *model)
{
    QUrl source = model->source();
    if (const QQmlContext *context = qmlContext(model); context && source.isRelative())
        source = QUrl(context->resolvedUrl(source).toLocalFile());
    const QSSGMesh::Mesh mesh = QSSGBufferManager::loadMeshData(QSSGRenderPath(source.toString()));
    return mesh.isValid() ? mesh.vertexBuffer().data.size() : -1;
}

// Compares the plain values of two objects of the same type: everything
// writable that is not an object, a list or a url (those are compared by the
// callers, since the two paths reference data differently).
static bool compareValues(const QObject *expected, const QObject *actual, const QString &path)
{
    const QMetaObject *mo = expected->metaObject();
    for (int i = QObject::staticMetaObject.propertyCount(); i < mo->propertyCount(); ++i) {
        const QMetaProperty mp = mo->property(i);
        if (!mp.isReadable() || !mp.isWritable() || !mp.isDesignable()
            || (mp.metaType().flags() & QMetaType::PointerToQObject)
            || QByteArray(mp.typeName()).startsWith("QQmlListProperty") || mp.metaType().id() == QMetaType::QUrl
            || mp.metaType().id() == QMetaType::QByteArray) {
            continue;
        }
        const QVariant e = mp.read(expected);
        const QVariant a = mp.read(actual);
        if (e != a) {
            qWarning().noquote() << path << mp.name() << "expected" << e << "actual" << a;
            return false;
        }
    }
    return true;
}

static bool hasTextureData(const QQuick3DTexture *texture)
{
    if (!texture)
        return false;
    if (texture->textureData())
        return true;
    const QUrl source = texture->source();
    return source.isLocalFile() ? QFileInfo::exists(source.toLocalFile()) : !source.isEmpty();
}

static bool compareMaterial(const QObject *expected, const QObject *actual, const QString &path)
{
    if (QByteArray(expected->metaObject()->className()) != actual->metaObject()->className()) {
        qWarning().noquote() << path << "material type" << expected->metaObject()->className()
                             << actual->metaObject()->className();
        return false;
    }
    if (!compareValues(expected, actual, path))
        return false;
    const QMetaObject *mo = expected->metaObject();
    for (int i = 0; i < mo->propertyCount(); ++i) {
        const QMetaProperty mp = mo->property(i);
        if (mp.metaType() != QMetaType::fromType<QQuick3DTexture *>())
            continue;
        auto *e = mp.read(expected).value<QQuick3DTexture *>();
        auto *a = mp.read(actual).value<QQuick3DTexture *>();
        if (bool(e) != bool(a) || hasTextureData(e) != hasTextureData(a)) {
            qWarning().noquote() << path << mp.name() << "texture differs";
            return false;
        }
        if (e && !compareValues(e, a, path + u'.' + QString::fromLatin1(mp.name())))
            return false;
    }
    return true;
}

struct Compared
{
    int nodes = 0;
    int models = 0;
    int materials = 0;
};

// The C++ class, also of an object a QML document declared.
static QByteArray nativeClassName(const QObject *object)
{
    const QMetaObject *mo = object->metaObject();
    while (mo->superClass() && QByteArrayView(mo->className()).contains("_QMLTYPE_"))
        mo = mo->superClass();
    return mo->className();
}

static bool compareTrees(QQuick3DNode *expected, QQuick3DNode *actual, const QString &path, Compared &compared)
{
    ++compared.nodes;
    if (nativeClassName(expected) != nativeClassName(actual)) {
        qWarning().noquote() << path << "type" << nativeClassName(expected) << nativeClassName(actual);
        return false;
    }
    if (!compareValues(expected, actual, path))
        return false;

    if (auto *e = qobject_cast<QQuick3DModel *>(expected)) {
        auto *a = static_cast<QQuick3DModel *>(actual);
        ++compared.models;
        if (meshSize(e) != meshSize(a)) {
            qWarning().noquote() << path << "mesh" << e->source() << meshSize(e) << a->source() << meshSize(a);
            return false;
        }
        QQmlListReference em(e, "materials");
        QQmlListReference am(a, "materials");
        if (em.count() != am.count()) {
            qWarning().noquote() << path << "material count" << em.count() << am.count();
            return false;
        }
        for (qsizetype i = 0; i < em.count(); ++i) {
            if (!compareMaterial(em.at(i), am.at(i), path + QStringLiteral(".materials[%1]").arg(i)))
                return false;
            ++compared.materials;
        }
        if (bool(e->skin()) != bool(a->skin()) || bool(e->instancing()) != bool(a->instancing())) {
            qWarning().noquote() << path << "skin or instancing differs";
            return false;
        }
        if (QQmlListReference(e, "morphTargets").count() != QQmlListReference(a, "morphTargets").count()) {
            qWarning().noquote() << path << "morph target count differs";
            return false;
        }
    }

    const QList<QQuick3DNode *> ec = spatialChildren(expected);
    const QList<QQuick3DNode *> ac = spatialChildren(actual);
    if (ec.size() != ac.size()) {
        qWarning().noquote() << path << "child count" << ec.size() << ac.size();
        return false;
    }
    for (qsizetype i = 0; i < ec.size(); ++i) {
        const QString childPath = path + u'/' + (ec.at(i)->objectName().isEmpty()
                                                         ? QString::fromLatin1(ec.at(i)->metaObject()->className())
                                                         : ec.at(i)->objectName());
        if (!compareTrees(ec.at(i), ac.at(i), childPath, compared))
            return false;
    }
    return true;
}

// The glTF test assets and the formats only Assimp reads, through the
// Assimp importer.
void tst_SceneDescV2Import::assets_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<bool>("assimp");
    for (const char *name : { "texquad.gltf", "animquad.gltf", "extmats.gltf", "instquad.gltf", "morphquad.gltf",
                              "simpleskin.gltf", "torus_and_cone.glb" }) {
        QTest::addRow("%s_assimp", name) << dataFile(QString::fromLatin1(name)) << true;
    }
    for (const char *name : { "cube_scene.dae", "cube_scene.fbx", "cube_scene.obj", "cube_scene.ply",
                              "cube_scene.stl" }) {
        QTest::newRow(name) << assetFile(QString::fromLatin1(name)) << true;
    }
    // Every asset below a directory, for checking against a larger corpus
    // (such as the Khronos glTF sample assets) locally.
    const QString extra = qEnvironmentVariable("QT_SCENEDESCV2_IMPORT_ASSETS");
    if (!extra.isEmpty()) {
        QDirIterator it(extra,
                        { QStringLiteral("*.gltf"), QStringLiteral("*.glb"), QStringLiteral("*.dae"),
                          QStringLiteral("*.fbx"), QStringLiteral("*.obj"), QStringLiteral("*.ply"),
                          QStringLiteral("*.stl") },
                        QDir::Files, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (it.hasNext()) {
            const QString file = it.next();
            const QByteArray name = QDir(extra).relativeFilePath(file).toUtf8();
            QTest::newRow(name.constData()) << file << true;
        }
    }
}

// An embedded texture keeps Assimp's "*N" as its name, which edit lists and
// RuntimeLoader::query() find it by; its id is made from the type instead.
void tst_SceneDescV2Import::embeddedTextureNames()
{
    // One triangle with a base color texture in a data URI, which Assimp
    // turns into embedded texture "*0".
    QImage image(2, 2, QImage::Format_RGBA8888);
    image.fill(Qt::red);
    QByteArray png;
    QBuffer pngBuffer(&png);
    QVERIFY(pngBuffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&pngBuffer, "PNG"));
    const float positions[] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
    const float uvs[] = { 0, 0, 1, 0, 0, 1 };
    const QByteArray buffer = QByteArray(reinterpret_cast<const char *>(positions), sizeof(positions))
            + QByteArray(reinterpret_cast<const char *>(uvs), sizeof(uvs));
    const QByteArray gltf = R"({
        "asset": { "version": "2.0" },
        "scene": 0,
        "scenes": [ { "nodes": [ 0 ] } ],
        "nodes": [ { "name": "triangle", "mesh": 0 } ],
        "meshes": [ { "primitives": [ { "attributes": { "POSITION": 0, "TEXCOORD_0": 1 }, "material": 0 } ] } ],
        "materials": [ { "name": "painted", "pbrMetallicRoughness": { "baseColorTexture": { "index": 0 } } } ],
        "textures": [ { "source": 0 } ],
        "images": [ { "uri": "data:image/png;base64,)" + png.toBase64() + R"(" } ],
        "buffers": [ { "byteLength": 60, "uri": "data:application/octet-stream;base64,)" + buffer.toBase64() + R"(" } ],
        "bufferViews": [ { "buffer": 0, "byteOffset": 0, "byteLength": 36 },
                         { "buffer": 0, "byteOffset": 36, "byteLength": 24 } ],
        "accessors": [ { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                         "min": [ 0, 0, 0 ], "max": [ 1, 1, 0 ] },
                       { "bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC2" } ]
    })";
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("painted.gltf"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(gltf);
    }

    const ImporterChoice importer(true);
    QSSGAssetImportManager importManager;
    Component description;
    QString error;
    QCOMPARE(importManager.importFile(QUrl::fromLocalFile(path), description, importManager.getOptionsForFile(path),
                                      &error),
             QSSGAssetImportManager::ImportState::Success);
    const auto &resources = description.resources();
    const auto embedded = std::find_if(resources.cbegin(), resources.cend(), [](const Resource *r) {
        return r->typeName() == "Texture" && r->objectName().startsWith('*');
    });
    QVERIFY(embedded != resources.cend());
    QVERIFY(!(*embedded)->id().startsWith('*'));
}

void tst_SceneDescV2Import::liveMatchesQml_data()
{
    assets_data();
}

// The component balsam writes builds what the description builds live, as
// RuntimeLoader does.
void tst_SceneDescV2Import::liveMatchesQml()
{
    QFETCH(QString, path);
    QFETCH(bool, assimp);
    QVERIFY(!path.isEmpty());
    const ImporterChoice importer(assimp);

    QSSGAssetImportManager importManager;
    const QJsonObject options = importManager.getOptionsForFile(path);
    Component description;
    QString error;
    if (importManager.importFile(QUrl::fromLocalFile(path), description, options, &error)
        != QSSGAssetImportManager::ImportState::Success) {
        // Assets of the larger corpus may use extensions the importers lack.
        if (error.contains(QLatin1StringView("unsupported glTF extension")))
            QSKIP(qPrintable(error));
        QFAIL(qPrintable(error));
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    error = writeAssetQml(description, path, QDir(dir.path()), options);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QStringList qmlFiles = QDir(dir.path()).entryList({ QStringLiteral("*.qml") }, QDir::Files);
    QCOMPARE(qmlFiles.size(), 1);
    const QString element = QFileInfo(qmlFiles.first()).completeBaseName();

    QQmlComponent component(&m_engine);
    // Qualified, since an asset can be named like a QtQuick3D type.
    component.setData("import QtQuick3D\nimport \".\" as Asset\n"
                      "View3D { Node { objectName: \"expected\"; Asset."
                              + element.toUtf8() + " { } } Node { objectName: \"actual\" } }",
                      QUrl::fromLocalFile(dir.filePath(QStringLiteral("view.qml"))));
    std::unique_ptr<QObject> view(component.create());
    QVERIFY2(view, qPrintable(component.errorString()));
    auto *expectedParent = view->findChild<QQuick3DNode *>(QStringLiteral("expected"));
    auto *actualParent = view->findChild<QQuick3DNode *>(QStringLiteral("actual"));
    QVERIFY(expectedParent && actualParent);
    const QList<QQuick3DNode *> expected = spatialChildren(expectedParent);
    QCOMPARE(expected.size(), 1);
    auto *actual = qobject_cast<QQuick3DNode *>(description.createLiveTree(actualParent));
    QVERIFY(actual);

    const QString file = QFileInfo(path).fileName();
    Compared compared;
    QVERIFY(compareTrees(expected.first(), actual, file, compared));
    QVERIFY(compared.models > 0);
    // Every joint of a skin is found, so the skin is kept.
    if (file == QLatin1StringView("simpleskin.gltf")) {
        const QList<QQuick3DModel *> models = actual->findChildren<QQuick3DModel *>();
        QVERIFY(std::any_of(models.cbegin(), models.cend(), [](QQuick3DModel *m) { return m->skin(); }));
    }

    // The comparison notices a difference.
    QQuick3DModel *model = actual->findChildren<QQuick3DModel *>().value(0);
    if (!model)
        model = qobject_cast<QQuick3DModel *>(actual);
    QVERIFY(model);
    model->setPosition(model->position() + QVector3D(1, 0, 0));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(" expected .* actual ")));
    Compared ignored;
    QVERIFY(!compareTrees(expected.first(), actual, file, ignored));
}

QTEST_MAIN(tst_SceneDescV2Import)

#include "tst_scenedescv2import.moc"
