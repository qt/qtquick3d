// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QtCore/qbuffer.h>
#include <QtCore/qcoreapplication.h>
#include <QtCore/qdir.h>
#include <QtCore/qdiriterator.h>
#include <QtCore/qpointer.h>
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
#include <QtQuick3DAssetUtils/private/qquick3druntimeloader_p.h>
#include <QtQuick3D/private/qquick3dobject_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2edit_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2keyframes_p.h>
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
    void skinMissingJoint();
    void assetQmlOptions_data();
    void assetQmlOptions();
    void runtimeLoaderQuery_data();
    void runtimeLoaderQuery();
    void selfContained();
    void referencedImageFiles_data();
    void referencedImageFiles();
    void qmlExport();
    void animations();
    void assetImportOptions();
    void assetImporterLive();
    void qmlExportAssetImporter();
    void assetImporterFromPayloads();

private:
    std::unique_ptr<Component> import(const QString &file, const QJsonObject &options = {});
    // A View3D holding the parents for the two trees: building a scene
    // needs a scene manager.
    std::unique_ptr<QObject> makeView();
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

std::unique_ptr<Component> tst_SceneDescV2Import::import(const QString &file, const QJsonObject &options)
{
    QSSGAssetImportManager importManager;
    auto component = std::make_unique<Component>();
    QString error;
    if (importManager.importFile(QUrl::fromLocalFile(file), *component, options, &error)
        != QSSGAssetImportManager::ImportState::Success) {
        qWarning() << "Import failed:" << error;
        return nullptr;
    }
    return component;
}

std::unique_ptr<QObject> tst_SceneDescV2Import::makeView()
{
    QQmlComponent component(&m_engine);
    component.setData("import QtQuick3D\n"
                      "View3D { Node { objectName: \"expected\" } Node { objectName: \"actual\" } }",
                      QUrl());
    std::unique_ptr<QObject> view(component.create());
    if (!view)
        qWarning() << component.errorString();
    return view;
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

static qsizetype meshSize(const QUrl &source)
{
    const QSSGMesh::Mesh mesh = QSSGBufferManager::loadMeshData(QSSGRenderPath(source.toString()));
    return mesh.isValid() ? mesh.vertexBuffer().data.size() : -1;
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

// The glTF test assets through both importers, and the formats only
// Assimp reads.
void tst_SceneDescV2Import::assets_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<bool>("assimp");
    for (const char *name : { "texquad.gltf", "animquad.gltf", "extmats.gltf", "instquad.gltf", "morphquad.gltf",
                              "simpleskin.gltf", "torus_and_cone.glb" }) {
        QTest::newRow(name) << dataFile(QString::fromLatin1(name)) << false;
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
            const QString suffix = QFileInfo(file).suffix().toLower();
            const bool gltf = suffix == u"gltf" || suffix == u"glb";
            QTest::newRow(name.constData()) << file << !gltf;
            if (gltf)
                QTest::addRow("%s_assimp", name.constData()) << file << true;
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

// A skin with a joint outside the scene would have its joints, bind poses and
// vertex joint indices out of step; the glTF importer drops it, as the Assimp
// one does.
void tst_SceneDescV2Import::skinMissingJoint()
{
    const float positions[] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
    const quint8 joints[] = { 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
    const float weights[] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
    const QByteArray buffer = QByteArray(reinterpret_cast<const char *>(positions), sizeof(positions))
            + QByteArray(reinterpret_cast<const char *>(joints), sizeof(joints))
            + QByteArray(reinterpret_cast<const char *>(weights), sizeof(weights));
    const QByteArray gltf = R"({
        "asset": { "version": "2.0" },
        "scene": 0,
        "scenes": [ { "nodes": [ 0, 1 ] } ],
        "nodes": [ { "name": "body", "mesh": 0, "skin": 0 }, { "name": "inScene" }, { "name": "outside" } ],
        "skins": [ { "joints": [ 1, 2 ] } ],
        "meshes": [ { "primitives": [ { "attributes": { "POSITION": 0, "JOINTS_0": 1, "WEIGHTS_0": 2 } } ] } ],
        "buffers": [ { "byteLength": 96, "uri": "data:application/octet-stream;base64,)" + buffer.toBase64() + R"(" } ],
        "bufferViews": [ { "buffer": 0, "byteOffset": 0, "byteLength": 36 },
                         { "buffer": 0, "byteOffset": 36, "byteLength": 12 },
                         { "buffer": 0, "byteOffset": 48, "byteLength": 48 } ],
        "accessors": [ { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                         "min": [ 0, 0, 0 ], "max": [ 1, 1, 0 ] },
                       { "bufferView": 1, "componentType": 5121, "count": 3, "type": "VEC4" },
                       { "bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC4" } ]
    })";
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("skinned.gltf"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(gltf);
    }

    const ImporterChoice importer(false);
    QSSGAssetImportManager importManager;
    Component description;
    QString error;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(".*the skin is dropped")));
    QCOMPARE(importManager.importFile(QUrl::fromLocalFile(path), description, importManager.getOptionsForFile(path),
                                      &error),
             QSSGAssetImportManager::ImportState::Success);
    const auto &resources = description.resources();
    QVERIFY(std::none_of(resources.cbegin(), resources.cend(), [](const Resource *r) { return r->typeName() == "Skin"; }));
    bool skinned = false;
    description.forEachObject([&skinned](Object *object) {
        if (const Property *skin = object->property("skin"); skin && !skin->value().toByteArray().isEmpty())
            skinned = true;
    });
    QVERIFY(!skinned);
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

void tst_SceneDescV2Import::assetQmlOptions_data()
{
    QTest::addColumn<QString>("option");
    QTest::addColumn<QStringList>("present");
    QTest::addColumn<QStringList>("absent");
    QTest::newRow("defaults") << QString()
                              << QStringList { "position: Qt.vector3d(2.5, 0, 0)", "keyframeSource:",
                                               "TimelineAnimation {", "layers: root.layers" }
                              << QStringList { "timelineMap" };
    QTest::newRow("expandValueComponents")
            << QStringLiteral("expandValueComponents")
            << QStringList { "position.x: 2.5", "position.y: 0" } << QStringList { "Qt.vector3d(2.5" };
    QTest::newRow("designStudioWorkarounds")
            << QStringLiteral("designStudioWorkarounds") << QStringList { "x: 2.5" }
            << QStringList { "position: Qt.vector3d(2.5" };
    QTest::newRow("manualAnimations")
            << QStringLiteral("manualAnimations")
            << QStringList { "property var timelineMap: ({ \"spin\": spin })", "property var timelineList: [spin]" }
            << QStringList { "TimelineAnimation {", "enabled: true" };
    QTest::newRow("noBinaryKeyframes") << QStringLiteral("!useBinaryKeyframes")
                                         << QStringList { "Keyframe { frame: 500" }
                                         << QStringList { "keyframeSource:" };
}

// The importer options that shape the component balsam writes.
void tst_SceneDescV2Import::assetQmlOptions()
{
    QFETCH(QString, option);
    QFETCH(QStringList, present);
    QFETCH(QStringList, absent);

    // Balsam's component, as the glTF importer writes it
    const QString path = dataFile(QStringLiteral("animquad.gltf"));
    QSSGAssetImportManager importManager;
    QJsonObject options = importManager.getOptionsForFile(path);
    if (!option.isEmpty()) {
        const bool value = !option.startsWith(u'!');
        const QString name = value ? option : option.mid(1);
        QJsonObject named = options.value(QStringLiteral("options")).toObject();
        QJsonObject entry = named.value(name).toObject();
        QVERIFY2(!entry.isEmpty(), qPrintable(name));
        entry.insert(QStringLiteral("value"), value);
        named.insert(name, entry);
        options.insert(QStringLiteral("options"), named);
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString error;
    QCOMPARE(importManager.importFile(path, QDir(dir.path()), options, &error),
             QSSGAssetImportManager::ImportState::Success);
    QFile file(dir.filePath(QStringLiteral("Animquad.qml")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString qml = QString::fromUtf8(file.readAll());
    for (const QString &text : std::as_const(present))
        QVERIFY2(qml.contains(text), qPrintable(text + u'\n' + qml));
    for (const QString &text : std::as_const(absent))
        QVERIFY2(!qml.contains(text), qPrintable(text + u'\n' + qml));

    QQmlComponent component(&m_engine);
    component.setData("import QtQuick3D\nimport \".\" as Asset\nView3D { Asset.Animquad { } }",
                      QUrl::fromLocalFile(dir.filePath(QStringLiteral("view.qml"))));
    std::unique_ptr<QObject> view(component.create());
    QVERIFY2(view, qPrintable(component.errorString()));
    QCOMPARE(view->findChildren<QQuick3DModel *>().size(), 2);
}

void tst_SceneDescV2Import::runtimeLoaderQuery_data()
{
    assets_data();
}

// RuntimeLoader finds the objects of the asset by their names and paths.
void tst_SceneDescV2Import::runtimeLoaderQuery()
{
    QFETCH(QString, path);
    QFETCH(bool, assimp);
    QVERIFY(!path.isEmpty());
    const ImporterChoice importer(assimp);

    std::unique_ptr<Component> description = import(path);
    if (!description)
        QSKIP("The asset does not import");
    std::unique_ptr<QObject> view = makeView();
    QVERIFY(view);
    QVERIFY(description->createLiveTree(view->findChild<QQuick3DNode *>(QStringLiteral("expected"))));

    // The objects by path: resources at the top, the nodes below the root.
    // Unnamed objects go by their type, which the loader also gives them as
    // their name, as it always did. The nodes come first, so a node is found
    // by a name it shares with a resource.
    const auto nameOf = [](const Object &object) {
        return QString::fromUtf8(object.objectName().isEmpty() ? object.typeName() : object.objectName());
    };
    QList<std::pair<QString, const Object *>> expected;
    const std::function<void(const Node &, const QString &)> collect = [&](const Node &node,
                                                                          const QString &parentPath) {
        const QString nodePath = parentPath + u'/' + nameOf(node);
        expected.append({ nodePath, &node });
        for (const std::unique_ptr<Node> &child : node.children())
            collect(*child, nodePath);
    };
    for (const Node *root : description->roots())
        collect(*root, QString());
    for (const Resource *resource : description->resources()) {
        // Only QtQuick3D objects can be queried (a Timeline is not one).
        if (qobject_cast<QQuick3DObject *>(resource->liveObject()))
            expected.append({ u'/' + nameOf(*resource), resource });
    }

    QQmlComponent component(&m_engine);
    component.setData("import QtQuick3D\nimport QtQuick3D.AssetUtils\nView3D { RuntimeLoader { } }", QUrl());
    std::unique_ptr<QObject> loaderView(component.create());
    QVERIFY2(loaderView, qPrintable(component.errorString()));
    auto *loader = loaderView->findChild<QQuick3DRuntimeLoader *>();
    QVERIFY(loader);
    loader->setSource(QUrl::fromLocalFile(path));
    QCOMPARE(loader->status(), QQuick3DRuntimeLoader::Status::Success);

    const auto describe = [](const QObject *object, const QString &name) {
        if (!object)
            return QStringLiteral("null");
        return QString::fromLatin1(object->metaObject()->className()) + u' ' + name;
    };
    QSet<QString> seen;
    QHash<QString, const QQuick3DObject *> firstByName;
    QSSGRuntimeObjectTypeMap types;
    for (const auto &[objectPath, object] : std::as_const(expected)) {
        auto *live = qobject_cast<QQuick3DObject *>(object->liveObject());
        QVERIFY2(live, qPrintable(objectPath));
        types.insert(QSSGRenderGraphObjectUtils::getBaseType(QQuick3DObjectPrivate::get(live)->type), live);
        firstByName.tryEmplace(nameOf(*object), live);
        // The first object with a path or name is the one found by it.
        if (seen.contains(objectPath))
            continue;
        seen.insert(objectPath);
        const QQuick3DObject *found = loader->query(objectPath);
        QCOMPARE(describe(found, found ? found->objectName() : QString()), describe(live, nameOf(*object)));
    }
    QVERIFY(!seen.isEmpty());
    for (auto it = firstByName.cbegin(); it != firstByName.cend(); ++it) {
        const QQuick3DObject *byName = loader->query(it.key());
        QCOMPARE(describe(byName, byName ? byName->objectName() : QString()),
                 describe(it.value(), it.key()));
    }
    using Filter = QQuick3DRuntimeLoader::QueryFilter;
    using Type = QSSGRenderGraphObject::Type;
    for (const auto &[filter, type] : { std::pair { Filter::Textures, Type::Image2D },
                                        std::pair { Filter::Materials, Type::PrincipledMaterial },
                                        std::pair { Filter::Nodes, Type::Node },
                                        std::pair { Filter::Cameras, Type::OrthographicCamera },
                                        std::pair { Filter::Lights, Type::DirectionalLight },
                                        std::pair { Filter::Models, Type::Model } }) {
        QCOMPARE(loader->queryAll(filter).size(), types.count(QSSGRenderGraphObjectUtils::getBaseType(type)));
    }
}

void tst_SceneDescV2Import::selfContained()
{
    // The textures of texquad.gltf are a file next to it; the description
    // carries them, so it does not need the source directory after the import.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (const char *name : { "texquad.gltf", "quad.bin", "checker.png" })
        QVERIFY(QFile::copy(dataFile(QString::fromLatin1(name)), dir.filePath(QString::fromLatin1(name))));

    std::unique_ptr<Component> component = import(dir.filePath(QStringLiteral("texquad.gltf")));
    QVERIFY(component);
    const QByteArray cbor = component->toCbor();
    QVERIFY(dir.remove());

    std::unique_ptr<Component> read = Component::fromCbor(cbor);
    QVERIFY(read);
    QVERIFY(read->payloadNames().contains(QStringLiteral("maps/checker.png")));
    bool meshes = false;
    for (const QString &name : read->payloadNames())
        meshes |= name.startsWith(QStringLiteral("meshes/"));
    QVERIFY(meshes);

    std::unique_ptr<QObject> view = makeView();
    QVERIFY(view);
    QVERIFY(read->createLiveTree(view->findChild<QQuick3DNode *>(QStringLiteral("actual"))));
    bool foundTexture = false;
    read->forEachObject([&](Object *object) {
        if (auto *texture = qobject_cast<QQuick3DTexture *>(object->liveObject())) {
            foundTexture = true;
            QVERIFY(hasTextureData(texture));
        }
    });
    QVERIFY(foundTexture);
}

void tst_SceneDescV2Import::referencedImageFiles_data()
{
    QTest::addColumn<bool>("assimp");
    QTest::newRow("native") << false;
    QTest::newRow("assimp") << true;
}

// With the option a live tree sets, a texture refers to the image file it
// is made from instead of carrying a copy, and the asset is otherwise
// imported as without it.
void tst_SceneDescV2Import::referencedImageFiles()
{
    QFETCH(bool, assimp);
    const ImporterChoice importer(assimp);
    const QString file = dataFile(QStringLiteral("texquad.gltf"));
    QVERIFY(!file.isEmpty());

    const QJsonObject options = QSSGSceneDescV2::setReferencesImageFiles({}, true);
    QVERIFY(QSSGSceneDescV2::referencesImageFiles(options));
    QVERIFY(!QSSGSceneDescV2::referencesImageFiles(QSSGSceneDescV2::setReferencesImageFiles(options, false)));
    std::unique_ptr<Component> referencing = import(file, options);
    QVERIFY(referencing);
    std::unique_ptr<Component> carrying = import(file);
    QVERIFY(carrying);

    for (const QString &name : referencing->payloadNames()) {
        QVERIFY2(!name.startsWith(QStringLiteral("maps/")), qPrintable(name));
        QCOMPARE(referencing->payload(name), carrying->payload(name));
    }
    QVERIFY(carrying->payloadNames().contains(QStringLiteral("maps/checker.png")));
    QCOMPARE(referencing->payloadNames().size(), carrying->payloadNames().size() - 1);

    QUrl source;
    referencing->forEachObject([&](Object *object) {
        if (object->typeName() == "Texture")
            source = object->property("source")->value().toUrl();
    });
    QVERIFY(source.isLocalFile());
    QCOMPARE(QFileInfo(source.toLocalFile()).canonicalFilePath(),
             QFileInfo(dataFile(QStringLiteral("checker.png"))).canonicalFilePath());

    std::unique_ptr<QObject> view = makeView();
    QVERIFY(view);
    QVERIFY(referencing->createLiveTree(view->findChild<QQuick3DNode *>(QStringLiteral("actual"))));
    bool foundTexture = false;
    referencing->forEachObject([&](Object *object) {
        if (auto *texture = qobject_cast<QQuick3DTexture *>(object->liveObject())) {
            foundTexture = true;
            QCOMPARE(texture->source(), source);
            QVERIFY(hasTextureData(texture));
        }
    });
    QVERIFY(foundTexture);

    // A resource path becomes a qrc: URL.
    QCOMPARE(QSSGSceneDescV2::fileUrl(QStringLiteral(":/models/checker.png")),
             QUrl(QStringLiteral("qrc:/models/checker.png")));
}

void tst_SceneDescV2Import::qmlExport()
{
    std::unique_ptr<Component> component = import(dataFile(QStringLiteral("simpleskin.gltf")));
    QVERIFY(component);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + u'/');
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    const QString qml = toQml(*component, options);
    QVERIFY(!qml.isEmpty());

    QQmlComponent qmlComponent(&m_engine);
    qmlComponent.setData(qml.toUtf8(), baseUrl.resolved(QUrl(QStringLiteral("scene.qml"))));
    std::unique_ptr<QObject> root(qmlComponent.create());
    QVERIFY2(root, qPrintable(qmlComponent.errorString() + u'\n' + qml));
    const QList<QQuick3DModel *> models = root->findChildren<QQuick3DModel *>();
    QVERIFY(!models.isEmpty());
    for (QQuick3DModel *model : models) {
        const QUrl source = qmlContext(model)->resolvedUrl(model->source());
        QVERIFY2(meshSize(QUrl(source.toLocalFile())) > 0, qPrintable(source.toString()));
    }
}

void tst_SceneDescV2Import::animations()
{
    std::unique_ptr<Component> component = import(dataFile(QStringLiteral("animquad.gltf")));
    QVERIFY(component);

    int groups = 0;
    for (const Resource *resource : component->resources()) {
        if (resource->typeName() != "Timeline")
            continue;
        for (const auto &owned : resource->ownedObjects(QByteArrayLiteral("keyframeGroups"))) {
            const auto *group = dynamic_cast<const KeyframeGroup *>(owned.get());
            QVERIFY(group);
            QVERIFY(group->keyCount() > 0);
            QVERIFY(component->objectById(group->targetId()));
            ++groups;
        }
    }
    QVERIFY(groups > 0);

    std::unique_ptr<QObject> view = makeView();
    QVERIFY(view);
    QVERIFY(component->createLiveTree(view->findChild<QQuick3DNode *>(QStringLiteral("actual"))));
}

static std::unique_ptr<Component> makeAssetImporterScene(const QString &file)
{
    auto scene = std::make_unique<Component>();
    auto root = std::make_unique<Node>(QByteArrayLiteral("Node"));
    root->setId("root");
    auto importer = std::make_unique<AssetImporter>(QUrl::fromLocalFile(file));
    importer->setId("asset");
    importer->setProperty("position", QVector3D(10, 0, 0));
    root->addChild(std::move(importer));
    scene->addRoot(std::move(root));
    scene->rebuildIndex();
    return scene;
}

void tst_SceneDescV2Import::assetImportOptions()
{
    const QString file = dataFile(QStringLiteral("texquad.gltf"));
    QSSGAssetImportManager importManager;
    const QJsonObject defaults = importManager.getOptionsForFile(file);
    const QJsonObject defaultNamed = defaults.value(QStringLiteral("options")).toObject();
    QVERIFY(defaultNamed.contains(QStringLiteral("globalScaleValue")));
    QCOMPARE(QSSGSceneDescV2::assetImportOptions(file, {}), defaults);

    // A value replaces the default next to the option's description; the
    // other options keep their defaults.
    const QVariantMap values{ { QStringLiteral("globalScaleValue"), 100.0 } };
    const QJsonObject options = QSSGSceneDescV2::assetImportOptions(file, values);
    const QJsonObject named = options.value(QStringLiteral("options")).toObject();
    QCOMPARE(named.keys(), defaultNamed.keys());
    for (auto it = defaultNamed.constBegin(); it != defaultNamed.constEnd(); ++it) {
        QJsonObject expected = it.value().toObject();
        if (it.key() == QLatin1StringView("globalScaleValue"))
            expected.insert(QStringLiteral("value"), 100.0);
        QCOMPARE(named.value(it.key()).toObject(), expected);
    }
    QJsonObject rest = options;
    rest.remove(QStringLiteral("options"));
    QJsonObject defaultRest = defaults;
    defaultRest.remove(QStringLiteral("options"));
    QCOMPARE(rest, defaultRest);
}

void tst_SceneDescV2Import::assetImporterLive()
{
    const QString file = dataFile(QStringLiteral("texquad.gltf"));
    std::unique_ptr<Component> scene = makeAssetImporterScene(file);
    auto *importer = static_cast<Node *>(scene->objectById("asset"));
    QVERIFY(isAssetSource(importer->importSource()));
    QVERIFY(!isAssetSource(QUrl::fromLocalFile(QStringLiteral("/a/Thing.qml"))));

    std::unique_ptr<QObject> view = makeView();
    QVERIFY(view);
    QVERIFY(scene->createLiveTree(view->findChild<QQuick3DNode *>(QStringLiteral("actual"))));

    auto *live = qobject_cast<QQuick3DNode *>(importer->liveObject());
    QVERIFY(live);
    QCOMPARE(live->position(), QVector3D(10, 0, 0));
    const Component *imported = importer->importedComponent();
    QVERIFY(imported);
    QVERIFY(!imported->payloadNames().isEmpty());
    // The texture refers to the asset's image file rather than a copy.
    for (const QString &name : imported->payloadNames())
        QVERIFY2(!name.startsWith(QStringLiteral("maps/")), qPrintable(name));
    QList<QQuick3DModel *> models = live->findChildren<QQuick3DModel *>();
    QVERIFY(!models.isEmpty());
    QVERIFY(meshSize(models.front()->source()) > 0);
    QCOMPARE(live->scale(), QVector3D(1, 1, 1));

    // The asset's children are its own; the description does not mirror them.
    QVERIFY(importer->children().empty());

    // A live edit is an override like on any importer.
    live->setPosition(QVector3D(0, 5, 0));
    QCOMPARE(importer->property("position")->value().value<QVector3D>(), QVector3D(0, 5, 0));

    // Reload builds a fresh instance from the file, keeping the overrides.
    QPointer<QQuick3DNode> oldLive = live;
    QVERIFY(importer->reloadImport());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!oldLive);
    live = qobject_cast<QQuick3DNode *>(importer->liveObject());
    QVERIFY(live);
    QCOMPARE(live->position(), QVector3D(0, 5, 0));
    QVERIFY(importer->importedComponent());
    QVERIFY(!live->findChildren<QQuick3DModel *>().isEmpty());

    // The description goes with the live objects.
    std::unique_ptr<Node> removed = scene->roots().front()->removeChild(importer);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!removed->importedComponent());

    // A round trip keeps the source, the options and the overrides only.
    removed->setImportOptions({ { QStringLiteral("globalScale"), true },
                                { QStringLiteral("globalScaleValue"), 100.0 } });
    scene->roots().front()->addChild(std::move(removed));
    std::unique_ptr<Component> read = Component::fromCbor(scene->toCbor());
    QVERIFY(read);
    const Object *readImporter = read->objectById("asset");
    QVERIFY(readImporter);
    QCOMPARE(readImporter->kind(), Object::Kind::Importer);
    QCOMPARE(readImporter->importSource(), QUrl::fromLocalFile(file));
    const QVariantMap readOptions = static_cast<const Node *>(readImporter)->importOptions();
    QCOMPARE(readOptions.value(QStringLiteral("globalScaleValue")).toDouble(), 100.0);
    QVERIFY(read->payloadNames().isEmpty());

    // The options reach the importer, which scales the asset's root.
    auto *scaledLive = qobject_cast<QQuick3DNode *>(scene->objectById("asset")->liveObject());
    QVERIFY(scaledLive);
    QCOMPARE(scaledLive->scale(), QVector3D(100, 100, 100));
}

void tst_SceneDescV2Import::qmlExportAssetImporter()
{
    const QString file = dataFile(QStringLiteral("texquad.gltf"));
    std::unique_ptr<Component> scene = makeAssetImporterScene(file);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + u'/');
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    const QString qml = toQml(*scene, options);
    QVERIFY2(qml.contains(QLatin1StringView("import QtQuick3D.AssetUtils")), qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1StringView("RuntimeLoader {")), qPrintable(qml));
    const QString relative = QDir(dir.path()).relativeFilePath(file);
    QVERIFY2(qml.contains(QStringLiteral("source: \"%1\"").arg(relative)), qPrintable(qml));

    QFile out(dir.filePath(QStringLiteral("Scene.qml")));
    QVERIFY(out.open(QIODevice::WriteOnly));
    out.write(qml.toUtf8());
    out.close();

    // A RuntimeLoader needs to be in a View3D.
    QQmlComponent component(&m_engine);
    component.setData("import QtQuick3D\nView3D { Scene { } }", baseUrl.resolved(QUrl(QStringLiteral("view.qml"))));
    std::unique_ptr<QObject> view(component.create());
    QVERIFY2(view, qPrintable(component.errorString()));
    QObject *loader = nullptr;
    for (QObject *object : view->findChildren<QObject *>()) {
        if (QByteArrayView(object->metaObject()->className()) == "QQuick3DRuntimeLoader")
            loader = object;
    }
    QVERIFY(loader);
    QCOMPARE(loader->property("status").toInt(), 1); // RuntimeLoader.Success
    QCOMPARE(loader->property("position").value<QVector3D>(), QVector3D(10, 0, 0));
    QVERIFY(!loader->findChildren<QQuick3DModel *>().isEmpty());
}

// An asset carried in the document: the importer's source is a payload,
// and the files it refers to are payloads in the same folder.
void tst_SceneDescV2Import::assetImporterFromPayloads()
{
    auto scene = std::make_unique<Component>();
    for (const char *name : { "texquad.gltf", "quad.bin", "checker.png" }) {
        QFile file(dataFile(QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(scene->setPayload(QStringLiteral("sources/texquad/") + QString::fromLatin1(name), file.readAll()));
    }
    QVERIFY(scene->setPayload(QStringLiteral("sources/other.bin"), QByteArray("unrelated")));
    QCOMPARE(scene->payloadFolder(QStringLiteral("sources/texquad/texquad.gltf")).size(), 3);

    auto root = std::make_unique<Node>(QByteArrayLiteral("Node"));
    root->setId("root");
    const QUrl source = Component::payloadUrl(QStringLiteral("sources/texquad/texquad.gltf"));
    auto importer = std::make_unique<AssetImporter>(source);
    importer->setId("asset");
    root->addChild(std::move(importer));
    scene->addRoot(std::move(root));
    scene->rebuildIndex();

    // It survives a round trip, and builds from the payloads alone.
    std::unique_ptr<Component> read = Component::fromCbor(scene->toCbor());
    QVERIFY(read);
    std::unique_ptr<QObject> view = makeView();
    QVERIFY(view);
    QVERIFY(read->createLiveTree(view->findChild<QQuick3DNode *>(QStringLiteral("actual"))));
    auto *asset = static_cast<Node *>(read->objectById("asset"));
    auto *live = qobject_cast<QQuick3DNode *>(asset->liveObject());
    QVERIFY(live);
    const QList<QQuick3DModel *> models = live->findChildren<QQuick3DModel *>();
    QVERIFY(!models.isEmpty());
    QVERIFY(meshSize(models.front()->source()) > 0);
    QVERIFY(asset->reloadImport());
    QVERIFY(asset->liveObject());

    // The export writes the folder, and the scene loads from it.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + u'/');
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    const QString qml = toQml(*read, options);
    QVERIFY2(qml.contains(QLatin1StringView("source: \"sources/texquad/texquad.gltf\"")), qPrintable(qml));
    for (const char *name : { "texquad.gltf", "quad.bin", "checker.png" })
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("sources/texquad/") + QString::fromLatin1(name))));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("sources/other.bin"))));

    // The copy an instantiation imports from goes once the import is done.
    const QUrl copy = read->livePayloadFolderUrl(QStringLiteral("sources/texquad/texquad.gltf"));
    QVERIFY(QFileInfo::exists(copy.toLocalFile()));
    const QString copyDir = QFileInfo(copy.toLocalFile()).absolutePath();
    QVERIFY(QFileInfo::exists(copyDir + QStringLiteral("/quad.bin")));
    read->releaseLivePayloadFolder(copy);
    QVERIFY(!QFileInfo::exists(copyDir));

    // At the top level, the asset's folder is the other top level payloads.
    auto top = std::make_unique<Component>();
    for (const char *name : { "texquad.gltf", "quad.bin", "checker.png" }) {
        QFile file(dataFile(QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(top->setPayload(QString::fromLatin1(name), file.readAll()));
    }
    QVERIFY(top->setPayload(QStringLiteral("elsewhere/other.bin"), QByteArray("unrelated")));
    QCOMPARE(top->payloadFolder(QStringLiteral("texquad.gltf")).size(), 3);
    auto topRoot = std::make_unique<Node>(QByteArrayLiteral("Node"));
    auto topImporter = std::make_unique<AssetImporter>(Component::payloadUrl(QStringLiteral("texquad.gltf")));
    topImporter->setId("asset");
    topRoot->addChild(std::move(topImporter));
    top->addRoot(std::move(topRoot));
    top->rebuildIndex();
    std::unique_ptr<QObject> topView = makeView();
    QVERIFY(topView);
    QVERIFY(top->createLiveTree(topView->findChild<QQuick3DNode *>(QStringLiteral("actual"))));
    auto *topLive = qobject_cast<QQuick3DNode *>(top->objectById("asset")->liveObject());
    QVERIFY(topLive);
    QVERIFY(!topLive->findChildren<QQuick3DModel *>().isEmpty());
}

QTEST_MAIN(tst_SceneDescV2Import)

#include "tst_scenedescv2import.moc"
