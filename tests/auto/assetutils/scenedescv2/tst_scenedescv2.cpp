// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QSignalSpy>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/qqmlextensionplugin.h>

#include <QtGui/qcolor.h>
#include <QtGui/qvector2d.h>
#include <QtGui/qvector3d.h>
#include <QtGui/qvector4d.h>
#include <QtGui/qquaternion.h>
#include <QtGui/qmatrix4x4.h>

#include <QtQml/qqmllist.h>
#include <QtQuick/qquickitem.h>
#include <QtQuick3D/qquick3dobject.h>
#include <QtQuick3D/private/qquick3dobject_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrendernode_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderbuffermanager_p.h>
#include <QtQuick3DUtils/private/qssgmesh_p.h>
#include <QtQuick/qquickview.h>
#include <QtQuick/qsgrendererinterface.h>
#include <QtQuick3D/private/qquick3dmaterial_p.h>
#include <QtQuick3D/private/qquick3dmodel_p.h>
#include <QtQuick3D/private/qquick3dnode_p.h>
#include <QtQuick3D/private/qquick3ditem2d_p.h>
#include <QtQuick3D/private/qquick3dtexture_p.h>
#include <QtQml/private/qqmlmetatype_p.h>
#include <QtQml/private/qqmltype_p.h>
#include <QtGui/qfont.h>
#include <QtCore/qjsonarray.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qregularexpression.h>

#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2keyframes_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2edit_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2qml_p.h>
#include <QtCore/qeasingcurve.h>

#include <QtCore/qcborstreamwriter.h>
#include <QtCore/qdatastream.h>
#include <QtCore/qdir.h>
#include <QtCore/qjsonarray.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qtemporarydir.h>
#include <QtGui/qimage.h>
#include <QtCore/qbuffer.h>

#ifdef QT_STATIC
// Static builds need the QML plugins explicitly imported, since the test loads
// "import QtQuick3D" via QQmlComponent::setData() at runtime and the import
// scanner cannot discover them from the C++ sources.
Q_IMPORT_QML_PLUGIN(QtQuick2Plugin)
Q_IMPORT_QML_PLUGIN(QQuick3DPlugin)
#endif

using namespace QSSGSceneDescV2;

// A node that does its work on completion, as a particle system does.
class CompletionProbe : public QQuick3DNode
{
    Q_OBJECT
public:
    int begun = 0;
    int completed = 0;
    void classBegin() override
    {
        ++begun;
        QQuick3DNode::classBegin();
    }
    void componentComplete() override
    {
        ++completed;
        QQuick3DNode::componentComplete();
    }
};

// Holds a component, as a ModelParticle3D holds its delegate, and makes one
// instance from every component it is given.
class TemplateProbe : public QQuick3DObject
{
    Q_OBJECT
    Q_PROPERTY(QQmlComponent *delegate READ delegate WRITE setDelegate NOTIFY delegateChanged)
public:
    QQmlComponent *delegate() const { return m_delegate; }
    void setDelegate(QQmlComponent *delegate)
    {
        if (m_delegate == delegate)
            return;
        m_delegate = delegate;
        ++changes;
        delete instance;
        instance = delegate ? delegate->create(delegate->creationContext()) : nullptr;
        emit delegateChanged();
    }
    int changes = 0;
    QPointer<QObject> instance;
Q_SIGNALS:
    void delegateChanged();

private:
    QPointer<QQmlComponent> m_delegate;
};

// A gadget a document can nest in itself, member by member.
struct DepthGadget
{
    Q_GADGET
    Q_PROPERTY(int value MEMBER value)
public:
    int value = 0;
};

// Holds a plain list of nodes, as a ParticleSceneShape3D its excludedNodes.
class NodeListProbe : public QQuick3DNode
{
    Q_OBJECT
    Q_PROPERTY(QList<QQuick3DNode *> nodes READ nodes WRITE setNodes NOTIFY nodesChanged)
public:
    QList<QQuick3DNode *> nodes() const { return m_nodes; }
    void setNodes(const QList<QQuick3DNode *> &nodes)
    {
        if (m_nodes == nodes)
            return;
        m_nodes = nodes;
        emit nodesChanged();
    }
Q_SIGNALS:
    void nodesChanged();

private:
    QList<QQuick3DNode *> m_nodes;
};

// A node an object makes for its own use; never registered with QML.
class InternalNode : public QQuick3DNode
{
    Q_OBJECT
};

class tst_SceneDescV2 : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void typeResolution();
    void typeResolutionIgnoresDocuments();
    void detachedValues();
    void cborRoundTrip();
    void objectReferences();

    // Phase 2: live sync.
    void createFromDescription();
    void quick3dObjectsAreCompleted();
    void pushDescToObject();
    void observeObjectToDesc();
    void structuralDescToObject();
    void structuralObjToDesc();
    void removedLiveChildLeavesIndex();
    void removeChildLeavesIndex();
    void takenNodeLeavesIndex();
    void indexWithoutLiveTree();
    void liveObjectDestroyedOutside();
    void rebindAfterOutsideTeardown();
    void invalidModuleUri();
    void liveTeardownKeepsDescription();
    void noInfiniteLoopProperty();
    void detachReverts();

    // Phase 2b: serialization hardening.
    void valueTypesRoundTrip();
    void variantContainersRoundTrip();
    void refusedStreamTypes();
    void builtinTypesRoundTrip();
    void versionCheck();
    void malformedDocument();
    void truncatedDocument();
    void deeplyNestedDocument();
    void fuzzRegressions_data();
    void fuzzRegressions();

    // Phase 3: QML export.
    void qmlExportText();
    void qmlExportMultipleRoots();
    void qmlExportLoads();
    void qmlExportModules();
    void qmlExportRejectsInvalidNames();
    void qmlExportLayers();
    void qmlExportSkipsCustomObjects();
    void qmlExportAssetOptions_data();
    void qmlExportAssetOptions();
    void qmlExportAssetKeepsFileOnFailure();
    void qmlExportDefaultFont();
    void qmlExportMaterialVariants();
    void editReplacesVariantMaterials();
    void qmlExportLayersWithoutRootId();
    void qmlExportFont();
    void declaredProperties();

    // Phase 4: importers.
    void importerRoundTrip();
    void qmlImporterLive();
    void importerRootNotInScene();
    void nonSceneNodeChildren();
    void qmlExportImporter();
    void qmlExportImporterInvalidName();
    void qmlImporter2DLive();
    void qmlExportImporter2D();
    void reloadImportLive();
    void reloadImportChangesKind();
    void reloadImportFailure();
    void replaceImporterLive();

    // Phase 5: imported resources.
    void resourceImporterRoundTrip();
    void relativeUrlRoundTrip();
    void qmlResourceImporterLive();
    void qmlImporterDeclaredPropertyMirrored();
    void aliasPropertiesStayConsistent();
    void reloadResourceImportLive();
    void qmlExportResourceImporter();
    void qmlExportDeclaredImportedType();
    void qmlExportResourceRoot();
    void qmlExportDeclaredNames();

    void liveSubtreeAttachesToRenderGraph();
    void unpackSequenceRenders();
    void removeObjects();
    void insertChildAndOldValue();
    void cloneSubtree();
    void editDeleteJointDropsSkin();
    void editTexturePayloadName();

    // Keyframe animation
    void keyframeGroupRoundTrip();
    void keyframeHoldAndPacking();
    void easingPropertyRoundTrip();
    void timelineLiveEvaluation();
    void liveKeyEditReevaluates();
    void timelineSyncPolicy();
    void removeTargetReleasesLiveReference();
    void ownedObjectsLive();
    void templates();
    void templatesLive();
    void templateHolders();
    void templateInstanceReferences();
    void objectSequences();
    void inlineObjects();
    void proceduralMeshLists();
    void timelineAnimationRuns();
    void reloadImportRepushesReferences();
    void parentReferenceFollowsChild();
    void failedReloadClearsReferences();
    void qmlExportTimeline();
    void qmlExportKeyframeFiles();
    void blendTreeRoundTripAndExport();

    // Payloads
    void payloadRoundTrip();
    void payloadNames();
    void qmlExportPayloads();
    void payloadsLive();
    void dropPayloadData();

private:
    bool m_quick3dRegistered = false;
};

// View3D needs Qt Quick to render through the RHI, which a platform such as
// offscreen, or the software backend, does not.
static bool isRunningOnRhi()
{
    static const bool rhi = [] {
        QQuickView view;
        view.show();
        if (!QTest::qWaitForWindowExposed(&view))
            return false;
        return QSGRendererInterface::isApiRhiBased(view.rendererInterface()->graphicsApi());
    }();
    return rhi;
}

void tst_SceneDescV2::initTestCase()
{
    // The reload tests rewrite a document within the same second; the disk
    // cache keys on the file's timestamp and would serve the old version.
    qputenv("QML_DISABLE_DISK_CACHE", "1");
    // It makes its instances through QQmlComponent::create(), as the particle
    // delegates do.
    Object::registerTemplateProperty("TemplateProbe", "delegate");
    // Force registration of the QtQuick3D QML types so Factory can resolve
    // element names to QMetaObjects. If the plugins are unavailable, the
    // type-resolution test is skipped while the (de)serialization tests still
    // run, since they do not depend on resolution.
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick3D; Node { }", QUrl());
    std::unique_ptr<QObject> object(component.create());
    m_quick3dRegistered = object != nullptr;
    if (!m_quick3dRegistered)
        qWarning() << "QtQuick3D not importable:" << component.errorString();
}

void tst_SceneDescV2::typeResolution()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    const QMetaObject *model = Factory::resolveMetaObject("Model");
    QVERIFY(model != nullptr);
    QCOMPARE(QByteArray(model->className()), QByteArray("QQuick3DModel"));

    const QMetaObject *material = Factory::resolveMetaObject("PrincipledMaterial");
    QVERIFY(material != nullptr);
    QCOMPARE(QByteArray(material->className()), QByteArray("QQuick3DPrincipledMaterial"));

    QVERIFY(Factory::resolveMetaObject("Texture") != nullptr);

    // An unknown element name resolves to nullptr rather than crashing.
    QCOMPARE(Factory::resolveMetaObject("ThisTypeDoesNotExist"), nullptr);

    // Reverse lookup: the named creatable type for a metaobject, also through
    // subclasses and composite instances, and never an anonymous revision.
    QByteArray module;
    QCOMPARE(Factory::resolveElementName(&QQuick3DNode::staticMetaObject, &module), QByteArray("Node"));
    QCOMPARE(module, QByteArray("QtQuick3D"));
    QCOMPARE(Factory::resolveElementName(model), QByteArray("Model"));
    QCOMPARE(Factory::resolveElementName(&QObject::staticMetaObject), QByteArray("QtObject"));
    {
        QQmlEngine engine;
        QQmlComponent composite(&engine);
        composite.setData("import QtQuick3D; Node { Model { } }", QUrl());
        std::unique_ptr<QObject> instance(composite.create());
        QVERIFY(instance);
        QCOMPARE(Factory::resolveElementName(instance->metaObject()), QByteArray("Node"));
    }

    // With a module the lookup is exact first, then falls back to the element
    // name so a description from an unavailable module still resolves.
    QCOMPARE(Factory::resolveMetaObject("Model", "QtQuick3D"), model);
    QCOMPARE(Factory::resolveMetaObject("Model", "No.Such.Module"), model);
    QCOMPARE(Factory::resolveMetaObject("ThisTypeDoesNotExist", "QtQuick3D"), nullptr);
}

// A QML document named like a QtQuick3D type, as balsam names an asset's
// component after its file, does not stand in for the type.
void tst_SceneDescV2::typeResolutionIgnoresDocuments()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile document(dir.filePath(QStringLiteral("DirectionalLight.qml")));
    QVERIFY(document.open(QIODevice::WriteOnly));
    document.write("import QtQuick3D\nNode { }\n");
    document.close();

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick3D\nimport \".\" as Asset\nNode { Asset.DirectionalLight { } }",
                      QUrl::fromLocalFile(dir.filePath(QStringLiteral("view.qml"))));
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));

    const QMetaObject *light = Factory::resolveMetaObject("DirectionalLight");
    QVERIFY(light);
    QCOMPARE(QByteArray(light->className()), QByteArray("QQuick3DDirectionalLight"));
    std::unique_ptr<QObject> created(Factory::create("DirectionalLight"));
    QVERIFY(created);
    QCOMPARE(QByteArray(created->metaObject()->className()), QByteArray("QQuick3DDirectionalLight"));
}

void tst_SceneDescV2::detachedValues()
{
    // With no live QObject attached, property reads/writes operate purely on the
    // description's own storage.
    Object obj("Model");
    QVERIFY(obj.liveObject() == nullptr);

    obj.setProperty("opacity", 0.5f);
    const Property *p = obj.property("opacity");
    QVERIFY(p != nullptr);
    QCOMPARE(p->value().toFloat(), 0.5f);

    // Updating an existing property replaces its value in place.
    obj.setProperty("opacity", 1.0f);
    QCOMPARE(obj.property("opacity")->value().toFloat(), 1.0f);
    QCOMPARE(obj.properties().size(), size_t(1));

    QCOMPARE(obj.property("missing"), nullptr);
}

void tst_SceneDescV2::cborRoundTrip()
{
    Component scene;

    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    rootPtr->setObjectName("rootNode");
    rootPtr->setProperty("position", QVariant::fromValue(QVector3D(1.0f, 2.0f, 3.0f)));
    Node *root = scene.addRoot(std::move(rootPtr));

    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("model1");
    modelPtr->setModule("QtQuick3D");
    modelPtr->setProperty("visible", true);
    modelPtr->setProperty("instanceCount", 42);
    modelPtr->setProperty("opacity", 0.75f);
    modelPtr->setProperty("name", QStringLiteral("hello"));
    modelPtr->setProperty("source", QVariant(QUrl("qrc:/meshes/cube.mesh")), Property::IsUrl);
    modelPtr->setProperty("scale", QVariant::fromValue(QVector2D(2.0f, 4.0f)));
    modelPtr->setProperty("rotation", QVariant::fromValue(QQuaternion(1.0f, 0.0f, 0.0f, 0.0f)));
    modelPtr->setProperty("tint", QVariant::fromValue(QColor(12, 34, 56, 78)));
    modelPtr->setProperty("bounds", QVariant::fromValue(QVector4D(1.0f, 2.0f, 3.0f, 4.0f)));
    // An enum/flag stored as an int, tagged so consumers know to map it.
    modelPtr->setProperty("tessellationMode", 2, Property::IsEnumFlag);
    root->addChild(std::move(modelPtr));

    auto matPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    matPtr->setId("mat1");
    matPtr->setProperty("baseColor", QVariant::fromValue(QColor(255, 128, 0)));
    scene.addResource(std::move(matPtr));

    const QByteArray data = scene.toCbor();
    QVERIFY(!data.isEmpty());

    std::unique_ptr<Component> loaded = Component::fromCbor(data);
    QVERIFY(loaded != nullptr);

    // Structure.
    QCOMPARE(loaded->roots().size(), size_t(1));
    QCOMPARE(loaded->resources().size(), size_t(1));

    Node *loadedRoot = loaded->roots().front();
    QCOMPARE(loadedRoot->id(), QByteArray("root"));
    QCOMPARE(loadedRoot->objectName(), QByteArray("rootNode"));
    QCOMPARE(loadedRoot->typeName(), QByteArray("Node"));
    QCOMPARE(loadedRoot->property("position")->value(), QVariant::fromValue(QVector3D(1, 2, 3)));

    QCOMPARE(loadedRoot->children().size(), size_t(1));
    Node *loadedModel = loadedRoot->children().front().get();
    QCOMPARE(loadedModel->id(), QByteArray("model1"));
    QCOMPARE(loadedModel->typeName(), QByteArray("Model"));
    QCOMPARE(loadedModel->module(), QByteArray("QtQuick3D"));
    QCOMPARE(loadedRoot->module(), QByteArray()); // unspecified stays unspecified
    QCOMPARE(loadedModel->parent(), loadedRoot);

    // Each tagged value kind round-trips with its type and value preserved.
    QCOMPARE(loadedModel->property("visible")->value(), QVariant(true));
    QCOMPARE(loadedModel->property("visible")->value().metaType().id(), int(QMetaType::Bool));
    QCOMPARE(loadedModel->property("instanceCount")->value(), QVariant(42));
    QCOMPARE(loadedModel->property("instanceCount")->value().metaType().id(), int(QMetaType::Int));
    QCOMPARE(loadedModel->property("opacity")->value(), QVariant(0.75f));
    QCOMPARE(loadedModel->property("opacity")->value().metaType().id(), int(QMetaType::Float));
    QCOMPARE(loadedModel->property("name")->value(), QVariant(QStringLiteral("hello")));
    QCOMPARE(loadedModel->property("source")->value().toUrl(), QUrl("qrc:/meshes/cube.mesh"));
    QVERIFY(loadedModel->property("source")->flags().testFlag(Property::IsUrl));
    QCOMPARE(loadedModel->property("scale")->value(), QVariant::fromValue(QVector2D(2, 4)));
    QCOMPARE(loadedModel->property("rotation")->value(), QVariant::fromValue(QQuaternion(1, 0, 0, 0)));
    QCOMPARE(loadedModel->property("tint")->value(), QVariant::fromValue(QColor(12, 34, 56, 78)));
    QCOMPARE(loadedModel->property("bounds")->value(), QVariant::fromValue(QVector4D(1, 2, 3, 4)));

    const Property *tess = loadedModel->property("tessellationMode");
    QCOMPARE(tess->value(), QVariant(2));
    QVERIFY(tess->flags().testFlag(Property::IsEnumFlag));

    Resource *loadedMat = loaded->resources().front();
    QCOMPARE(loadedMat->id(), QByteArray("mat1"));
    QCOMPARE(loadedMat->typeName(), QByteArray("PrincipledMaterial"));
    QCOMPARE(loadedMat->property("baseColor")->value(), QVariant::fromValue(QColor(255, 128, 0)));
}

void tst_SceneDescV2::objectReferences()
{
    Component scene;

    // A resource defined after the model that references it, to exercise
    // forward references being resolved in the second pass.
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("model1");
    modelPtr->setProperty("material", QVariant(QByteArrayLiteral("mat1")), Property::IsObjectRef);
    modelPtr->setProperty("materials",
                          QVariant::fromValue(QByteArrayList{ QByteArrayLiteral("mat1"), QByteArrayLiteral("mat2") }),
                          Property::IsObjectRefList);
    scene.addRoot(std::move(modelPtr));

    auto mat1 = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    mat1->setId("mat1");
    scene.addResource(std::move(mat1));
    auto mat2 = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    mat2->setId("mat2");
    scene.addResource(std::move(mat2));

    const QByteArray data = scene.toCbor();
    std::unique_ptr<Component> loaded = Component::fromCbor(data);
    QVERIFY(loaded != nullptr);

    Node *model = loaded->roots().front();

    const Property *matRef = model->property("material");
    QVERIFY(matRef->flags().testFlag(Property::IsObjectRef));
    Object *resolved = loaded->resolveReference(*matRef);
    QVERIFY(resolved != nullptr);
    QCOMPARE(resolved->id(), QByteArray("mat1"));

    const Property *matList = model->property("materials");
    QVERIFY(matList->flags().testFlag(Property::IsObjectRefList));
    const QByteArrayList ids = matList->value().value<QByteArrayList>();
    QCOMPARE(ids.size(), 2);
    QVERIFY(loaded->objectById(ids.at(0)) != nullptr);
    QVERIFY(loaded->objectById(ids.at(1)) != nullptr);
    QCOMPARE(loaded->objectById("mat2")->id(), QByteArray("mat2"));

    // An id with no matching object resolves to nullptr.
    QCOMPARE(loaded->objectById("nope"), nullptr);
}

// Creates a parentless QQuick3DObject ("Node") to serve as the scene root that
// a live tree is parented under. Returned object is owned by the caller.
static QObject *makeSceneParent()
{
    return Factory::create(QByteArrayLiteral("Node"));
}

void tst_SceneDescV2::quick3dObjectsAreCompleted()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    qmlRegisterType<CompletionProbe>("SceneDescV2Test", 1, 0, "CompletionProbe");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    const auto makeProbe = [](const QByteArray &id) {
        auto probe = std::make_unique<Node>(QByteArrayLiteral("CompletionProbe"));
        probe->setModule("SceneDescV2Test");
        probe->setId(id);
        return probe;
    };

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    Node *first = root->addChild(makeProbe("first"));
    QVERIFY(scene.createLiveTree(sceneParent));

    auto *probe = qobject_cast<CompletionProbe *>(first->liveObject());
    QVERIFY(probe);
    QCOMPARE(probe->begun, 1);
    QCOMPARE(probe->completed, 1);

    // One added to the live tree later is completed too.
    Node *second = root->addChild(makeProbe("second"));
    auto *added = qobject_cast<CompletionProbe *>(second->liveObject());
    QVERIFY(added);
    QCOMPARE(added->begun, 1);
    QCOMPARE(added->completed, 1);
}

void tst_SceneDescV2::createFromDescription()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));

    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("model1");
    modelPtr->setProperty("materials",
                          QVariant::fromValue(QByteArrayList{ QByteArrayLiteral("mat1") }),
                          Property::IsObjectRefList);
    root->addChild(std::move(modelPtr));

    auto matPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    matPtr->setId("mat1");
    scene.addResource(std::move(matPtr));

    QQuick3DObject *liveRoot = scene.createLiveTree(sceneParent);
    QVERIFY(liveRoot);
    QCOMPARE(QByteArray(liveRoot->metaObject()->className()), QByteArray("QQuick3DNode"));

    QObject *liveModel = scene.roots().front()->children().front()->liveObject();
    QVERIFY(liveModel);
    QCOMPARE(QByteArray(liveModel->metaObject()->className()), QByteArray("QQuick3DModel"));

    QObject *liveMat = scene.resources().front()->liveObject();
    QVERIFY(liveMat);

    // Attaching records the module the types were found in.
    QCOMPARE(root->module(), QByteArray("QtQuick3D"));
    QCOMPARE(scene.resources().front()->module(), QByteArray("QtQuick3D"));

    // The materials ref-list was resolved into the model's live materials list.
    QQmlListReference matRef(liveModel, "materials");
    QVERIFY(matRef.isValid());
    QCOMPARE(matRef.count(), 1);
    QCOMPARE(matRef.at(0), liveMat);
}

void tst_SceneDescV2::pushDescToObject()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("m");
    Node *model = scene.addRoot(std::move(modelPtr));

    auto matPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    matPtr->setId("mat");
    matPtr->setProperty("baseColorMap", QVariant(QByteArrayLiteral("tex")), Property::IsObjectRef);
    matPtr->setProperty("cullMode", 2, Property::IsEnumFlag);
    Resource *mat = scene.addResource(std::move(matPtr));

    auto texPtr = std::make_unique<Resource>(QByteArrayLiteral("Texture"));
    texPtr->setId("tex");
    Resource *tex = scene.addResource(std::move(texPtr));

    scene.createLiveTree(sceneParent);

    // Scalar value and enum pushed during createLiveTree.
    QObject *liveMat = mat->liveObject();
    QObject *liveTex = tex->liveObject();
    QVERIFY(liveMat && liveTex);
    QCOMPARE(liveMat->property("cullMode").toInt(), 2);
    // Scalar object-ref resolved to the live texture.
    QCOMPARE(liveMat->property("baseColorMap").value<QObject *>(), liveTex);

    // Pushing after attach (via setProperty) propagates to the live object.
    QObject *liveModel = model->liveObject();
    QVERIFY(liveModel);
    model->setProperty("visible", false);
    QCOMPARE(liveModel->property("visible").toBool(), false);
    model->setProperty("opacity", 0.25f);
    QCOMPARE(liveModel->property("opacity").toFloat(), 0.25f);
}

void tst_SceneDescV2::observeObjectToDesc()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    int callbackCount = 0;
    QByteArray lastName;
    scene.setPropertyChangedCallback([&](Object *, const QByteArray &name, const QVariant &) {
        ++callbackCount;
        lastName = name;
    });

    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("m");
    Node *model = scene.addRoot(std::move(modelPtr));
    scene.createLiveTree(sceneParent);

    QObject *liveModel = model->liveObject();
    QVERIFY(liveModel);

    // A change made on the live object is mirrored into the description.
    liveModel->setProperty("visible", false);
    const Property *visible = model->property("visible");
    QVERIFY(visible != nullptr);
    QCOMPARE(visible->value().toBool(), false);
    QVERIFY(callbackCount >= 1);
    QCOMPARE(lastName, QByteArray("visible"));
}

void tst_SceneDescV2::structuralDescToObject()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    Node *root = scene.addRoot(std::move(rootPtr));
    scene.createLiveTree(sceneParent);

    auto *liveRoot = qobject_cast<QQuick3DObject *>(root->liveObject());
    QVERIFY(liveRoot);
    const int before = liveRoot->childItems().size();

    // Adding a child to the (attached) description instantiates a live child.
    Node *child = root->addChild(std::make_unique<Node>(QByteArrayLiteral("Model")));
    QCOMPARE(liveRoot->childItems().size(), before + 1);
    QVERIFY(child->liveObject());
    QCOMPARE(QByteArray(child->liveObject()->metaObject()->className()), QByteArray("QQuick3DModel"));

    // Removing it destroys the live child.
    QPointer<QObject> childLive(child->liveObject());
    root->removeChild(child);
    QCOMPARE(liveRoot->childItems().size(), before);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); // flush deleteLater()
    QVERIFY(childLive.isNull());
    QCOMPARE(root->children().size(), size_t(0));
}

void tst_SceneDescV2::structuralObjToDesc()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    Node *root = scene.addRoot(std::move(rootPtr));
    scene.createLiveTree(sceneParent);
    auto *liveRoot = qobject_cast<QQuick3DObject *>(root->liveObject());
    QVERIFY(liveRoot);

    // A live child added by QML or JavaScript is mirrored into the
    // description.
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick3D; Model {}", QUrl());
    QObject *newModelObj = component.create();
    auto *newModel = qobject_cast<QQuick3DObject *>(newModelObj);
    QVERIFY(newModel);
    newModel->setParentItem(liveRoot);

    QCOMPARE(root->children().size(), size_t(1));
    Node *descChild = root->children().front().get();
    QCOMPARE(descChild->typeName(), QByteArray("Model"));
    QCOMPARE(scene.objectByLive(newModel), static_cast<Object *>(descChild));

    // Removing it from the live tree removes the description node.
    newModel->setParentItem(nullptr);
    QCOMPARE(root->children().size(), size_t(0));

    delete newModelObj;

    // One an object made from C++ for its own use is not.
    InternalNode internal;
    internal.setParentItem(liveRoot);
    QCOMPARE(root->children().size(), size_t(0));
    internal.setParentItem(nullptr);
}

void tst_SceneDescV2::removedLiveChildLeavesIndex()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("child");
    auto grandchildPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    grandchildPtr->setId("grandchild");
    Node *child = childPtr.get();
    child->addChild(std::move(grandchildPtr));
    Node *root = scene.addRoot(std::move(rootPtr));
    root->addChild(std::move(childPtr));
    scene.rebuildIndex();
    scene.createLiveTree(sceneParent);
    QVERIFY(scene.objectById("grandchild"));

    // The scene drops the child; its description subtree goes, and so do its
    // ids, rather than staying behind as dangling pointers.
    QPointer<QObject> liveChild = child->liveObject();
    QVERIFY(liveChild);
    qobject_cast<QQuick3DObject *>(liveChild.data())->setParentItem(nullptr);
    QCOMPARE(root->children().size(), size_t(0));
    QCOMPARE(scene.objectById("child"), nullptr);
    QCOMPARE(scene.objectById("grandchild"), nullptr);
    delete liveChild.data();
}

void tst_SceneDescV2::removeChildLeavesIndex()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("child");
    auto grandchildPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    grandchildPtr->setId("grandchild");
    Node *child = childPtr.get();
    child->addChild(std::move(grandchildPtr));
    Node *root = scene.addRoot(std::move(rootPtr));
    root->addChild(std::move(childPtr));
    scene.rebuildIndex();
    scene.createLiveTree(sceneParent);

    // The caller drops what it removed; no id may lead to it afterwards.
    root->removeChild(child);
    QCOMPARE(scene.objectById("child"), nullptr);
    QCOMPARE(scene.objectById("grandchild"), nullptr);
}

// A node taken out of a live document stays bound to its live object, but
// what is added under it no longer goes into the document's index; a node
// the live side adds does.
void tst_SceneDescV2::takenNodeLeavesIndex()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("child");
    Node *child = root->addChild(std::move(childPtr));
    scene.rebuildIndex();
    scene.createLiveTree(sceneParent);

    std::unique_ptr<Node> taken = root->takeChild(child);
    QVERIFY(taken->liveObject());
    auto extraPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    extraPtr->setId("extra");
    taken->addChild(std::move(extraPtr));
    QCOMPARE(scene.objectById("extra"), nullptr);
    taken.reset();
    QCOMPARE(scene.objectById("extra"), nullptr);

    auto *liveRoot = qobject_cast<QQuick3DObject *>(root->liveObject());
    QVERIFY(liveRoot);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick3D; Model {}", QUrl());
    std::unique_ptr<QObject> modelObj(component.create());
    auto *model = qobject_cast<QQuick3DObject *>(modelObj.get());
    QVERIFY(model);
    model->setParentItem(liveRoot);
    QCOMPARE(root->children().size(), size_t(1));
    Node *adopted = root->children().front().get();
    adopted->setId("adopted");
    QCOMPARE(scene.objectById("adopted"), adopted);
    model->setParentItem(nullptr);
    QCOMPARE(scene.objectById("adopted"), nullptr);
}

// A document that is never made live keeps its index too: what is added
// resolves, and nothing removed or taken can be reached by its id.
void tst_SceneDescV2::indexWithoutLiveTree()
{
    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("child");
    auto grandchildPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    grandchildPtr->setId("grandchild");
    Node *grandchild = childPtr->addChild(std::move(grandchildPtr));
    Node *child = root->addChild(std::move(childPtr));
    auto materialPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    materialPtr->setId("material");
    Object *material = grandchild->addOwned("materials", std::move(materialPtr));
    QCOMPARE(scene.objectById("child"), child);
    QCOMPARE(scene.objectById("grandchild"), grandchild);
    QCOMPARE(scene.objectById("material"), material);

    grandchild->setId("renamed");
    QCOMPARE(scene.objectById("grandchild"), nullptr);
    QCOMPARE(scene.objectById("renamed"), grandchild);

    std::unique_ptr<Object> ownedMaterial = grandchild->removeOwned(material);
    QVERIFY(ownedMaterial);
    QCOMPARE(scene.objectById("material"), nullptr);

    std::unique_ptr<Node> taken = root->takeChild(child);
    QCOMPARE(scene.objectById("child"), nullptr);
    QCOMPARE(scene.objectById("renamed"), nullptr);
    // Renaming what is out of the document does not put it back in.
    grandchild->setId("grandchild");
    QCOMPARE(scene.objectById("grandchild"), nullptr);
    root->addChild(std::move(taken));
    QCOMPARE(scene.objectById("child"), child);
    QCOMPARE(scene.objectById("grandchild"), grandchild);

    // A loaded document, which is indexed as a whole.
    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    Node *loadedRoot = loaded->roots().front();
    Node *loadedChild = static_cast<Node *>(loaded->objectById("child"));
    QVERIFY(loadedChild);
    QVERIFY(loaded->objectById("grandchild"));
    loadedRoot->removeChild(loadedChild); // and dropped
    QCOMPARE(loaded->objectById("child"), nullptr);
    QCOMPARE(loaded->objectById("grandchild"), nullptr);

    std::unique_ptr<Node> ownedRoot = loaded->removeRoot(loadedRoot);
    QVERIFY(ownedRoot);
    ownedRoot->setId("root");
    QCOMPARE(loaded->objectById("root"), nullptr);
}

void tst_SceneDescV2::liveObjectDestroyedOutside()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    scene.rebuildIndex();
    scene.createLiveTree(sceneParent);
    QObject *live = root->liveObject();
    QVERIFY(live);
    QCOMPARE(scene.objectByLive(live), root);

    // The live tree goes away first, as when a View3D is deleted; the
    // description stays. Its stale address must not map to the old Object.
    sceneParentHolder.reset();
    QVERIFY(!root->liveObject());
    QCOMPARE(scene.objectByLive(live), nullptr);
    root->detach();
}

// A live tree destroyed from outside is never detached; making it again
// must not leave the old addresses registered, since they would still lead
// to the Objects once those are removed.
void tst_SceneDescV2::rebindAfterOutsideTeardown()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> firstParent(makeSceneParent());
    QVERIFY(qobject_cast<QQuick3DObject *>(firstParent.data()));

    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("child");
    Node *child = root->addChild(std::move(childPtr));
    scene.rebuildIndex();
    scene.createLiveTree(qobject_cast<QQuick3DObject *>(firstParent.data()));
    QCOMPARE(scene.m_byLive.size(), 2);

    firstParent.reset();
    QVERIFY(!child->liveObject());
    QScopedPointer<QObject> secondParent(makeSceneParent());
    QVERIFY(scene.createLiveTree(qobject_cast<QQuick3DObject *>(secondParent.data())));
    QVERIFY(child->liveObject());
    QCOMPARE(scene.m_byLive.size(), 2);

    root->removeChild(child);
    for (Object *registered : std::as_const(scene.m_byLive))
        QVERIFY(registered == root);
}

static QObject *makeEngineSceneParent(QQmlEngine *engine);

void tst_SceneDescV2::invalidModuleUri()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    QVERIFY(parentHolder);

    // A module from the document is not spliced into the QML that imports it
    // unless it is a module URI.
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(".*not a module URI")));
    QCOMPARE(Factory::create("Missing", parentHolder.data(), "QtQuick3D\nimport \"http://example.com\""), nullptr);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(".*not a module URI")));
    QCOMPARE(Factory::create("Missing", parentHolder.data(), "Qt.3D"), nullptr);
}

void tst_SceneDescV2::liveTeardownKeepsDescription()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("child");
    childPtr->addChild(std::make_unique<Node>(QByteArrayLiteral("Model")));
    Node *root = scene.addRoot(std::move(rootPtr));
    root->addChild(std::move(childPtr));
    scene.rebuildIndex();
    scene.createLiveTree(sceneParent);
    QVERIFY(root->liveObject());

    // Destroying the live tree lets go of every child first; that is not the
    // scene removing them, so the description keeps its nodes.
    sceneParentHolder.reset();
    QCOMPARE(root->children().size(), size_t(1));
    QCOMPARE(root->children().front()->children().size(), size_t(1));
    QVERIFY(scene.objectById("child"));

    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    QCOMPARE(loaded->roots().front()->children().size(), size_t(1));
}

void tst_SceneDescV2::noInfiniteLoopProperty()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    int callbackCount = 0;
    scene.setPropertyChangedCallback([&](Object *, const QByteArray &, const QVariant &) { ++callbackCount; });

    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    Node *model = scene.addRoot(std::move(modelPtr));
    scene.createLiveTree(sceneParent);

    QObject *live = model->liveObject();
    QVERIFY(live);
    const QMetaObject *mo = live->metaObject();
    const QMetaProperty visibleProp = mo->property(mo->indexOfProperty("visible"));
    QSignalSpy spy(live, visibleProp.notifySignal());
    QVERIFY(spy.isValid());

    // Description-initiated change: the live object changes exactly once, and the
    // change does not echo back into the description callback.
    model->setProperty("visible", false);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(callbackCount, 0);

    // Object-initiated change: the description callback fires exactly once, and
    // there is no echo that writes the live object again.
    spy.clear();
    live->setProperty("visible", true);
    QCOMPARE(callbackCount, 1);
    QCOMPARE(spy.count(), 1);
}

void tst_SceneDescV2::detachReverts()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    Node *model = scene.addRoot(std::move(modelPtr));
    scene.createLiveTree(sceneParent);

    QObject *live = model->liveObject();
    QVERIFY(live);
    model->setProperty("visible", false);
    QCOMPARE(live->property("visible").toBool(), false);

    model->detach();
    QVERIFY(model->liveObject() == nullptr);

    // After detach, description edits no longer touch the (still alive) object.
    model->setProperty("visible", true);
    QCOMPARE(live->property("visible").toBool(), false);

    // The description still serializes after detaching.
    QVERIFY(!scene.toCbor().isEmpty());

    // Destroying the live tree while attached must not crash and must null out
    // the live pointers.
    {
        QScopedPointer<QObject> parent2(makeSceneParent());
        auto *p2 = qobject_cast<QQuick3DObject *>(parent2.data());
        Component scene2;
        auto r = std::make_unique<Node>(QByteArrayLiteral("Node"));
        Node *root2 = scene2.addRoot(std::move(r));
        scene2.createLiveTree(p2);
        QVERIFY(root2->liveObject());
        parent2.reset(); // destroys the live tree
        QVERIFY(root2->liveObject() == nullptr);
        QVERIFY(!scene2.toCbor().isEmpty());
    }
}

// -----------------------------------------------------------------------------
// Serialization hardening
// -----------------------------------------------------------------------------

void tst_SceneDescV2::valueTypesRoundTrip()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    // The fallback to a string must not be hit for any value in this scene.
    QTest::failOnWarning(QRegularExpression(QStringLiteral("Unsupported property type.*")));

    Component scene;
    auto nodePtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    nodePtr->setId("n");
    // Enum with its own metatype, as pulled from a live object.
    nodePtr->setProperty("cullMode", QVariant::fromValue(QQuick3DMaterial::CullMode::FrontFaceCulling));
    // Flags type.
    nodePtr->setProperty("mask", QVariant::fromValue(QQuick3DMaterial::VertexColorMaskFlags(
            QQuick3DMaterial::VertexColorMask::RoughnessMask | QQuick3DMaterial::VertexColorMask::MetalnessMask)));
    // Geometric types encoded as number arrays.
    nodePtr->setProperty("size", QSize(640, 480));
    nodePtr->setProperty("sizef", QSizeF(1.5, 2.5));
    nodePtr->setProperty("point", QPoint(3, 4));
    nodePtr->setProperty("pointf", QPointF(0.5, 0.25));
    nodePtr->setProperty("rect", QRect(1, 2, 3, 4));
    nodePtr->setProperty("rectf", QRectF(0.5, 1.5, 2.5, 3.5));
    // Not symmetric, so a transposed read-back would differ.
    nodePtr->setProperty("matrix", QMatrix4x4(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16));
    // Types that go through the generic QDataStream encoding.
    nodePtr->setProperty("positions", QVariant::fromValue(QList<QVector3D>{ QVector3D(1, 2, 3), QVector3D(4, 5, 6) }));
    nodePtr->setProperty("weights", QVariant::fromValue(QList<QVector4D>{ QVector4D(1, 2, 3, 4) }));
    nodePtr->setProperty("matrices", QVariant::fromValue(QList<QMatrix4x4>{ QMatrix4x4() }));
    nodePtr->setProperty("indices", QVariant::fromValue(QList<unsigned int>{ 7u, 8u, 9u }));
    nodePtr->setProperty("urls", QVariant::fromValue(QList<QUrl>{ QUrl("a.png"), QUrl("b.png") }));
    QFont font(QStringLiteral("Helvetica"), 12);
    font.setBold(true);
    nodePtr->setProperty("font", font);
    nodePtr->setProperty("big", QVariant::fromValue(quint64(1) << 40));
    nodePtr->setProperty("neg", QVariant::fromValue(qint64(-5)));
    nodePtr->setProperty("real", 2.5);
    Node *node = scene.addRoot(std::move(nodePtr));

    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    Node *loadedNode = loaded->roots().front();

    // Every value comes back with the same type and value.
    for (const Property &original : node->properties()) {
        const Property *restored = loadedNode->property(original.name());
        QVERIFY2(restored, original.name().constData());
        QVERIFY2(restored->value().metaType() == original.value().metaType(),
                 qPrintable(QStringLiteral("%1: %2 vs %3").arg(QString::fromUtf8(original.name()),
                                                              QString::fromUtf8(restored->value().metaType().name()),
                                                              QString::fromUtf8(original.value().metaType().name()))));
        QVERIFY2(restored->value() == original.value(), original.name().constData());
    }
    // Enum-typed values are flagged so consumers can map them.
    QVERIFY(loadedNode->property("cullMode")->flags().testFlag(Property::IsEnumFlag));
    QCOMPARE(loadedNode->property("cullMode")->value().value<QQuick3DMaterial::CullMode>(),
             QQuick3DMaterial::CullMode::FrontFaceCulling);
    QCOMPARE(loadedNode->property("mask")->value().toInt(),
             int(QQuick3DMaterial::VertexColorMask::RoughnessMask | QQuick3DMaterial::VertexColorMask::MetalnessMask));
}

// QVariantList and QVariantMap, as a JavaScript array or object reaches C++,
// are stored element by element rather than as their QDataStream form.
void tst_SceneDescV2::variantContainersRoundTrip()
{
    QTest::failOnWarning(QRegularExpression(QStringLiteral("Unsupported property type.*")));
    QTest::failOnWarning(QRegularExpression(QStringLiteral("Cannot restore property.*")));

    const QVariantMap inner{ { QStringLiteral("a"), 1 }, { QStringLiteral("b"), QStringLiteral("text") } };
    const QVariantList list{ 2.5, QStringLiteral("s"), QVariant::fromValue(QVector3D(1, 2, 3)), QVariantList{ 1, 2 },
                             inner };
    QVariantHash hash;
    hash.insert(QStringLiteral("x"), 1.5);

    Component scene;
    auto nodePtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    nodePtr->setProperty("list", list);
    nodePtr->setProperty("map", QVariantMap{ { QStringLiteral("list"), list },
                                             { QStringLiteral("color"), QColor(Qt::red) } });
    nodePtr->setProperty("hash", hash);
    nodePtr->setProperty("empty", QVariantList());
    Node *node = scene.addRoot(std::move(nodePtr));

    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    const Node *loadedNode = loaded->roots().front();
    for (const Property &original : node->properties()) {
        const Property *restored = loadedNode->property(original.name());
        QVERIFY2(restored, original.name().constData());
        QCOMPARE(restored->value().metaType(), original.value().metaType());
        QCOMPARE(restored->value(), original.value());
    }
}

// Types whose stream operators decode images, or read any type a QVariant
// names, are never streamed from a document; their bytes stay bytes.
void tst_SceneDescV2::refusedStreamTypes()
{
    QByteArray bytes;
    {
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream << QStringLiteral("not an image");
    }
    QByteArray data;
    QCborStreamWriter writer(&data);
    const auto value = [&writer](QLatin1StringView typeTag, auto &&payload) {
        writer.startArray(3);
        writer.append(qint64(0));
        writer.append(typeTag);
        payload();
        writer.endArray();
    };
    writer.startMap();
    writer.append(QLatin1StringView("v"));
    writer.append(qint64(Component::formatVersion));
    writer.append(QLatin1StringView("roots"));
    writer.startArray(1);
    writer.startMap();
    writer.append(QLatin1StringView("type"));
    writer.append(QLatin1StringView("Node"));
    writer.append(QLatin1StringView("props"));
    writer.startMap();
    writer.append(QLatin1StringView("pixmap"));
    value(QLatin1StringView("QPixmap"), [&] { writer.append(bytes); });
    writer.append(QLatin1StringView("brush"));
    value(QLatin1StringView("QBrush"), [&] { writer.append(bytes); });
    // An element of a list goes through the same check.
    writer.append(QLatin1StringView("list"));
    value(QLatin1StringView("QVariantList"), [&] {
        writer.startArray(1);
        value(QLatin1StringView("QImage"), [&] { writer.append(bytes); });
        writer.endArray();
    });
    // The QDataStream form of a list, which would read any type it names.
    writer.append(QLatin1StringView("streamed"));
    value(QLatin1StringView("QVariantList"), [&] { writer.append(bytes); });
    writer.endMap();
    writer.endMap();
    writer.endArray();
    writer.endMap();

    for (const char *type : { "QPixmap", "QBrush", "QImage" })
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("Cannot restore property .*type '%1' is not")
                                                        .arg(QLatin1StringView(type))));
    std::unique_ptr<Component> loaded = Component::fromCbor(data);
    QVERIFY(loaded);
    const Node *root = loaded->roots().front();
    QCOMPARE(root->property("pixmap")->value(), QVariant(bytes));
    QCOMPARE(root->property("brush")->value(), QVariant(bytes));
    QCOMPARE(root->property("list")->value(), QVariant(QVariantList{ bytes }));
    QCOMPARE(root->property("streamed")->value(), QVariant(QVariantList()));
}

// QVariant equality needs registered comparators; gadgets often have none, so
// compare those member by member.
static bool variantEquals(const QVariant &a, const QVariant &b)
{
    if (a.metaType() != b.metaType())
        return false;
    if (a == b)
        return true;
    const QMetaObject *mo = a.metaType().metaObject();
    if (!(a.metaType().flags() & QMetaType::IsGadget) || !mo)
        return false;
    for (int i = 0; i < mo->propertyCount(); ++i) {
        const QMetaProperty mp = mo->property(i);
        if (!mp.isReadable() || !mp.isWritable())
            continue;
        if (!variantEquals(mp.readOnGadget(a.constData()), mp.readOnGadget(b.constData())))
            return false;
    }
    return true;
}

// Adopts every user-facing property of every creatable QtQuick3D type into a
// description and checks that all of them survive a CBOR round trip with type
// and value intact. This is the audit that keeps the serializer complete as
// types gain properties.
void tst_SceneDescV2::builtinTypesRoundTrip()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTest::failOnWarning(QRegularExpression(QStringLiteral("Unsupported property type.*")));
    QTest::failOnWarning(QRegularExpression(QStringLiteral("Cannot restore property.*")));

    QScopedPointer<QObject> parentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    int typesChecked = 0;
    int propertiesChecked = 0;
    const QList<QQmlType> types = QQmlMetaType::qmlTypes();
    for (const QQmlType &type : types) {
        if (type.module() != QLatin1StringView("QtQuick3D") || !type.isCreatable() || type.isSingleton()
            || type.isComposite() || !type.metaObject() || !type.metaObject()->inherits(&QQuick3DObject::staticMetaObject))
            continue;
        const QByteArray element = type.elementName().toUtf8();

        Component scene;
        QObject *live = Factory::create(element, sceneParent);
        if (!live)
            continue;
        if (auto *q3d = qobject_cast<QQuick3DObject *>(live))
            q3d->setParentItem(sceneParent);

        const bool isNode = live->inherits("QQuick3DNode");
        Object *object = nullptr;
        if (isNode)
            object = scene.addRoot(std::make_unique<Node>(element));
        else
            object = scene.addResource(std::make_unique<Resource>(element));
        object->setId("o");
        object->attach(live, &scene, AttachMode::AdoptObjectValues);
        if (!isNode) {
            // A document needs a root; resources alone are not exported.
            scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
        }

        std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
        QVERIFY2(loaded, element.constData());
        const Object *restoredObject = loaded->objectById("o");
        QVERIFY2(restoredObject, element.constData());

        for (const Property &original : object->properties()) {
            const Property *restored = restoredObject->property(original.name());
            const QByteArray what = element + '.' + original.name();
            QVERIFY2(restored, what.constData());
            // References are stored as ids on both sides.
            if (original.flags().testFlag(Property::IsObjectRef)) {
                QVERIFY2(restored->flags().testFlag(Property::IsObjectRef), what.constData());
                continue;
            }
            QVERIFY2(restored->value().metaType() == original.value().metaType(),
                     qPrintable(QStringLiteral("%1: %2 vs %3").arg(QString::fromUtf8(what),
                                                                  QString::fromUtf8(restored->value().metaType().name()),
                                                                  QString::fromUtf8(original.value().metaType().name()))));
            QVERIFY2(variantEquals(restored->value(), original.value()), what.constData());
            ++propertiesChecked;
        }
        object->detach();
        delete live;
        ++typesChecked;
    }
    qInfo("Checked %d properties on %d QtQuick3D types", propertiesChecked, typesChecked);
    QVERIFY(typesChecked > 10);
}

void tst_SceneDescV2::versionCheck()
{
    Component scene;
    scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    const QByteArray good = scene.toCbor();
    QVERIFY(Component::fromCbor(good));

    // Rewrite the version to a newer one and to a missing one; both are
    // rejected with a warning rather than half-read.
    auto withVersion = [](std::optional<int> version) {
        QByteArray data;
        QCborStreamWriter writer(&data);
        writer.startMap();
        if (version) {
            writer.append(QLatin1StringView("v"));
            writer.append(qint64(*version));
        }
        writer.append(QLatin1StringView("roots"));
        writer.startArray(0);
        writer.endArray();
        writer.endMap();
        return data;
    };
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot read scene description version 99.*")));
    QVERIFY(!Component::fromCbor(withVersion(99)));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot read scene description version 1.*")));
    QVERIFY(!Component::fromCbor(withVersion(1)));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(".*no format version")));
    QVERIFY(!Component::fromCbor(withVersion(std::nullopt)));
    QVERIFY(Component::fromCbor(withVersion(Component::formatVersion)));
}

// Values of the wrong type, short and long value arrays and keys that are not
// strings are skipped rather than asserting in the stream reader.
void tst_SceneDescV2::malformedDocument()
{
    QByteArray data;
    QCborStreamWriter writer(&data);
    writer.startMap();
    writer.append(QLatin1StringView("v"));
    writer.append(qint64(Component::formatVersion));
    writer.append(QLatin1StringView("roots"));
    writer.startArray(1);
    writer.startMap();
    writer.append(QLatin1StringView("id"));
    writer.append(qint64(42)); // should be a byte array
    writer.append(QLatin1StringView("type"));
    writer.append(QLatin1StringView("Node"));
    writer.append(QLatin1StringView("props"));
    writer.startMap();
    // An integer for a double, with flags that are not an integer.
    writer.append(QLatin1StringView("x"));
    writer.startArray(3);
    writer.append(QLatin1StringView("flags"));
    writer.append(QLatin1StringView("double"));
    writer.append(qint64(5));
    writer.endArray();
    // A string inside a vector.
    writer.append(QLatin1StringView("position"));
    writer.startArray(3);
    writer.append(qint64(0));
    writer.append(QLatin1StringView("QVector3D"));
    writer.startArray(3);
    writer.append(1.0);
    writer.append(QLatin1StringView("two"));
    writer.append(3.0);
    writer.endArray();
    writer.endArray();
    // A string for a bool, an empty value array and a long one.
    writer.append(QLatin1StringView("visible"));
    writer.startArray(3);
    writer.append(qint64(0));
    writer.append(QLatin1StringView("bool"));
    writer.append(QLatin1StringView("yes"));
    writer.endArray();
    writer.append(QLatin1StringView("empty"));
    writer.startArray(0);
    writer.endArray();
    writer.append(QLatin1StringView("long"));
    writer.startArray(5);
    writer.append(qint64(0));
    writer.append(QLatin1StringView("float"));
    writer.append(2.5);
    writer.append(qint64(7));
    writer.append(qint64(8));
    writer.endArray();
    // A key that is not a string, and a value that is not an array.
    writer.append(qint64(3));
    writer.append(QLatin1StringView("ignored"));
    writer.append(QLatin1StringView("bare"));
    writer.append(1.0);
    writer.endMap();
    writer.endMap();
    writer.endArray();
    writer.endMap();

    std::unique_ptr<Component> loaded = Component::fromCbor(data);
    QVERIFY(loaded);
    QCOMPARE(loaded->roots().size(), size_t(1));
    const Node *root = loaded->roots().front();
    QCOMPARE(root->id(), QByteArray());
    QCOMPARE(root->typeName(), QByteArray("Node"));
    QVERIFY(root->property("x"));
    QCOMPARE(root->property("x")->value().toDouble(), 5.0);
    QVERIFY(root->property("long"));
    QCOMPARE(root->property("long")->value().toFloat(), 2.5f);
    QVERIFY(root->property("visible"));
    QCOMPARE(root->property("visible")->value().toBool(), false);

    // Found by fuzzing: a resource that is not a map (the reader used to stay
    // on it forever), and type tags QMetaType::fromName() asserts on.
    data.clear();
    QCborStreamWriter second(&data);
    second.startMap();
    second.append(QLatin1StringView("v"));
    second.append(qint64(Component::formatVersion));
    second.append(QLatin1StringView("resources"));
    second.startArray(2);
    second.append(qint64(0));
    second.startMap();
    second.append(QLatin1StringView("type"));
    second.append(QLatin1StringView("Texture"));
    second.append(QLatin1StringView("props"));
    second.startMap();
    for (const char *tag : { "\0QColor", "   ", "const" }) {
        second.append(QLatin1StringView("p"));
        second.startArray(3);
        second.append(qint64(0));
        second.append(QString::fromLatin1(tag, tag[0] ? -1 : 6));
        second.append(1.0);
        second.endArray();
    }
    second.endMap();
    second.endMap();
    second.endArray();
    second.endMap();
    loaded = Component::fromCbor(data);
    QVERIFY(loaded);
    QCOMPARE(loaded->resources().size(), size_t(2));
}

// Every prefix of a document reads without asserting; strings cut short were
// read on from after the error, which asserts in the stream reader.
void tst_SceneDescV2::truncatedDocument()
{
    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    rootPtr->setObjectName("a name");
    rootPtr->setProperty("position", QVariant::fromValue(QVector3D(1, 2, 3)));
    rootPtr->setMetadata({ { QStringLiteral("fps"), 30.0 } });
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    childPtr->setId("child");
    childPtr->setProperty("source", QUrl(QStringLiteral("#Cube")));
    rootPtr->addChild(std::move(childPtr));
    scene.addRoot(std::move(rootPtr));
    scene.rebuildIndex();
    const QByteArray data = scene.toCbor();

    QtMessageHandler previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &) { });
    for (qsizetype n = 0; n < data.size(); ++n)
        (void)Component::fromCbor(data.left(n));
    qInstallMessageHandler(previous);
}

// Nesting a document chooses is cut off before it runs the stack out: nodes
// through children, and values through gadget members.
void tst_SceneDescV2::deeplyNestedDocument()
{
    qRegisterMetaType<DepthGadget>();
    constexpr int depth = 100000;
    const auto document = [](const std::function<void(QCborStreamWriter &)> &writeRoots) {
        QByteArray data;
        QCborStreamWriter writer(&data);
        writer.startMap();
        writer.append(QLatin1StringView("v"));
        writer.append(qint64(Component::formatVersion));
        writer.append(QLatin1StringView("roots"));
        writer.startArray(1);
        writeRoots(writer);
        writer.endArray();
        writer.endMap();
        return data;
    };

    const QByteArray nodes = document([](QCborStreamWriter &writer) {
        for (int i = 0; i < depth; ++i) {
            writer.startMap();
            writer.append(QLatin1StringView("children"));
            writer.startArray(1);
        }
        writer.startMap();
        writer.endMap();
        for (int i = 0; i < depth; ++i) {
            writer.endArray();
            writer.endMap();
        }
    });
    const QByteArray values = document([](QCborStreamWriter &writer) {
        writer.startMap();
        writer.append(QLatin1StringView("props"));
        writer.startMap();
        writer.append(QLatin1StringView("deep"));
        for (int i = 0; i < depth; ++i) {
            writer.startArray(3);
            writer.append(qint64(0));
            writer.append(QLatin1StringView("DepthGadget"));
            writer.startMap();
            writer.append(QLatin1StringView("value"));
        }
        writer.append(qint64(1));
        for (int i = 0; i < depth; ++i) {
            writer.endMap();
            writer.endArray();
        }
        writer.endMap();
        writer.endMap();
    });

    QtMessageHandler previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &) { });
    (void)Component::fromCbor(nodes);
    (void)Component::fromCbor(values);
    qInstallMessageHandler(previous);
}

void tst_SceneDescV2::fuzzRegressions_data()
{
    QTest::addColumn<QByteArray>("data");

    const QString dir = QFINDTESTDATA(QStringLiteral("data/fuzz"));
    if (dir.isEmpty())
        return;
    const QFileInfoList entries = QDir(dir).entryInfoList({ QStringLiteral("*.cbor") }, QDir::Files, QDir::Name);
    for (const QFileInfo &info : entries) {
        QFile f(info.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        QTest::newRow(qPrintable(info.fileName())) << f.readAll();
    }
}

void tst_SceneDescV2::fuzzRegressions()
{
    if (QTest::currentDataTag() == nullptr)
        QSKIP("no fuzz findings recorded yet");
    QFETCH(QByteArray, data);

    // Minimised fuzzer findings. Each one has to read, or fail to read, and
    // write back out without crashing.
    QtMessageHandler previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &) { });
    if (std::unique_ptr<Component> component = Component::fromCbor(data)) {
        (void)component->toCbor();
        (void)toQml(*component);
    }
    qInstallMessageHandler(previous);
}

// -----------------------------------------------------------------------------
// QML export
// -----------------------------------------------------------------------------

// A scene exercising every value kind the exporter has to format: nested
// nodes, resources referenced by id and by id list, enums stored both as
// tagged ints and as enum-typed variants, urls, strings needing escapes, and
// an id that is not a valid QML identifier as-is.
static std::unique_ptr<Component> makeExportScene(const QUrl &textureUrl)
{
    auto scene = std::make_unique<Component>();

    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    rootPtr->setObjectName("rootNode");
    rootPtr->setProperty("position", QVariant::fromValue(QVector3D(1.5f, 0.0f, -2.0f)));
    Node *root = scene->addRoot(std::move(rootPtr));

    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("cube");
    modelPtr->setObjectName("cubeModel");
    modelPtr->setProperty("source", QVariant(QUrl(QStringLiteral("#Cube"))), Property::IsUrl);
    modelPtr->setProperty("materials",
                          QVariant::fromValue(QByteArrayList{ QByteArrayLiteral("mat"), QByteArrayLiteral("missing") }),
                          Property::IsObjectRefList);
    modelPtr->setProperty("scale", QVariant::fromValue(QVector3D(2.0f, 2.0f, 2.0f)));
    modelPtr->setProperty("opacity", 0.5f);
    modelPtr->setProperty("castsShadows", false);
    modelPtr->setProperty("depthBias", 3.0f);
    modelPtr->setProperty("instanceCount", 3); // not a Model property; must not be exported
    modelPtr->setProperty("bounds", QVariant::fromValue(QVector3D(1, 1, 1))); // read-only; must not be exported
    root->addChild(std::move(modelPtr));

    auto lightPtr = std::make_unique<Node>(QByteArrayLiteral("DirectionalLight"));
    lightPtr->setId("my-light"); // not a valid QML id, must be sanitized
    lightPtr->setObjectName("say \"hi\"\n");
    lightPtr->setProperty("eulerRotation", QVariant::fromValue(QVector3D(-35.0f, -20.0f, 0.0f)));
    // Enum stored as a tagged int (QQuick3DAbstractLight::QSSGShadowMapQuality::ShadowMapQualityHigh == 2).
    lightPtr->setProperty("shadowMapQuality", 2, Property::IsEnumFlag);
    root->addChild(std::move(lightPtr));

    auto matPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    matPtr->setId("mat");
    matPtr->setProperty("baseColor", QVariant::fromValue(QColor(220, 120, 60)));
    matPtr->setProperty("metalness", 0.25f);
    matPtr->setProperty("baseColorMap", QVariant(QByteArrayLiteral("tex")), Property::IsObjectRef);
    // Enum stored with its own metatype, as pulled from a live object.
    matPtr->setProperty("cullMode", QVariant::fromValue(QQuick3DMaterial::CullMode::NoCulling));
    scene->addResource(std::move(matPtr));

    auto texPtr = std::make_unique<Resource>(QByteArrayLiteral("Texture"));
    texPtr->setId("tex");
    texPtr->setProperty("source", QVariant(textureUrl), Property::IsUrl);
    scene->addResource(std::move(texPtr));

    scene->rebuildIndex();
    return scene;
}

// Names come from the document; one that is not a name must not reach the
// QML text, where it could add imports or code of its own.
void tst_SceneDescV2::qmlExportRejectsInvalidNames()
{
    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    rootPtr->setModule("QtQuick3D\nimport \"http://example.com\"");
    rootPtr->setProperty("x: 1; Component.onCompleted: Qt.quit(); y", 2.0);
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node {} Item"));
    // Nothing of a skipped object goes into the comment written for it.
    childPtr->setId("child\nText { Component.onCompleted: Qt.quit() }\n//");
    rootPtr->addChild(std::move(childPtr));
    scene.addRoot(std::move(rootPtr));
    scene.rebuildIndex();

    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("(?s)Skipping module .*not a module URI")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Skipping property .*not a property name")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("(?s)Skipping 'child.*not a QML type name")));
    const QString qml = toQml(scene);
    QVERIFY(!qml.contains(u"example.com"));
    QVERIFY(!qml.contains(u"onCompleted"));
    QVERIFY(!qml.contains(u"Item"));
    QVERIFY(!qml.contains(u"Text"));
}

void tst_SceneDescV2::qmlExportModules()
{
    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));

    // A type the exporter cannot resolve: the recorded module is the only way
    // to know what to import.
    auto customPtr = std::make_unique<Node>(QByteArrayLiteral("Widget"));
    customPtr->setId("widget");
    customPtr->setModule("Customer.Module");
    customPtr->setProperty("strength", 3);
    root->addChild(std::move(customPtr));

    auto helperPtr = std::make_unique<Resource>(QByteArrayLiteral("GridGeometry"));
    helperPtr->setId("grid");
    helperPtr->setModule("QtQuick3D.Helpers");
    scene.addResource(std::move(helperPtr));

    QmlExportOptions options;
    options.writeHeaderComment = false;
    const QString qml = toQml(scene, options);
    QVERIFY(qml.startsWith(QStringLiteral("import QtQuick\nimport QtQuick3D\nimport Customer.Module\nimport QtQuick3D.Helpers\n\n")));
    // Unresolvable types are written with all their properties.
    QVERIFY(qml.contains(QStringLiteral("    Widget {\n        id: widget\n        strength: 3\n    }\n")));
    QVERIFY(qml.contains(QStringLiteral("    GridGeometry {\n        id: grid\n    }\n")));
}

void tst_SceneDescV2::qmlExportLayers()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("box");
    modelPtr->setProperty("layers", 6); // Layer1 | Layer2
    root->addChild(std::move(modelPtr));
    auto cameraPtr = std::make_unique<Node>(QByteArrayLiteral("PerspectiveCamera"));
    cameraPtr->setId("cam");
    cameraPtr->setProperty("layers", 0xFFFFFF);
    root->addChild(std::move(cameraPtr));
    auto hiddenPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    hiddenPtr->setId("hidden");
    hiddenPtr->setProperty("layers", 0);
    root->addChild(std::move(hiddenPtr));
    scene.rebuildIndex();

    QmlExportOptions options;
    options.writeHeaderComment = false;
    const QString qml = toQml(scene, options);
    // The int bitmask is written with the ContentLayer flag names.
    QVERIFY2(qml.contains(QStringLiteral("layers: ContentLayer.Layer1 | ContentLayer.Layer2")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("layers: ContentLayer.LayerAll")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("layers: ContentLayer.LayerNone")), qPrintable(qml));
    QVERIFY(!qml.contains(QStringLiteral("layers: 6")));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), QUrl());
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object != nullptr, qPrintable(component.errorString()));
    QObject *box = object->findChild<QObject *>(QString(), Qt::FindChildrenRecursively);
    Q_UNUSED(box);
    QObject *model = nullptr;
    for (QObject *child : object->children()) {
        if (QByteArray(child->metaObject()->className()) == QByteArray("QQuick3DModel"))
            model = child;
    }
    QVERIFY(model);
    QCOMPARE(model->property("layers").toInt(), 6);
}

void tst_SceneDescV2::qmlExportSkipsCustomObjects()
{
    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    scene.addRoot(std::move(rootPtr));
    auto customPtr = std::make_unique<Object>(QByteArrayLiteral("EditorNotes"));
    customPtr->setId("notes");
    customPtr->setProperty("text", QStringLiteral("keep me in the document only"));
    scene.addCustomObject(std::move(customPtr));
    scene.rebuildIndex();

    QmlExportOptions options;
    options.writeHeaderComment = false;
    // Written by default, as before.
    QVERIFY(toQml(scene, options).contains(QStringLiteral("EditorNotes {")));
    options.writeCustomObjects = false;
    const QString qml = toQml(scene, options);
    QVERIFY2(!qml.contains(QStringLiteral("EditorNotes")), qPrintable(qml));
    QVERIFY(!qml.contains(QStringLiteral("notes")));
    QVERIFY(qml.contains(QStringLiteral("Node {\n    id: root\n")));
}

void tst_SceneDescV2::qmlExportText()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path());
    const QUrl textureUrl = QUrl::fromLocalFile(dir.filePath(QStringLiteral("maps/wood.png")));

    std::unique_ptr<Component> scene = makeExportScene(textureUrl);
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    options.writeHeaderComment = false;
    const QString qml = toQml(*scene, options);
    QVERIFY(!qml.isEmpty());

    // Imports: QtQuick (for the value types) and the modules actually used.
    QVERIFY(qml.startsWith(QStringLiteral("import QtQuick\nimport QtQuick3D\n\n")));
    QVERIFY(!qml.contains(QStringLiteral("import QtQuick3D.Helpers")));

    // Root element with id and objectName, resources declared before children.
    QVERIFY(qml.contains(QStringLiteral("Node {\n    id: root\n    objectName: \"rootNode\"\n")));
    QVERIFY(qml.contains(QStringLiteral("position: Qt.vector3d(1.5, 0, -2)")));
    QVERIFY(qml.indexOf(QStringLiteral("PrincipledMaterial {")) < qml.indexOf(QStringLiteral("Model {")));
    QVERIFY(qml.indexOf(QStringLiteral("Texture {")) < qml.indexOf(QStringLiteral("Model {")));

    // Value formatting.
    QVERIFY(qml.contains(QStringLiteral("source: \"#Cube\"")));
    QVERIFY(qml.contains(QStringLiteral("materials: [mat]"))); // unresolved ref dropped
    QVERIFY(qml.contains(QStringLiteral("scale: Qt.vector3d(2, 2, 2)")));
    QVERIFY(qml.contains(QStringLiteral("opacity: 0.5")));
    QVERIFY(qml.contains(QStringLiteral("castsShadows: false")));
    QVERIFY(qml.contains(QStringLiteral("depthBias: 3")));
    QVERIFY(!qml.contains(QStringLiteral("instanceCount")));
    QVERIFY(!qml.contains(QStringLiteral("bounds")));
    QVERIFY(qml.contains(QStringLiteral("baseColor: \"#ffdc783c\"")));
    QVERIFY(qml.contains(QStringLiteral("metalness: 0.25")));
    QVERIFY(qml.contains(QStringLiteral("baseColorMap: tex")));
    QVERIFY(qml.contains(QStringLiteral("source: \"maps/wood.png\""))); // relative to baseUrl

    // Enums are scoped to the QML element declaring them.
    QVERIFY(qml.contains(QStringLiteral("cullMode: Material.NoCulling")));
    QVERIFY(qml.contains(QStringLiteral("shadowMapQuality: Light.ShadowMapQualityHigh")));

    // Ids are sanitized and strings escaped.
    QVERIFY(qml.contains(QStringLiteral("id: my_light")));
    QVERIFY(qml.contains(QStringLiteral("objectName: \"say \\\"hi\\\"\\n\"")));

    // Nothing is exported from an empty description.
    Component empty;
    QVERIFY(toQml(empty).isEmpty());
}

void tst_SceneDescV2::qmlExportMultipleRoots()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    Component scene;
    auto a = std::make_unique<Node>(QByteArrayLiteral("Node"));
    a->setId("a");
    scene.addRoot(std::move(a));
    auto b = std::make_unique<Node>(QByteArrayLiteral("Model"));
    b->setId("scene"); // collides with the wrapper's preferred id
    b->setProperty("materials", QVariant::fromValue(QByteArrayList{ QByteArrayLiteral("mat") }),
                   Property::IsObjectRefList);
    scene.addRoot(std::move(b));
    auto mat = std::make_unique<Resource>(QByteArrayLiteral("DefaultMaterial"));
    mat->setId("mat");
    scene.addResource(std::move(mat));
    scene.rebuildIndex();

    QmlExportOptions options;
    options.writeHeaderComment = false;
    const QString qml = toQml(scene, options);

    // A wrapper Node holds the resources and both roots.
    QVERIFY(qml.contains(QStringLiteral("Node {\n    id: scene2\n")));
    QVERIFY(qml.contains(QStringLiteral("    Node {\n        id: a\n")));
    QVERIFY(qml.contains(QStringLiteral("    Model {\n        id: scene\n")));
    QVERIFY(qml.indexOf(QStringLiteral("DefaultMaterial {")) < qml.indexOf(QStringLiteral("id: a")));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), QUrl());
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object != nullptr, qPrintable(component.errorString()));
    QCOMPARE(QByteArray(object->metaObject()->className()), QByteArray("QQuick3DNode"));
}

void tst_SceneDescV2::qmlExportLoads()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + QLatin1Char('/'));
    const QUrl textureUrl = QUrl::fromLocalFile(dir.filePath(QStringLiteral("wood.png")));

    std::unique_ptr<Component> scene = makeExportScene(textureUrl);
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    const QString qml = toQml(*scene, options);
    QVERIFY(!qml.isEmpty());

    // The document must be loadable by the QML engine: a lint-clean file can
    // still fail at runtime (bad enum scope, unresolved id, missing import).
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const QUrl documentUrl = baseUrl.resolved(QUrl(QStringLiteral("scene.qml")));
    component.setData(qml.toUtf8(), documentUrl);
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root != nullptr, qPrintable(component.errorString()));
    QCOMPARE(root->objectName(), QStringLiteral("rootNode"));
    QCOMPARE(root->property("position").value<QVector3D>(), QVector3D(1.5f, 0.0f, -2.0f));

    QObject *model = root->findChild<QObject *>(QStringLiteral("cubeModel"));
    QVERIFY(model);
    QCOMPARE(model->property("opacity").toFloat(), 0.5f);
    QCOMPARE(model->property("castsShadows").toBool(), false);
    QCOMPARE(model->property("depthBias").toFloat(), 3.0f);
    // Built-in meshes are addressed by fragment; the engine may or may not have
    // resolved the relative url against the document url.
    QCOMPARE(model->property("source").toUrl().fragment(), QStringLiteral("Cube"));

    QQmlListReference materials(model, "materials");
    QVERIFY(materials.isValid());
    QCOMPARE(materials.count(), 1);
    QObject *material = materials.at(0);
    QVERIFY(material);
    QCOMPARE(material->property("baseColor").value<QColor>(), QColor(220, 120, 60));
    QCOMPARE(material->property("metalness").toFloat(), 0.25f);
    QCOMPARE(material->property("cullMode").toInt(), int(QQuick3DMaterial::CullMode::NoCulling));
    QObject *texture = material->property("baseColorMap").value<QObject *>();
    QVERIFY(texture);
    QCOMPARE(documentUrl.resolved(texture->property("source").toUrl()), textureUrl);

    QObject *light = root->findChild<QObject *>(QStringLiteral("say \"hi\"\n"));
    QVERIFY(light);
    QCOMPARE(light->property("shadowMapQuality").toInt(), 2);
    QCOMPARE(light->property("eulerRotation").value<QVector3D>(), QVector3D(-35.0f, -20.0f, 0.0f));
}

static QObject *makeEngineSceneParent(QQmlEngine *engine);

// A material described on its own, with uniforms it declares, as the
// material editor builds one.
void tst_SceneDescV2::declaredProperties()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    Component scene;
    auto *material = scene.addResource(std::make_unique<Resource>("CustomMaterial"));
    material->setId("material");
    material->setProperty("shift", 1.5f, Property::IsDeclared);
    material->setProperty("tint", QVariant::fromValue(QVector3D(1, 0, 0.5f)), Property::IsDeclared);
    material->setProperty("map", QByteArray("mapInput"), Property::IsObjectRef | Property::IsDeclared);
    material->setProperty("cullMode", int(QQuick3DMaterial::NoCulling), Property::IsEnumFlag);
    auto *texture = scene.addResource(std::make_unique<Resource>("Texture"));
    texture->setId("texture");
    auto *input = scene.addResource(std::make_unique<Resource>("TextureInput"));
    input->setId("mapInput");
    input->setProperty("texture", QByteArray("texture"), Property::IsObjectRef);
    scene.rebuildIndex();

    const std::unique_ptr<Component> read = Component::fromCbor(scene.toCbor());
    QVERIFY(read);
    QVERIFY(read->resources().front()->property("map")->flags().testFlag(Property::IsDeclared));

    const QString qml = toQml(scene);
    QVERIFY2(qml.contains(QLatin1StringView("CustomMaterial {")), qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1StringView("property real shift: 1.5")), qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1StringView("property vector3d tint: Qt.vector3d(1, 0, 0.5)")), qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1StringView("property TextureInput map: mapInput")), qPrintable(qml));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), QUrl(QStringLiteral("qrc:/material.qml")));
    std::unique_ptr<QObject> loaded(component.create());
    QVERIFY2(loaded, qPrintable(component.errorString()));
    QCOMPARE(loaded->property("shift").toFloat(), 1.5f);
    QCOMPARE(loaded->property("cullMode").toInt(), int(QQuick3DMaterial::NoCulling));
    QObject *loadedInput = loaded->property("map").value<QObject *>();
    QVERIFY(loadedInput);
    QVERIFY(loadedInput->property("texture").value<QObject *>());

    // Live, the declared properties are dynamic properties of the material.
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);
    scene.createLiveTree(sceneParent);
    QObject *live = material->liveObject();
    QVERIFY(live);
    QVERIFY(live->dynamicPropertyNames().contains("shift"));
    QCOMPARE(live->property("shift").toFloat(), 1.5f);
    QCOMPARE(live->property("tint").value<QVector3D>(), QVector3D(1, 0, 0.5f));
    QCOMPARE(live->property("map").value<QObject *>(), input->liveObject());
    QCOMPARE(input->liveObject()->property("texture").value<QObject *>(), texture->liveObject());

    material->setProperty("shift", 2.0f, Property::IsDeclared);
    QCOMPARE(live->property("shift").toFloat(), 2.0f);
}

// -----------------------------------------------------------------------------
// Importers
// -----------------------------------------------------------------------------

// Writes a small QML component into dir/<relativePath> and returns its url.
static QUrl writeQmlComponent(const QTemporaryDir &dir, const QString &relativePath, const QByteArray &content)
{
    const QString path = dir.filePath(relativePath);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return QUrl();
    file.write(content);
    return QUrl::fromLocalFile(path);
}

static const QByteArray kThingQml =
        "import QtQuick3D\n"
        "Model {\n"
        "    objectName: \"fromQml\"\n"
        "    source: \"#Cube\"\n"
        "    opacity: 0.75\n"
        "    materials: PrincipledMaterial { baseColor: \"red\" }\n"
        "}\n";

// A 2D document: its root is an Item, not a QtQuick3D object.
static const QByteArray kPanelQml =
        "import QtQuick\n"
        "Item {\n"
        "    objectName: \"fromItem\"\n"
        "    width: 200\n"
        "    height: 100\n"
        "    Rectangle { anchors.fill: parent; color: \"blue\" }\n"
        "}\n";

// A material component: a declared parameter drives a built-in property.
static const QByteArray kShinyQml =
        "import QtQuick\n"
        "import QtQuick3D\n"
        "PrincipledMaterial {\n"
        "    objectName: \"fromShiny\"\n"
        "    property real shine: 0.5\n"
        "    roughness: shine\n"
        "    baseColor: \"red\"\n"
        "}\n";

// The same parameter interface with a CustomMaterial root.
static const QByteArray kShinyCustomQml =
        "import QtQuick\n"
        "import QtQuick3D\n"
        "CustomMaterial {\n"
        "    objectName: \"fromShiny2\"\n"
        "    property real shine: 0.5\n"
        "    shadingMode: CustomMaterial.Shaded\n"
        "}\n";

// Root node with a model referencing material id "shiny".
static Node *addModelReferencing(Component &scene, const QByteArray &materialId)
{
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("cube");
    modelPtr->setProperty("source", QUrl(QStringLiteral("#Cube")), Property::IsUrl);
    modelPtr->setProperty("materials", QVariant::fromValue(QByteArrayList{ materialId }), Property::IsObjectRefList);
    return root->addChild(std::move(modelPtr));
}

// A scene parent created through the QML engine, so importers can find one.
static QObject *makeEngineSceneParent(QQmlEngine *engine)
{
    QQmlComponent component(engine);
    component.setData("import QtQuick3D; Node { }", QUrl());
    return component.create();
}

void tst_SceneDescV2::importerRoundTrip()
{
    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));

    const QUrl source(QStringLiteral("file:///tmp/parts/Thing.qml"));
    auto importerPtr = std::make_unique<QmlImporter>(source);
    importerPtr->setId("thing");
    importerPtr->setProperty("opacity", 0.5f);
    Node *importer = root->addChild(std::move(importerPtr));
    QCOMPARE(importer->kind(), Object::Kind::Importer);
    QCOMPARE(importer->importSource(), source);
    // The source is not a property; only overrides live in the property bag.
    QCOMPARE(importer->properties().size(), size_t(1));

    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    Node *loadedImporter = loaded->roots().front()->children().front().get();
    QCOMPARE(loadedImporter->kind(), Object::Kind::Importer);
    QCOMPARE(loadedImporter->typeName(), QByteArray("QmlImporter"));
    QCOMPARE(loadedImporter->importSource(), source);
    QCOMPARE(loadedImporter->properties().size(), size_t(1));
    QCOMPARE(loadedImporter->property("opacity")->value(), QVariant(0.5f));
}

void tst_SceneDescV2::importerRootNotInScene()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl url = writeQmlComponent(dir, QStringLiteral("Plain.qml"), "import QtQml\nQtObject {}\n");
    QVERIFY(!url.isEmpty());

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    auto importerPtr = std::make_unique<QmlImporter>(url);
    importerPtr->addChild(std::make_unique<Node>(QByteArrayLiteral("Model")));
    Node *importer = root->addChild(std::move(importerPtr));

    // A QtObject root has nowhere to go in the scene; it is refused rather
    // than parented, and the children are not made without a parent.
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(".*neither a QtQuick3D object nor an Item")));
    QVERIFY(scene.createLiveTree(sceneParent));
    QVERIFY(!importer->liveObject());
    QVERIFY(!importer->children().front()->liveObject());
}

// A node that is not a Quick 3D object has no live parent to give its
// children; they are not made rather than left without an owner.
void tst_SceneDescV2::nonSceneNodeChildren()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    auto plainPtr = std::make_unique<Node>(QByteArrayLiteral("QtObject"));
    plainPtr->setModule("QtQml");
    plainPtr->setId("plain");
    plainPtr->addChild(std::make_unique<Node>(QByteArrayLiteral("Model")));
    Node *plain = root->addChild(std::move(plainPtr));
    scene.rebuildIndex();

    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Not creating the children of 'plain'")));
    QVERIFY(scene.createLiveTree(sceneParent));
    QVERIFY(plain->liveObject());
    QVERIFY(!plain->children().front()->liveObject());
}

void tst_SceneDescV2::qmlImporterLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl thingUrl = writeQmlComponent(dir, QStringLiteral("Thing.qml"), kThingQml);
    QVERIFY(!thingUrl.isEmpty());

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(thingUrl);
    importerPtr->setId("thing");
    importerPtr->setProperty("scale", QVariant::fromValue(QVector3D(2.0f, 2.0f, 2.0f))); // override
    Node *importer = root->addChild(std::move(importerPtr));

    // Detached: no type of its own to resolve.
    QCOMPARE(importer->metaObject(), nullptr);

    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *live = importer->liveObject();
    QVERIFY(live);
    QVERIFY(live->inherits("QQuick3DModel")); // the composite type derives from Model
    QCOMPARE(importer->metaObject(), live->metaObject());
    QCOMPARE(importer->module(), QByteArray()); // composite type, no module of its own
    QCOMPARE(live->objectName(), QStringLiteral("fromQml"));
    QCOMPARE(qobject_cast<QQuick3DObject *>(live)->parentItem(), root->liveObject());

    // Values from the document stay, overrides are applied on top.
    QCOMPARE(live->property("opacity").toFloat(), 0.75f);
    QCOMPARE(live->property("scale").value<QVector3D>(), QVector3D(2.0f, 2.0f, 2.0f));
    QQmlListReference materials(live, "materials");
    QCOMPARE(materials.count(), 1);

    // Only the override is in the description, not the document's values.
    QCOMPARE(importer->properties().size(), size_t(1));

    // A live edit becomes an override.
    live->setProperty("opacity", 0.25f);
    QCOMPARE(importer->properties().size(), size_t(2));
    QCOMPARE(importer->property("opacity")->value().toFloat(), 0.25f);

    // The imported document's own children are not mirrored into the
    // description, but description children are instantiated under it.
    QCOMPARE(importer->children().size(), size_t(0));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("under");
    Node *child = importer->addChild(std::move(childPtr));
    QVERIFY(child->liveObject());
    QCOMPARE(qobject_cast<QQuick3DObject *>(child->liveObject())->parentItem(), live);

    // Round trip while live keeps kind, source and overrides.
    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    Node *loadedImporter = loaded->roots().front()->children().front().get();
    QCOMPARE(loadedImporter->kind(), Object::Kind::Importer);
    QCOMPARE(loadedImporter->importSource(), thingUrl);
    QCOMPARE(loadedImporter->properties().size(), size_t(2));
    QCOMPARE(loadedImporter->children().size(), size_t(1));

    // A parent without a QML engine cannot instantiate the import; the rest of
    // the tree still comes up.
    QScopedPointer<QObject> plainParent(makeSceneParent());
    QVERIFY(loaded->createLiveTree(qobject_cast<QQuick3DObject *>(plainParent.data())));
    QCOMPARE(loadedImporter->liveObject(), nullptr);
}

void tst_SceneDescV2::qmlExportImporter()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + QLatin1Char('/'));
    const QUrl thingUrl = writeQmlComponent(dir, QStringLiteral("parts/Thing.qml"), kThingQml);
    QVERIFY(!thingUrl.isEmpty());

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));

    auto thingPtr = std::make_unique<QmlImporter>(thingUrl);
    thingPtr->setId("thing");
    thingPtr->setProperty("scale", QVariant::fromValue(QVector3D(2.0f, 2.0f, 2.0f)));
    root->addChild(std::move(thingPtr));

    // Not a local .qml file: falls back to a Loader3D.
    auto remotePtr = std::make_unique<QmlImporter>(QUrl(QStringLiteral("qrc:/parts/Other.qml")));
    remotePtr->setId("other");
    root->addChild(std::move(remotePtr));

    QmlExportOptions options;
    options.baseUrl = baseUrl;
    options.writeHeaderComment = false;
    const QString qml = toQml(scene, options);
    QVERIFY(qml.startsWith(QStringLiteral("import QtQuick\nimport QtQuick3D\nimport \"parts\"\n\n")));
    QVERIFY(qml.contains(QStringLiteral("    Thing {\n        id: thing\n        scale: Qt.vector3d(2, 2, 2)\n    }\n")));
    QVERIFY(qml.contains(QStringLiteral("    Loader3D {\n        id: other\n        source: \"qrc:/parts/Other.qml\"\n    }\n")));

    // The exported document instantiates the component from its directory.
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), baseUrl.resolved(QUrl(QStringLiteral("scene.qml"))));
    std::unique_ptr<QObject> loadedRoot(component.create());
    QVERIFY2(loadedRoot != nullptr, qPrintable(component.errorString()));
    QObject *thing = loadedRoot->findChild<QObject *>(QStringLiteral("fromQml"));
    QVERIFY(thing);
    QVERIFY(thing->inherits("QQuick3DModel"));
    QCOMPARE(thing->property("opacity").toFloat(), 0.75f);
    QCOMPARE(thing->property("scale").value<QVector3D>(), QVector3D(2.0f, 2.0f, 2.0f));
}

// An importer's file name is only declared as an element when it is a type
// name; anything else goes through a loader, where it is a string.
void tst_SceneDescV2::qmlExportImporterInvalidName()
{
    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    auto importerPtr = std::make_unique<QmlImporter>(
            QUrl::fromLocalFile(QStringLiteral("/x/Node{}Item{Component.onCompleted:Qt.quit()}Node.qml")));
    importerPtr->setId("crafted");
    root->addChild(std::move(importerPtr));
    scene.rebuildIndex();

    QmlExportOptions options;
    options.writeHeaderComment = false;
    const QString qml = toQml(scene, options);
    QVERIFY2(qml.contains(QStringLiteral("    Loader3D {\n        id: crafted\n")), qPrintable(qml));
    QVERIFY(!qml.contains(QStringLiteral("\nimport \"")));
}

// A 2D document is held by a plain Node, the way "Node { Item { } }" is.
void tst_SceneDescV2::qmlImporter2DLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl panelUrl = writeQmlComponent(dir, QStringLiteral("Panel.qml"), kPanelQml);
    QVERIFY(!panelUrl.isEmpty());

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(panelUrl);
    importerPtr->setId("panel");
    importerPtr->setProperty("z", 50.0f); // an override on the wrapper node
    Node *importer = root->addChild(std::move(importerPtr));
    QVERIFY(!importer->imports2D());

    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *live = importer->liveObject();
    QVERIFY(live);
    QVERIFY(importer->imports2D());
    QVERIFY(live->inherits("QQuick3DNode"));
    QVERIFY(!live->inherits("QQuick3DItem2D"));
    QCOMPARE(importer->metaObject(), live->metaObject());
    QCOMPARE(qobject_cast<QQuick3DObject *>(live)->parentItem(), root->liveObject());
    QCOMPARE(live->property("z").toFloat(), 50.0f);

    // The item is wrapped by QtQuick3D for rendering and owned along with the
    // node. The wrapper's internals are not mirrored into the description.
    const QList<QQuick3DObject *> wrapperChildren = qobject_cast<QQuick3DObject *>(live)->childItems();
    QCOMPARE(wrapperChildren.size(), 1);
    QVERIFY(wrapperChildren.front()->inherits("QQuick3DItem2D"));
    QCOMPARE(importer->children().size(), size_t(0));
    QPointer<QObject> itemGuard;
#if QT_CONFIG(private_tests)
    {
        auto *item2d = static_cast<QQuick3DItem2D *>(wrapperChildren.front());
        const QList<QQuickItem *> items = item2d->contentItem()->childItems();
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.front()->objectName(), QStringLiteral("fromItem"));
        QCOMPARE(items.front()->width(), 200.0);
        itemGuard = items.front();
    }
#endif

    // A live edit on the node becomes an override like for any importer.
    live->setProperty("x", 10.0f);
    QCOMPARE(importer->property("x")->value().toFloat(), 10.0f);

    // The flag survives a round trip and a clone.
    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    Node *loadedImporter = loaded->roots().front()->children().front().get();
    QCOMPARE(loadedImporter->kind(), Object::Kind::Importer);
    QVERIFY(loadedImporter->imports2D());
    QCOMPARE(loadedImporter->importSource(), panelUrl);
    QVERIFY(importer->clone()->imports2D());

    // Removing the importer takes the wrapper and the item with it.
    QPointer<QObject> liveGuard(live);
    root->removeChild(importer);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(liveGuard.isNull());
    QVERIFY(itemGuard.isNull());
}

void tst_SceneDescV2::qmlExportImporter2D()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + QLatin1Char('/'));
    const QUrl panelUrl = writeQmlComponent(dir, QStringLiteral("ui/Panel.qml"), kPanelQml);
    QVERIFY(!panelUrl.isEmpty());

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));

    // As after a load: the description knows the import is 2D without a live tree.
    auto panelPtr = std::make_unique<QmlImporter>(panelUrl);
    panelPtr->setId("panel");
    panelPtr->setImports2D(true);
    panelPtr->setProperty("z", 50.0f);
    root->addChild(std::move(panelPtr));

    // Not a local .qml file: a QtQuick Loader inside the node.
    auto remotePtr = std::make_unique<QmlImporter>(QUrl(QStringLiteral("qrc:/ui/Other.qml")));
    remotePtr->setId("other");
    remotePtr->setImports2D(true);
    root->addChild(std::move(remotePtr));

    QmlExportOptions options;
    options.baseUrl = baseUrl;
    options.writeHeaderComment = false;
    const QString qml = toQml(scene, options);
    QVERIFY2(qml.startsWith(QStringLiteral("import QtQuick\nimport QtQuick3D\nimport \"ui\"\n\n")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("    Node {\n        id: panel\n        z: 50\n\n        Panel {\n        }\n    }\n")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("    Node {\n        id: other\n\n        Loader {\n            source: \"qrc:/ui/Other.qml\"\n        }\n    }\n")), qPrintable(qml));

    // The exported document instantiates the item inside a plain node.
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), baseUrl.resolved(QUrl(QStringLiteral("scene.qml"))));
    std::unique_ptr<QObject> loadedRoot(component.create());
    QVERIFY2(loadedRoot != nullptr, qPrintable(component.errorString()));
    QQuick3DObject *panelNode = nullptr;
    for (QQuick3DObject *child : qobject_cast<QQuick3DObject *>(loadedRoot.get())->childItems()) {
        if (child->property("z").toFloat() == 50.0f)
            panelNode = child;
    }
    QVERIFY(panelNode);
    QVERIFY(panelNode->inherits("QQuick3DNode"));
    const QList<QQuick3DObject *> panelChildren = panelNode->childItems();
    QCOMPARE(panelChildren.size(), 1);
    QVERIFY(panelChildren.front()->inherits("QQuick3DItem2D"));
#if QT_CONFIG(private_tests)
    auto *item2d = static_cast<QQuick3DItem2D *>(panelChildren.front());
    const QList<QQuickItem *> items = item2d->contentItem()->childItems();
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.front()->objectName(), QStringLiteral("fromItem"));
#endif
}

// Reloading picks up a changed document while the description, its overrides
// and its children stay.
void tst_SceneDescV2::reloadImportLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl thingUrl = writeQmlComponent(dir, QStringLiteral("Thing.qml"), kThingQml);
    QVERIFY(!thingUrl.isEmpty());

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(thingUrl);
    importerPtr->setId("thing");
    importerPtr->setProperty("scale", QVariant::fromValue(QVector3D(2.0f, 2.0f, 2.0f)));
    Node *importer = root->addChild(std::move(importerPtr));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("under");
    Node *child = importer->addChild(std::move(childPtr));

    // Not live yet: nothing to reload.
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("no live scene parent")));
    QVERIFY(!importer->reloadImport());

    QVERIFY(scene.createLiveTree(sceneParent));
    QPointer<QObject> oldLive(importer->liveObject());
    QVERIFY(oldLive);
    QObject *childLive = child->liveObject();
    QVERIFY(childLive);
    QCOMPARE(oldLive->property("opacity").toFloat(), 0.75f);

    // Change the document on disk and reload.
    const QByteArray changed = QByteArray(kThingQml).replace("fromQml", "fromQml2").replace("0.75", "0.25");
    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Thing.qml"), changed).isEmpty());
    QVERIFY(importer->reloadImport());

    QObject *live = importer->liveObject();
    QVERIFY(live);
    QVERIFY(live != oldLive.data());
    QCOMPARE(live->objectName(), QStringLiteral("fromQml2"));
    QCOMPARE(live->property("opacity").toFloat(), 0.25f);
    // The override is applied again, the child is instantiated again under
    // the new object, the description and the index follow.
    QCOMPARE(live->property("scale").value<QVector3D>(), QVector3D(2.0f, 2.0f, 2.0f));
    QCOMPARE(qobject_cast<QQuick3DObject *>(live)->parentItem(), root->liveObject());
    QVERIFY(child->liveObject());
    QVERIFY(child->liveObject() != childLive);
    QCOMPARE(qobject_cast<QQuick3DObject *>(child->liveObject())->parentItem(), live);
    QCOMPARE(importer->children().size(), size_t(1));
    QCOMPARE(root->children().size(), size_t(1));
    QCOMPARE(scene.objectByLive(live), importer);
    QCOMPARE(scene.objectByLive(child->liveObject()), child);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(oldLive.isNull());

    // Live sync works on the new object.
    live->setProperty("opacity", 0.5f);
    QCOMPARE(importer->property("opacity")->value().toFloat(), 0.5f);
}

// A document may change between 2D and 3D; the wrapper follows.
void tst_SceneDescV2::reloadImportChangesKind()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl url = writeQmlComponent(dir, QStringLiteral("Mixed.qml"), kPanelQml);

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(url);
    importerPtr->setId("mixed");
    Node *importer = root->addChild(std::move(importerPtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    QVERIFY(importer->imports2D());

    // 2D to 3D.
    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Mixed.qml"), kThingQml).isEmpty());
    QVERIFY(importer->reloadImport());
    QVERIFY(!importer->imports2D());
    QVERIFY(importer->liveObject()->inherits("QQuick3DModel"));

    // And back, with a wider item this time.
    const QByteArray wider = QByteArray(kPanelQml).replace("width: 200", "width: 300");
    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Mixed.qml"), wider).isEmpty());
    QVERIFY(importer->reloadImport());
    QVERIFY(importer->imports2D());
    QVERIFY(importer->liveObject()->inherits("QQuick3DNode"));
#if QT_CONFIG(private_tests)
    const QList<QQuick3DObject *> wrapperChildren = qobject_cast<QQuick3DObject *>(importer->liveObject())->childItems();
    QCOMPARE(wrapperChildren.size(), 1);
    auto *item2d = static_cast<QQuick3DItem2D *>(wrapperChildren.front());
    QCOMPARE(item2d->contentItem()->childItems().front()->width(), 300.0);
#endif
}

// A broken document leaves the node without a live object; fixing the file
// and reloading brings it back with its overrides and children.
void tst_SceneDescV2::reloadImportFailure()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl thingUrl = writeQmlComponent(dir, QStringLiteral("Thing.qml"), kThingQml);

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(thingUrl);
    importerPtr->setId("thing");
    importerPtr->setProperty("scale", QVariant::fromValue(QVector3D(2.0f, 2.0f, 2.0f)));
    Node *importer = root->addChild(std::move(importerPtr));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("under");
    Node *child = importer->addChild(std::move(childPtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    QPointer<QObject> oldLive(importer->liveObject());
    QVERIFY(oldLive);

    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Thing.qml"), "import QtQuick3D\nModel {\n    source: \n").isEmpty());
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot import .*Thing.qml")));
    QVERIFY(!importer->reloadImport());
    QCOMPARE(importer->liveObject(), nullptr);
    QCOMPARE(child->liveObject(), nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(oldLive.isNull());
    QCOMPARE(scene.objectById("thing"), importer); // the description is intact
    QCOMPARE(importer->properties().size(), size_t(1));
    QCOMPARE(root->children().size(), size_t(1));

    // Fixed: the node comes back, with its override and its child.
    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Thing.qml"), kThingQml).isEmpty());
    QVERIFY(importer->reloadImport());
    QObject *live = importer->liveObject();
    QVERIFY(live);
    QCOMPARE(live->property("scale").value<QVector3D>(), QVector3D(2.0f, 2.0f, 2.0f));
    QCOMPARE(scene.objectByLive(live), importer);
    QVERIFY(child->liveObject());
    QCOMPARE(qobject_cast<QQuick3DObject *>(child->liveObject())->parentItem(), live);

    // A plain node is not an importer.
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("not an importer")));
    QVERIFY(!root->reloadImport());
}

// A parent's own reference to a child (a model's instanceRoot) follows the
// child's live object through removal and re-insertion, although the parent's
// agent guards the structural change while it happens.
void tst_SceneDescV2::parentReferenceFollowsChild()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("m");
    modelPtr->setProperty("instanceRoot", QVariant(QByteArrayLiteral("n")), Property::IsObjectRef);
    Node *model = scene.addRoot(std::move(modelPtr));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("n");
    Node *child = model->addChild(std::move(childPtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *liveModel = model->liveObject();
    QVERIFY(liveModel);
    QCOMPARE(liveModel->property("instanceRoot").value<QObject *>(), child->liveObject());

    // Removed: the reference is null before the child's object goes away.
    std::unique_ptr<Node> taken = model->removeChild(child);
    QVERIFY(taken);
    QCOMPARE(liveModel->property("instanceRoot").value<QObject *>(), nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    // Back in: the reference points at the new instance.
    Node *back = model->insertChild(0, std::move(taken));
    QVERIFY(back->liveObject());
    QCOMPARE(liveModel->property("instanceRoot").value<QObject *>(), back->liveObject());
}

// A failed reload of an imported node leaves the node without a live object;
// references to it (another model's instanceRoot) are null until a reload
// succeeds, not left pointing at the destroyed instance.
void tst_SceneDescV2::failedReloadClearsReferences()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl thingUrl = writeQmlComponent(dir, QStringLiteral("Thing.qml"), kThingQml);

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(thingUrl);
    importerPtr->setId("thing");
    Node *importer = root->addChild(std::move(importerPtr));
    auto refPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    refPtr->setId("ref");
    refPtr->setProperty("instanceRoot", QVariant(QByteArrayLiteral("thing")), Property::IsObjectRef);
    Node *ref = root->addChild(std::move(refPtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *liveRef = ref->liveObject();
    QVERIFY(liveRef);
    QCOMPARE(liveRef->property("instanceRoot").value<QObject *>(), importer->liveObject());

    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Thing.qml"), "import QtQuick3D\nModel {\n    source: \n").isEmpty());
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot import .*Thing.qml")));
    QVERIFY(!importer->reloadImport());
    QCOMPARE(importer->liveObject(), nullptr);
    QCOMPARE(liveRef->property("instanceRoot").value<QObject *>(), nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Thing.qml"), kThingQml).isEmpty());
    QVERIFY(importer->reloadImport());
    QVERIFY(importer->liveObject());
    QCOMPARE(liveRef->property("instanceRoot").value<QObject *>(), importer->liveObject());
}

// -----------------------------------------------------------------------------
// Imported resources
// -----------------------------------------------------------------------------

void tst_SceneDescV2::resourceImporterRoundTrip()
{
    const QUrl source(QStringLiteral("file:///tmp/materials/Shiny.qml"));
    Component scene;
    addModelReferencing(scene, "shiny");
    auto matPtr = std::make_unique<QmlResourceImporter>(source);
    matPtr->setId("shiny");
    matPtr->setProperty("shine", 0.25);
    Resource *mat = scene.addResource(std::move(matPtr));
    QCOMPARE(mat->kind(), Object::Kind::ResourceImporter);
    QVERIFY(mat->isImporter());
    QCOMPARE(mat->importSource(), source);
    QCOMPARE(mat->metaObject(), nullptr); // no type of its own while detached

    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    QCOMPARE(loaded->resources().size(), size_t(1));
    Resource *loadedMat = loaded->resources().front();
    QCOMPARE(loadedMat->kind(), Object::Kind::ResourceImporter);
    QCOMPARE(loadedMat->typeName(), QByteArray("QmlResourceImporter"));
    QCOMPARE(loadedMat->importSource(), source);
    QCOMPARE(loadedMat->properties().size(), size_t(1));
    QCOMPARE(loadedMat->property("shine")->value().toDouble(), 0.25);
    // The model's reference survives and resolves to the imported resource.
    QCOMPARE(loaded->objectById("shiny"), loadedMat);
    const Property *materials = loaded->roots().front()->children().front()->property("materials");
    QVERIFY(materials);
    QCOMPARE(materials->value().value<QByteArrayList>(), QByteArrayList{ "shiny" });
}

// With a base directory, local URLs under it are stored relative to it, so
// a document and its neighbours can move together; URLs elsewhere, non-file
// URLs and documents written without a base are untouched.
void tst_SceneDescV2::relativeUrlRoundTrip()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir(root.path()).mkpath(QStringLiteral("project"));
    const QString oldDir = root.filePath(QStringLiteral("project"));
    const QUrl oldBase = QUrl::fromLocalFile(oldDir);
    const QUrl materialUrl = QUrl::fromLocalFile(oldDir + QStringLiteral("/materials/Rust.qml"));
    const QUrl textureUrl = QUrl::fromLocalFile(oldDir + QStringLiteral("/textures/rust.png"));
    const QUrl outsideUrl = QUrl::fromLocalFile(QStringLiteral("/opt/shared/common.png"));
    const QUrl remoteUrl(QStringLiteral("qrc:/textures/builtin.png"));

    Component scene;
    addModelReferencing(scene, "rust");
    auto matPtr = std::make_unique<QmlResourceImporter>(materialUrl);
    matPtr->setId("rust");
    scene.addResource(std::move(matPtr));
    auto texPtr = std::make_unique<Resource>("Texture");
    texPtr->setId("tex");
    texPtr->setProperty("source", textureUrl, Property::IsUrl);
    scene.addResource(std::move(texPtr));
    auto tex2Ptr = std::make_unique<Resource>("Texture");
    tex2Ptr->setId("tex2");
    tex2Ptr->setProperty("source", outsideUrl, Property::IsUrl);
    scene.addResource(std::move(tex2Ptr));
    auto tex3Ptr = std::make_unique<Resource>("Texture");
    tex3Ptr->setId("tex3");
    tex3Ptr->setProperty("source", remoteUrl, Property::IsUrl);
    scene.addResource(std::move(tex3Ptr));
    // A built-in mesh: a fragment-only URL, not a path to make relative or
    // to resolve against the document directory.
    const QUrl builtinMesh(QStringLiteral("#Cube"));
    auto cubePtr = std::make_unique<Node>("Model");
    cubePtr->setId("cube");
    cubePtr->setProperty("source", builtinMesh, Property::IsUrl);
    scene.addRoot(std::move(cubePtr));
    // A local file with a fragment keeps the fragment through relativisation.
    const QUrl fragmentUrl = QUrl::fromLocalFile(oldDir + QStringLiteral("/meshes/parts.mesh"));
    QUrl fragmentUrlWithPart = fragmentUrl;
    fragmentUrlWithPart.setFragment(QStringLiteral("wheel"));
    auto partPtr = std::make_unique<Node>("Model");
    partPtr->setId("part");
    partPtr->setProperty("source", fragmentUrlWithPart, Property::IsUrl);
    scene.addRoot(std::move(partPtr));

    const QByteArray data = scene.toCbor(oldBase);
    // Files in the project are relative in the document; one outside it
    // stays absolute rather than becoming a path up out of the project.
    QVERIFY(data.contains("materials/Rust.qml"));
    QVERIFY(!data.contains(oldDir.toUtf8()));
    QVERIFY(data.contains(outsideUrl.toString().toUtf8()));
    QVERIFY(!data.contains("../"));
    QVERIFY(data.contains("qrc:/textures/builtin.png"));
    QVERIFY(data.contains("#Cube"));
    QVERIFY(data.contains("meshes/parts.mesh#wheel"));

    // Move the whole project directory and read the document from there.
    const QString newDir = root.filePath(QStringLiteral("moved"));
    QVERIFY(QDir(root.path()).rename(QStringLiteral("project"), QStringLiteral("moved")));
    const QUrl newBase = QUrl::fromLocalFile(newDir);
    std::unique_ptr<Component> loaded = Component::fromCbor(data, newBase);
    QVERIFY(loaded);
    QCOMPARE(loaded->objectById("rust")->importSource(), QUrl::fromLocalFile(newDir + QStringLiteral("/materials/Rust.qml")));
    QCOMPARE(loaded->objectById("tex")->property("source")->value().toUrl(),
             QUrl::fromLocalFile(newDir + QStringLiteral("/textures/rust.png")));
    QCOMPARE(loaded->objectById("tex2")->property("source")->value().toUrl(), outsideUrl);
    QCOMPARE(loaded->objectById("tex3")->property("source")->value().toUrl(), remoteUrl);
    QCOMPARE(loaded->objectById("cube")->property("source")->value().toUrl(), builtinMesh);
    QUrl movedPart = QUrl::fromLocalFile(newDir + QStringLiteral("/meshes/parts.mesh"));
    movedPart.setFragment(QStringLiteral("wheel"));
    QCOMPARE(loaded->objectById("part")->property("source")->value().toUrl(), movedPart);
    // A second round trip through another directory leaves the built-in
    // mesh alone as well (the bug turned it into that directory's URL).
    std::unique_ptr<Component> again = Component::fromCbor(loaded->toCbor(newBase), oldBase);
    QVERIFY(again);
    QCOMPARE(again->objectById("cube")->property("source")->value().toUrl(), builtinMesh);

    // Without a base nothing is rewritten in either direction.
    const QByteArray absolute = scene.toCbor();
    QVERIFY(absolute.contains(oldDir.toUtf8()));
    std::unique_ptr<Component> plain = Component::fromCbor(absolute);
    QVERIFY(plain);
    QCOMPARE(plain->objectById("rust")->importSource(), materialUrl);
    std::unique_ptr<Component> unresolved = Component::fromCbor(data);
    QVERIFY(unresolved);
    QCOMPARE(unresolved->objectById("rust")->importSource(), QUrl(QStringLiteral("materials/Rust.qml")));
}

void tst_SceneDescV2::qmlResourceImporterLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl shinyUrl = writeQmlComponent(dir, QStringLiteral("Shiny.qml"), kShinyQml);
    QVERIFY(!shinyUrl.isEmpty());

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    Node *model = addModelReferencing(scene, "shiny");
    auto matPtr = std::make_unique<QmlResourceImporter>(shinyUrl);
    matPtr->setId("shiny");
    matPtr->setProperty("shine", 0.25); // override of the declared parameter
    Resource *mat = scene.addResource(std::move(matPtr));

    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *live = mat->liveObject();
    QVERIFY(live);
    QVERIFY(live->inherits("QQuick3DPrincipledMaterial"));
    QCOMPARE(live->objectName(), QStringLiteral("fromShiny"));
    QCOMPARE(mat->metaObject(), live->metaObject());
    QCOMPARE(mat->module(), QByteArray());
    QCOMPARE(live->parent(), sceneParent);
    // The override reaches the declared property, and the binding follows.
    QCOMPARE(live->property("shine").toDouble(), 0.25);
    QCOMPARE(live->property("roughness").toFloat(), 0.25f);
    // The model's materials list resolved to the imported material.
    QQmlListReference materials(model->liveObject(), "materials");
    QCOMPARE(materials.count(), 1);
    QCOMPARE(materials.at(0), live);
    QCOMPARE(scene.objectByLive(live), mat);

    // A resource added to a live tree is instantiated the same way.
    auto secondPtr = std::make_unique<QmlResourceImporter>(shinyUrl);
    secondPtr->setId("shiny2");
    Resource *second = scene.addResourceLive(std::move(secondPtr));
    QVERIFY(second->liveObject());
    QVERIFY(second->liveObject()->inherits("QQuick3DPrincipledMaterial"));
    QCOMPARE(second->liveObject()->property("shine").toDouble(), 0.5);
}

void tst_SceneDescV2::qmlImporterDeclaredPropertyMirrored()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl shinyUrl = writeQmlComponent(dir, QStringLiteral("Shiny.qml"), kShinyQml);
    QVERIFY(!shinyUrl.isEmpty());

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    QByteArrayList changed;
    scene.setPropertyChangedCallback([&](Object *, const QByteArray &name, const QVariant &) {
        changed.append(name);
    });
    addModelReferencing(scene, "shiny");
    auto matPtr = std::make_unique<QmlResourceImporter>(shinyUrl);
    matPtr->setId("shiny");
    Resource *mat = scene.addResource(std::move(matPtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *live = mat->liveObject();
    QVERIFY(live);
    QVERIFY(!mat->property("shine"));

    // The declared parameter is not designable (composite types do not record
    // that), but it is the component's interface: a live edit of it becomes
    // an override, as it would for a C++ property.
    QVERIFY(live->setProperty("shine", 0.75));
    const Property *shine = mat->property("shine");
    QVERIFY(shine);
    QCOMPARE(shine->value().toDouble(), 0.75);
    QVERIFY(changed.contains("shine"));

    // The override survives a round trip and is pushed to a new instance.
    const QByteArray cbor = scene.toCbor();
    std::unique_ptr<Component> loaded = Component::fromCbor(cbor);
    QVERIFY(loaded);
    Object *loadedMat = loaded->objectById("shiny");
    QVERIFY(loadedMat);
    QCOMPARE(loadedMat->property("shine")->value().toDouble(), 0.75);
    QVERIFY(loaded->createLiveTree(sceneParent));
    QVERIFY(loadedMat->liveObject());
    QCOMPARE(loadedMat->liveObject()->property("shine").toDouble(), 0.75);
    QCOMPARE(loadedMat->liveObject()->property("roughness").toFloat(), 0.75f);
}

void tst_SceneDescV2::reloadResourceImportLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl shinyUrl = writeQmlComponent(dir, QStringLiteral("Shiny.qml"), kShinyQml);

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());

    Component scene;
    Node *model = addModelReferencing(scene, "shiny");
    auto matPtr = std::make_unique<QmlResourceImporter>(shinyUrl);
    matPtr->setId("shiny");
    matPtr->setProperty("shine", 0.25);
    Resource *mat = scene.addResource(std::move(matPtr));

    // Not live yet: nothing to reload.
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("no live scene parent")));
    QVERIFY(!mat->reloadImport());

    QVERIFY(scene.createLiveTree(sceneParent));
    QPointer<QObject> oldLive(mat->liveObject());
    QVERIFY(oldLive);

    // The document changes its root type; the resource keeps its id, the
    // override applies again and the model follows the new instance.
    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Shiny.qml"), kShinyCustomQml).isEmpty());
    QVERIFY(mat->reloadImport());
    QObject *live = mat->liveObject();
    QVERIFY(live);
    QVERIFY(live != oldLive.data());
    QVERIFY(live->inherits("QQuick3DCustomMaterial"));
    QCOMPARE(live->objectName(), QStringLiteral("fromShiny2"));
    QCOMPARE(live->property("shine").toDouble(), 0.25);
    QCOMPARE(scene.objectByLive(live), mat);
    QQmlListReference materials(model->liveObject(), "materials");
    QCOMPARE(materials.count(), 1);
    QCOMPARE(materials.at(0), live);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(oldLive.isNull());
    QCOMPARE(materials.count(), 1); // the model did not lose the new instance

    // A broken document leaves the resource without a live object and the
    // model without that material; fixing the file brings both back.
    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Shiny.qml"), "import QtQuick3D\nPrincipledMaterial {\n    baseColor: \n").isEmpty());
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot import .*Shiny.qml")));
    QVERIFY(!mat->reloadImport());
    QCOMPARE(mat->liveObject(), nullptr);
    QCOMPARE(materials.count(), 0);
    QCOMPARE(scene.objectById("shiny"), mat);
    QCOMPARE(mat->properties().size(), size_t(1));

    QVERIFY(!writeQmlComponent(dir, QStringLiteral("Shiny.qml"), kShinyQml).isEmpty());
    QVERIFY(mat->reloadImport());
    QVERIFY(mat->liveObject());
    QVERIFY(mat->liveObject()->inherits("QQuick3DPrincipledMaterial"));
    QCOMPARE(mat->liveObject()->property("roughness").toFloat(), 0.25f);
    QCOMPARE(materials.count(), 1);
    QCOMPARE(materials.at(0), mat->liveObject());

    // A plain resource is not an importer.
    auto plainPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    plainPtr->setId("plain");
    Resource *plain = scene.addResourceLive(std::move(plainPtr));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("not an importer")));
    QVERIFY(!plain->reloadImport());
}

void tst_SceneDescV2::qmlExportResourceImporter()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + QLatin1Char('/'));
    const QUrl shinyUrl = writeQmlComponent(dir, QStringLiteral("materials/Shiny.qml"), kShinyQml);
    QVERIFY(!shinyUrl.isEmpty());

    Component scene;
    addModelReferencing(scene, "shiny");
    auto matPtr = std::make_unique<QmlResourceImporter>(shinyUrl);
    matPtr->setId("shiny");
    matPtr->setProperty("shine", 0.25);
    scene.addResource(std::move(matPtr));
    // Not declarable as an element: skipped with a comment.
    auto remotePtr = std::make_unique<QmlResourceImporter>(QUrl(QStringLiteral("qrc:/materials/other.qml")));
    remotePtr->setId("other");
    scene.addResource(std::move(remotePtr));

    scene.rebuildIndex(); // the exporter resolves the model's reference by id

    QmlExportOptions options;
    options.baseUrl = baseUrl;
    options.writeHeaderComment = false;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Skipping imported resource 'other'")));
    const QString qml = toQml(scene, options);
    QVERIFY2(qml.startsWith(QStringLiteral("import QtQuick\nimport QtQuick3D\nimport \"materials\"\n\n")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("    Shiny {\n        id: shiny\n        shine: 0.25\n    }\n")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("materials: [shiny]")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("// skipped an imported resource that cannot be declared as an element")), qPrintable(qml));

    // The exported document instantiates the material from its directory.
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), baseUrl.resolved(QUrl(QStringLiteral("scene.qml"))));
    std::unique_ptr<QObject> loadedRoot(component.create());
    QVERIFY2(loadedRoot != nullptr, qPrintable(component.errorString()));
    QObject *shiny = loadedRoot->findChild<QObject *>(QStringLiteral("fromShiny"));
    QVERIFY(shiny);
    QVERIFY(shiny->inherits("QQuick3DPrincipledMaterial"));
    QCOMPARE(shiny->property("shine").toDouble(), 0.25);
    QCOMPARE(shiny->property("roughness").toFloat(), 0.25f);
    QObject *cube = nullptr;
    for (QQuick3DObject *child : qobject_cast<QQuick3DObject *>(loadedRoot.get())->childItems()) {
        if (child->inherits("QQuick3DModel"))
            cube = child;
    }
    QVERIFY(cube);
    QQmlListReference materials(cube, "materials");
    QCOMPARE(materials.count(), 1);
    QCOMPARE(materials.at(0), shiny);
}

// Mirrors what an editor "unpack" does: replace a live importer node with a
// plain node built from its live object, in a live tree.
void tst_SceneDescV2::qmlExportDeclaredImportedType()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + QLatin1Char('/'));
    const QUrl shinyUrl = writeQmlComponent(dir, QStringLiteral("materials/Shiny.qml"), kShinyQml);
    QVERIFY(!shinyUrl.isEmpty());

    // A description of resources only, whose first resource cannot be
    // declared: the next one is the document's root element instead.
    Component scene;
    auto remotePtr = std::make_unique<QmlResourceImporter>(QUrl(QStringLiteral("qrc:/materials/other.qml")));
    remotePtr->setId("other");
    scene.addResource(std::move(remotePtr));
    auto *material = scene.addResource(std::make_unique<Resource>("CustomMaterial"));
    material->setId("material");
    material->setProperty("map", QByteArray("shiny"), Property::IsObjectRef | Property::IsDeclared);
    auto shinyPtr = std::make_unique<QmlResourceImporter>(shinyUrl);
    shinyPtr->setId("shiny");
    scene.addResource(std::move(shinyPtr));
    scene.rebuildIndex();

    QmlExportOptions options;
    options.baseUrl = baseUrl;
    options.writeHeaderComment = false;
    const QRegularExpression skipped(QStringLiteral("Skipping imported resource 'other'"));
    QTest::ignoreMessage(QtWarningMsg, skipped);
    QString qml = toQml(scene, options);
    QVERIFY2(qml.contains(QStringLiteral("\nCustomMaterial {\n")), qPrintable(qml));
    // A reference to an imported object is of its document's type.
    QVERIFY2(qml.contains(QStringLiteral("property Shiny map: shiny")), qPrintable(qml));
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(qml.toUtf8(), baseUrl.resolved(QUrl(QStringLiteral("material.qml"))));
        std::unique_ptr<QObject> loaded(component.create());
        QVERIFY2(loaded, qPrintable(component.errorString()));
        QObject *map = loaded->property("map").value<QObject *>();
        QVERIFY(map);
        QVERIFY(map->inherits("QQuick3DPrincipledMaterial"));
    }

    // Or a plain QtObject when the document cannot be declared as an element.
    material->setProperty("other", QByteArray("other"), Property::IsObjectRef | Property::IsDeclared);
    QTest::ignoreMessage(QtWarningMsg, skipped);
    qml = toQml(scene, options);
    QVERIFY2(qml.contains(QStringLiteral("property QtObject other:")), qPrintable(qml));

    // Only importers that cannot be declared: nothing to write.
    Component loaders;
    auto loaderPtr = std::make_unique<QmlResourceImporter>(QUrl(QStringLiteral("qrc:/materials/other.qml")));
    loaderPtr->setId("other");
    loaders.addResource(std::move(loaderPtr));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("no resource can be declared")));
    QString text;
    QTextStream stream(&text);
    QVERIFY(!writeQml(loaders, stream, options));
    stream.flush();
    QVERIFY2(text.isEmpty(), qPrintable(text)); // not even the imports
}

// A declared name the type already has is assigned rather than declared again,
// and one QML cannot declare is left out, so the export loads.
void tst_SceneDescV2::qmlExportDeclaredNames()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    Component scene;
    auto *material = scene.addResource(std::make_unique<Resource>("CustomMaterial"));
    material->setId("material");
    material->setProperty("shift", 1.5f, Property::IsDeclared);
    material->setProperty("lineWidth", 2.0f, Property::IsDeclared);
    material->setProperty("Color", 1.0f, Property::IsDeclared);
    // Valid uniform names in GLSL, but reserved in QML
    material->setProperty("var", 1.0f, Property::IsDeclared);
    material->setProperty("function", 1.0f, Property::IsDeclared);
    scene.rebuildIndex();

    QmlExportOptions options;
    options.writeHeaderComment = false;
    for (const char *name : { "Color", "var", "function" }) {
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Skipping declared property '%1'.*")
                                                                      .arg(QLatin1StringView(name))));
    }
    const QString qml = toQml(scene, options);
    QVERIFY2(qml.contains(QStringLiteral("property real shift: 1.5")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("lineWidth: 2")), qPrintable(qml));
    QVERIFY2(!qml.contains(QStringLiteral("property real lineWidth")), qPrintable(qml));
    QVERIFY2(!qml.contains(QStringLiteral("Color")), qPrintable(qml));
    QVERIFY2(!qml.contains(QStringLiteral(" var")), qPrintable(qml));
    QVERIFY2(!qml.contains(QStringLiteral(" function")), qPrintable(qml));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), QUrl(QStringLiteral("file:///material.qml")));
    std::unique_ptr<QObject> loaded(component.create());
    QVERIFY2(loaded, qPrintable(component.errorString() + u'\n' + qml));
    QCOMPARE(loaded->property("lineWidth").toFloat(), 2.0f);
}

// The resource that holds the others in a description of resources only takes
// them in its default property, which only a default property named data does
// for any type.
void tst_SceneDescV2::qmlExportResourceRoot()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QmlExportOptions options;
    options.writeHeaderComment = false;
    const auto loads = [](const QString &qml) {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(qml.toUtf8(), QUrl(QStringLiteral("file:///resources.qml")));
        std::unique_ptr<QObject> loaded(component.create());
        return loaded != nullptr;
    };

    // A Timeline first, then a Texture: the Texture holds the Timeline.
    Component scene;
    auto timelinePtr = std::make_unique<Resource>(QByteArrayLiteral("Timeline"));
    timelinePtr->setModule("QtQuick.Timeline");
    timelinePtr->setId("timeline");
    scene.addResource(std::move(timelinePtr));
    auto texturePtr = std::make_unique<Resource>(QByteArrayLiteral("Texture"));
    texturePtr->setId("texture");
    scene.addResource(std::move(texturePtr));
    scene.rebuildIndex();
    QString qml = toQml(scene, options);
    QVERIFY2(qml.contains(QStringLiteral("\nTexture {\n")), qPrintable(qml));
    QVERIFY2(loads(qml), qPrintable(qml));

    // An InstanceList is a QtQuick3D object, but its default property is its
    // instances: the Texture holds it.
    Component instances;
    auto listPtr = std::make_unique<Resource>(QByteArrayLiteral("InstanceList"));
    listPtr->setId("instanceList");
    instances.addResource(std::move(listPtr));
    auto mapPtr = std::make_unique<Resource>(QByteArrayLiteral("Texture"));
    mapPtr->setId("map");
    instances.addResource(std::move(mapPtr));
    instances.rebuildIndex();
    qml = toQml(instances, options);
    QVERIFY2(qml.contains(QStringLiteral("\nTexture {\n")), qPrintable(qml));
    QVERIFY2(loads(qml), qPrintable(qml));

    // No QtQuick3D object among them: a Node holds them all.
    Component timelines;
    for (const char *id : { "first", "second" }) {
        auto ptr = std::make_unique<Resource>(QByteArrayLiteral("Timeline"));
        ptr->setModule("QtQuick.Timeline");
        ptr->setId(id);
        timelines.addResource(std::move(ptr));
    }
    timelines.rebuildIndex();
    qml = toQml(timelines, options);
    QVERIFY2(qml.contains(QStringLiteral("\nNode {\n")), qPrintable(qml));
    QVERIFY2(qml.contains(QStringLiteral("import QtQuick3D\n")), qPrintable(qml));
    QVERIFY2(loads(qml), qPrintable(qml));

    // A single resource of any type is the root itself.
    Component single;
    auto onePtr = std::make_unique<Resource>(QByteArrayLiteral("Timeline"));
    onePtr->setModule("QtQuick.Timeline");
    single.addResource(std::move(onePtr));
    qml = toQml(single, options);
    QVERIFY2(qml.contains(QStringLiteral("\nTimeline {\n")), qPrintable(qml));

    // A single resource whose type name cannot be declared leaves nothing to
    // export.
    Component undeclarable;
    undeclarable.addResource(std::make_unique<Resource>(QByteArrayLiteral("Not a type")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Nothing to export.*")));
    qml = toQml(undeclarable, options);
    QVERIFY2(qml.isEmpty(), qPrintable(qml));
}

void tst_SceneDescV2::replaceImporterLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl thingUrl = writeQmlComponent(dir, QStringLiteral("Thing.qml"), kThingQml);

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(thingUrl);
    importerPtr->setId("thing");
    Node *importer = root->addChild(std::move(importerPtr));
    auto underPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    underPtr->setId("under");
    Node *under = importer->addChild(std::move(underPtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *live = importer->liveObject();
    QVERIFY(live);
    QObject *underLive = under->liveObject();
    QVERIFY(underLive);

    // Snapshot: a Model with the source and a captured material.
    auto matPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    matPtr->setId("material");
    matPtr->setProperty("baseColor", QVariant::fromValue(QColor(Qt::red)));
    scene.addResourceLive(std::move(matPtr));
    auto replacement = std::make_unique<Node>(QByteArrayLiteral("Model"));
    replacement->setModule("QtQuick3D");
    replacement->setProperty("source", live->property("source"), Property::IsUrl);
    replacement->setProperty("opacity", live->property("opacity"));
    replacement->setProperty("materials", QVariant::fromValue(QByteArrayList{ QByteArrayLiteral("material") }),
                             Property::IsObjectRefList);

    std::unique_ptr<Node> takenChild = importer->takeChild(under);
    root->removeChild(importer);
    replacement->setId("thing");
    Node *node = root->addChild(std::move(replacement));
    node->addChild(std::move(takenChild));
    scene.rebuildIndex();

    QObject *newLive = node->liveObject();
    QVERIFY(newLive);
    QCOMPARE(QByteArray(newLive->metaObject()->className()), QByteArray("QQuick3DModel"));
    QCOMPARE(qobject_cast<QQuick3DObject *>(newLive)->parentItem(), root->liveObject());
    QCOMPARE(newLive->property("source").toUrl().fragment(), QStringLiteral("Cube"));
    QCOMPARE(newLive->property("opacity").toFloat(), 0.75f);
    QQmlListReference materials(newLive, "materials");
    QCOMPARE(materials.count(), 1);
    // The child kept its live object and now sits under the replacement.
    QCOMPARE(under->liveObject(), underLive);
    QCOMPARE(qobject_cast<QQuick3DObject *>(underLive)->parentItem(), newLive);
    // Flush the deferred deletion of the old importer object; the child survives.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(under->liveObject(), underLive);
}

// Adding a node subtree (a Node holding a Model) to a live, rendering scene
// must attach every level to the render graph: the Model's backend node under
// the Node's, and the Node's under the root's.
void tst_SceneDescV2::liveSubtreeAttachesToRenderGraph()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    if (!isRunningOnRhi())
        QSKIP("This test needs Qt Quick to render through the RHI");

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(64, 64);
    QQmlComponent component(view.engine());
    component.setData("import QtQuick\nimport QtQuick3D\n"
                      "Item { View3D { anchors.fill: parent; importScene: sceneRoot\n"
                      "  PerspectiveCamera { z: 300 }\n"
                      "  Node { id: sceneRoot; objectName: \"sceneRoot\" } } }", QUrl());
    std::unique_ptr<QObject> rootItem(component.create());
    QVERIFY2(rootItem, qPrintable(component.errorString()));
    view.setContent(QUrl(), &component, rootItem.get());
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    auto *sceneParent = rootItem->findChild<QQuick3DObject *>(QStringLiteral("sceneRoot"));
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    auto spatial = [](QObject *o) {
        return static_cast<QSSGRenderNode *>(QQuick3DObjectPrivate::get(qobject_cast<QQuick3DObject *>(o))->spatialNode);
    };
    QTRY_VERIFY(spatial(root->liveObject()) != nullptr);

    // Now add a two-level subtree at runtime, as an unpack does.
    auto innerPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    innerPtr->setId("inner");
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("model");
    modelPtr->setProperty("source", QVariant(QUrl(QStringLiteral("#Cube"))), Property::IsUrl);
    Node *model = innerPtr->addChild(std::move(modelPtr));
    Node *inner = root->addChild(std::move(innerPtr));
    QVERIFY(inner->liveObject() && model->liveObject());

    QTRY_VERIFY(spatial(model->liveObject()) != nullptr);
    QTRY_VERIFY(spatial(inner->liveObject()) != nullptr);
    QCOMPARE(spatial(model->liveObject())->parent, spatial(inner->liveObject()));
    QCOMPARE(spatial(inner->liveObject())->parent, spatial(root->liveObject()));
}

// The editor's unpack: an importer whose document holds a model, material,
// light and camera is replaced by an equivalent plain subtree, in one go, in
// a live rendering scene. Every new backend node must end up attached.
void tst_SceneDescV2::unpackSequenceRenders()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    if (!isRunningOnRhi())
        QSKIP("This test needs Qt Quick to render through the RHI");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl exportedUrl = writeQmlComponent(dir, QStringLiteral("Exported.qml"),
            "import QtQuick\nimport QtQuick3D\n"
            "Node {\n"
            "    PrincipledMaterial { id: mat; baseColor: \"#ffdc783c\" }\n"
            "    Model { id: cube; source: \"#Cube\"; materials: [mat] }\n"
            "    DirectionalLight { eulerRotation: Qt.vector3d(-35, -20, 0) }\n"
            "    PerspectiveCamera { z: 300 }\n"
            "}\n");

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(64, 64);
    QQmlComponent component(view.engine());
    component.setData("import QtQuick\nimport QtQuick3D\n"
                      "Item { View3D { anchors.fill: parent; importScene: sceneRoot\n"
                      "  PerspectiveCamera { z: 300 }\n"
                      "  Node { id: sceneRoot; objectName: \"sceneRoot\" } } }", QUrl());
    std::unique_ptr<QObject> rootItem(component.create());
    QVERIFY2(rootItem, qPrintable(component.errorString()));
    view.setContent(QUrl(), &component, rootItem.get());
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *sceneParent = rootItem->findChild<QQuick3DObject *>(QStringLiteral("sceneRoot"));
    QVERIFY(sceneParent);
    auto spatial = [](QObject *o) {
        return static_cast<QSSGRenderNode *>(QQuick3DObjectPrivate::get(qobject_cast<QQuick3DObject *>(o))->spatialNode);
    };

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(exportedUrl);
    importerPtr->setId("exported");
    Node *importer = root->addChild(std::move(importerPtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    QVERIFY(importer->liveObject());
    QTRY_VERIFY(spatial(importer->liveObject()) != nullptr);

    // Snapshot equivalent to LiveSnapshot::snapshotSubtree() on the importer.
    auto matPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    matPtr->setId("mat");
    matPtr->setProperty("baseColor", QVariant::fromValue(QColor(0xdc, 0x78, 0x3c)));
    scene.addResourceLive(std::move(matPtr));
    auto replacement = std::make_unique<Node>(QByteArrayLiteral("Node"));
    replacement->setId("unpacked");
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("model");
    modelPtr->setProperty("source", QVariant(QUrl(QStringLiteral("#Cube"))), Property::IsUrl);
    modelPtr->setProperty("materials", QVariant::fromValue(QByteArrayList{ QByteArrayLiteral("mat") }),
                          Property::IsObjectRefList);
    Node *model = replacement->addChild(std::move(modelPtr));
    auto lightPtr = std::make_unique<Node>(QByteArrayLiteral("DirectionalLight"));
    lightPtr->setId("light");
    lightPtr->setProperty("eulerRotation", QVariant::fromValue(QVector3D(-35, -20, 0)));
    Node *light = replacement->addChild(std::move(lightPtr));
    auto cameraPtr = std::make_unique<Node>(QByteArrayLiteral("PerspectiveCamera"));
    cameraPtr->setId("camera");
    cameraPtr->setProperty("z", 300.0f);
    Node *camera = replacement->addChild(std::move(cameraPtr));

    root->removeChild(importer);
    Node *unpacked = root->addChild(std::move(replacement));
    scene.rebuildIndex();
    QVERIFY(unpacked->liveObject() && model->liveObject() && light->liveObject() && camera->liveObject());

    QTRY_VERIFY(spatial(model->liveObject()) != nullptr);
    QTRY_VERIFY(spatial(unpacked->liveObject()) != nullptr);
    QCOMPARE(spatial(model->liveObject())->parent, spatial(unpacked->liveObject()));
    QCOMPARE(spatial(light->liveObject())->parent, spatial(unpacked->liveObject()));
    QCOMPARE(spatial(camera->liveObject())->parent, spatial(unpacked->liveObject()));
    QCOMPARE(spatial(unpacked->liveObject())->parent, spatial(root->liveObject()));
    QQmlListReference materials(model->liveObject(), "materials");
    QCOMPARE(materials.count(), 1);
}

// Removing nodes, roots and resources from a live description: the live
// objects go away, the description objects are handed back intact, and
// references to a removed resource can be cleared on both sides.
void tst_SceneDescV2::removeObjects()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> parentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("model");
    modelPtr->setProperty("materials", QVariant::fromValue(QByteArrayList{ QByteArrayLiteral("mat"), QByteArrayLiteral("mat2") }),
                          Property::IsObjectRefList);
    Node *model = root->addChild(std::move(modelPtr));
    auto childPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    childPtr->setId("child");
    Node *child = model->addChild(std::move(childPtr));
    auto matPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    matPtr->setId("mat");
    matPtr->setProperty("baseColorMap", QVariant(QByteArrayLiteral("tex")), Property::IsObjectRef);
    Resource *mat = scene.addResource(std::move(matPtr));
    auto mat2Ptr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    mat2Ptr->setId("mat2");
    scene.addResource(std::move(mat2Ptr));
    auto texPtr = std::make_unique<Resource>(QByteArrayLiteral("Texture"));
    texPtr->setId("tex");
    Resource *tex = scene.addResource(std::move(texPtr));
    auto secondRootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    secondRootPtr->setId("root2");
    Node *secondRoot = scene.addRoot(std::move(secondRootPtr));

    QVERIFY(scene.createLiveTree(sceneParent));
    QPointer<QObject> liveModel = model->liveObject();
    QPointer<QObject> liveChild = child->liveObject();
    QPointer<QObject> liveMat = mat->liveObject();
    QPointer<QObject> liveTex = tex->liveObject();
    QPointer<QObject> liveSecondRoot = secondRoot->liveObject();
    QVERIFY(liveModel && liveChild && liveMat && liveTex && liveSecondRoot);
    QCOMPARE(liveMat->property("baseColorMap").value<QObject *>(), liveTex.data());

    // Clearing references updates the description and the live objects.
    QCOMPARE(scene.clearReferencesTo("tex"), 1);
    QCOMPARE(mat->property("baseColorMap")->value().toByteArray(), QByteArray());
    QVERIFY(mat->property("baseColorMap")->flags().testFlag(Property::IsObjectRef));
    QCOMPARE(liveMat->property("baseColorMap").value<QObject *>(), nullptr);
    QCOMPARE(scene.clearReferencesTo("mat2"), 1);
    QCOMPARE(model->property("materials")->value().value<QByteArrayList>(), QByteArrayList{ QByteArrayLiteral("mat") });
    QQmlListReference materials(liveModel, "materials");
    QCOMPARE(materials.count(), 1);
    QCOMPARE(materials.at(0), liveMat.data());
    QCOMPARE(scene.clearReferencesTo("nobody"), 0);

    // Removing a resource destroys its live object and hands the description back.
    std::unique_ptr<Resource> removedTex = scene.removeResource(tex);
    QVERIFY(removedTex);
    QCOMPARE(removedTex->id(), QByteArray("tex"));
    QCOMPARE(scene.resources().size(), size_t(2));
    QCOMPARE(scene.objectById("tex"), nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(liveTex.isNull());
    QCOMPARE(removedTex->liveObject(), nullptr);

    // Removing a node returns the intact subtree with all live objects gone.
    std::unique_ptr<Node> removedModel = root->removeChild(model);
    QVERIFY(removedModel);
    QCOMPARE(removedModel->children().size(), size_t(1));
    QCOMPARE(removedModel->parent(), nullptr);
    QVERIFY(root->children().empty());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(liveModel.isNull());
    QVERIFY(liveChild.isNull());
    QCOMPARE(scene.removeResource(tex), nullptr); // already gone

    // The subtree can be added back and comes alive again.
    Node *readded = root->addChild(std::move(removedModel));
    QVERIFY(readded->liveObject());
    QVERIFY(readded->children().front()->liveObject());
    QQmlListReference readdedMaterials(readded->liveObject(), "materials");
    QCOMPARE(readdedMaterials.count(), 1);

    // Roots can be removed too.
    std::unique_ptr<Node> removedRoot = scene.removeRoot(secondRoot);
    QVERIFY(removedRoot);
    QCOMPARE(scene.roots().size(), size_t(1));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(liveSecondRoot.isNull());
    QCOMPARE(scene.removeRoot(secondRoot), nullptr);
}

// insertChild() places a node at a given position, live too, and the change
// callback reports the description's previous value for undo recording.
void tst_SceneDescV2::insertChildAndOldValue()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> parentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    auto a = std::make_unique<Node>(QByteArrayLiteral("Node"));
    a->setId("a");
    auto c = std::make_unique<Node>(QByteArrayLiteral("Node"));
    c->setId("c");
    root->addChild(std::move(a));
    Node *cNode = root->addChild(std::move(c));
    QVERIFY(scene.createLiveTree(sceneParent));

    auto b = std::make_unique<Node>(QByteArrayLiteral("Model"));
    b->setId("b");
    b->setProperty("opacity", 0.5f);
    Node *bNode = root->insertChild(1, std::move(b));
    QCOMPARE(root->children().size(), size_t(3));
    QCOMPARE(root->children()[1].get(), bNode);
    QCOMPARE(root->indexOfChild(bNode), size_t(1));
    QCOMPARE(root->indexOfChild(cNode), size_t(2));
    QVERIFY(bNode->liveObject());
    QCOMPARE(qobject_cast<QQuick3DObject *>(bNode->liveObject())->parentItem(), root->liveObject());
    QCOMPARE(bNode->liveObject()->property("opacity").toFloat(), 0.5f);

    // Out-of-range indices append; a foreign node reports the child count.
    Node *d = root->insertChild(99, std::make_unique<Node>(QByteArrayLiteral("Node")));
    QCOMPARE(root->children().back().get(), d);
    QCOMPARE(root->indexOfChild(root), root->children().size());

    // The callback carries the previous description value, or an invalid
    // variant when the property was not in the description yet.
    QList<std::pair<QByteArray, QVariant>> changes;
    scene.setPropertyChangedCallback([&](Object *object, const QByteArray &name, const QVariant &oldValue) {
        if (object == bNode)
            changes.append({ name, oldValue });
    });
    bNode->liveObject()->setProperty("opacity", 0.25f);
    bNode->liveObject()->setProperty("castsShadows", false);
    QCOMPARE(changes.size(), 2);
    QCOMPARE(changes[0].first, QByteArray("opacity"));
    QCOMPARE(changes[0].second, QVariant(0.5f));
    QCOMPARE(changes[1].first, QByteArray("castsShadows"));
    QVERIFY(!changes[1].second.isValid());
    QCOMPARE(bNode->property("opacity")->value(), QVariant(0.25f));
}

// Deleting a joint through the edit list would leave the skin's joints and
// inverse bind poses out of step, so the skin goes; deleting a model takes
// the skin and morph targets only it used with it.
void tst_SceneDescV2::editDeleteJointDropsSkin()
{
    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    for (const char *joint : { "bone1", "bone2" }) {
        auto jointPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
        jointPtr->setId(joint);
        jointPtr->setObjectName(joint);
        rootPtr->addChild(std::move(jointPtr));
    }
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("body");
    modelPtr->setObjectName("body");
    modelPtr->setProperty("skin", QByteArray("skin"), Property::IsObjectRef);
    rootPtr->addChild(std::move(modelPtr));
    auto facePtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    facePtr->setId("face");
    facePtr->setObjectName("face");
    facePtr->setProperty("morphTargets", QVariant::fromValue(QByteArrayList{ "smile" }), Property::IsObjectRefList);
    rootPtr->addChild(std::move(facePtr));
    scene.addRoot(std::move(rootPtr));
    auto skinPtr = std::make_unique<Resource>(QByteArrayLiteral("Skin"));
    skinPtr->setId("skin");
    skinPtr->setProperty("joints", QVariant::fromValue(QByteArrayList{ "bone1", "bone2" }), Property::IsObjectRefList);
    skinPtr->setProperty("inverseBindPoses", QVariant::fromValue(QList<QMatrix4x4>{ QMatrix4x4(), QMatrix4x4() }));
    scene.addResource(std::move(skinPtr));
    auto smilePtr = std::make_unique<Resource>(QByteArrayLiteral("MorphTarget"));
    smilePtr->setId("smile");
    scene.addResource(std::move(smilePtr));
    // The morph target is animated, which does not keep it.
    auto timelinePtr = std::make_unique<Resource>(QByteArrayLiteral("Timeline"));
    timelinePtr->setId("timeline");
    timelinePtr->setModule("QtQuick.Timeline");
    Resource *timeline = scene.addResource(std::move(timelinePtr));
    auto weightPtr = std::make_unique<KeyframeGroup>();
    weightPtr->setTargetId("smile");
    weightPtr->setTargetProperty("weight");
    weightPtr->setKeys({ { 0.0, 0.0, {}, false }, { 1000.0, 1.0, {}, false } });
    timeline->addOwned("keyframeGroups", std::move(weightPtr));
    scene.rebuildIndex();

    const auto deletion = [](const char *type, const char *name) {
        QJsonObject entry { { QStringLiteral("command"), QStringLiteral("delete") },
                            { QStringLiteral("type"), QString::fromLatin1(type) },
                            { QStringLiteral("name"), QString::fromLatin1(name) } };
        return QJsonObject { { QStringLiteral("editList"), QJsonArray { entry } } };
    };

    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("skin 'skin' loses a joint.*")));
    applyEdit(scene, deletion("Transform", "bone2"), QString());
    QCOMPARE(scene.objectById("skin"), nullptr);
    Object *body = scene.objectById("body");
    QVERIFY(body);
    QVERIFY(!body->property("skin") || body->property("skin")->value().toByteArray().isEmpty());

    applyEdit(scene, deletion("Model", "face"), QString());
    QCOMPARE(scene.objectById("face"), nullptr);
    QCOMPARE(scene.objectById("smile"), nullptr);
    QCOMPARE(scene.resources().size(), size_t(1));
    QVERIFY(timeline->ownedObjects("keyframeGroups").empty());
}

// A texture file named with characters a payload name cannot have is
// carried under a cleaned name that its source refers to.
void tst_SceneDescV2::editTexturePayloadName()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile image(dir.filePath(QStringLiteral("wood#2%.png")));
    QVERIFY(image.open(QIODevice::WriteOnly));
    image.write(QByteArrayLiteral("image"));
    image.close();

    Component scene;
    const QJsonObject changes {
        { QStringLiteral("editList"),
          QJsonArray { QJsonObject { { QStringLiteral("command"), QStringLiteral("add") },
                                     { QStringLiteral("type"), QStringLiteral("Texture") },
                                     { QStringLiteral("name"), QStringLiteral("wood") },
                                     { QStringLiteral("source"),
                                       QJsonObject { { QStringLiteral("url"), QStringLiteral("wood#2%.png") } } } } } }
    };
    applyEdit(scene, changes, dir.path());

    QCOMPARE(scene.resources().size(), size_t(1));
    const Property *source = scene.resources().front()->property("source");
    QVERIFY(source);
    QCOMPARE(source->value().toUrl(), Component::payloadUrl(QStringLiteral("maps/wood_2_.png")));
    QCOMPARE(scene.payload(QStringLiteral("maps/wood_2_.png")), QByteArrayLiteral("image"));
}

// clone() yields a detached deep copy that can be made unique and added
// next to the original, coming alive with the same content.
void tst_SceneDescV2::cloneSubtree()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> parentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    Node *root = scene.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    auto matPtr = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    matPtr->setId("mat");
    scene.addResource(std::move(matPtr));
    auto groupPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    groupPtr->setId("group");
    groupPtr->setObjectName("Group");
    groupPtr->setModule("QtQuick3D");
    groupPtr->setProperty("position", QVariant::fromValue(QVector3D(1, 2, 3)));
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("cube");
    modelPtr->setProperty("source", QVariant(QUrl(QStringLiteral("#Cube"))), Property::IsUrl);
    modelPtr->setProperty("materials", QVariant::fromValue(QByteArrayList{ QByteArrayLiteral("mat") }),
                          Property::IsObjectRefList);
    groupPtr->addChild(std::move(modelPtr));
    auto importerPtr = std::make_unique<QmlImporter>(QUrl(QStringLiteral("file:///tmp/Thing.qml")));
    importerPtr->setId("thing");
    groupPtr->addChild(std::move(importerPtr));
    Node *group = root->addChild(std::move(groupPtr));
    QVERIFY(scene.createLiveTree(sceneParent));

    std::unique_ptr<Node> copy = group->clone();
    QVERIFY(copy);
    QCOMPARE(copy->liveObject(), nullptr);
    QCOMPARE(copy->parent(), nullptr);
    QCOMPARE(copy->typeName(), QByteArray("Node"));
    QCOMPARE(copy->module(), QByteArray("QtQuick3D"));
    QCOMPARE(copy->id(), QByteArray("group"));
    QCOMPARE(copy->objectName(), QByteArray("Group"));
    QCOMPARE(copy->property("position")->value(), QVariant::fromValue(QVector3D(1, 2, 3)));
    QCOMPARE(copy->children().size(), size_t(2));
    Node *copyModel = copy->children()[0].get();
    Node *copyImporter = copy->children()[1].get();
    QCOMPARE(copyModel->parent(), copy.get());
    QCOMPARE(copyModel->property("materials")->value().value<QByteArrayList>(), QByteArrayList{ QByteArrayLiteral("mat") });
    QVERIFY(copyModel->property("source")->flags().testFlag(Property::IsUrl));
    QCOMPARE(copyImporter->kind(), Object::Kind::Importer);
    QCOMPARE(copyImporter->importSource(), QUrl(QStringLiteral("file:///tmp/Thing.qml")));

    // The original is untouched by edits to the copy.
    copy->setProperty("position", QVariant::fromValue(QVector3D(9, 9, 9)));
    QCOMPARE(group->property("position")->value(), QVariant::fromValue(QVector3D(1, 2, 3)));

    // Made unique and added next to the original, the copy comes alive and its
    // model shares the material.
    copy->setId("group2");
    copyModel->setId("cube2");
    copyImporter->setId("thing2");
    Node *added = root->insertChild(root->indexOfChild(group) + 1, std::move(copy));
    QCOMPARE(root->children().size(), size_t(2));
    QCOMPARE(root->children()[1].get(), added);
    QVERIFY(added->liveObject());
    QVERIFY(copyModel->liveObject());
    QQmlListReference materials(copyModel->liveObject(), "materials");
    QCOMPARE(materials.count(), 1);
    QCOMPARE(materials.at(0), scene.objectById("mat")->liveObject());
    QCOMPARE(added->liveObject()->property("position").value<QVector3D>(), QVector3D(9, 9, 9));
}

// A node's x and position describe the same state. When the description
// stores both (a drag on the live object notifies both) and one is written,
// the stored other follows, so a later push or a saved document does not
// override the written value with the stale alias.
void tst_SceneDescV2::aliasPropertiesStayConsistent()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto nodePtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    nodePtr->setId("n");
    nodePtr->setProperty("position", QVariant::fromValue(QVector3D(300.0f, 0.0f, 0.0f)));
    nodePtr->setProperty("x", 300.0f);
    Node *node = scene.addRoot(std::move(nodePtr));
    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *live = node->liveObject();
    QVERIFY(live);
    QCOMPARE(live->property("x").toFloat(), 300.0f);

    // Writing one alias through the description updates the stored other.
    node->setProperty("x", 0.0f);
    QCOMPARE(live->property("position").value<QVector3D>(), QVector3D(0.0f, 0.0f, 0.0f));
    QCOMPARE(node->property("position")->value().value<QVector3D>(), QVector3D(0.0f, 0.0f, 0.0f));

    node->setProperty("position", QVariant::fromValue(QVector3D(5.0f, 0.0f, 0.0f)));
    QCOMPARE(live->property("x").toFloat(), 5.0f);
    QCOMPARE(node->property("x")->value().toFloat(), 5.0f);

    // An unrelated stored property is not touched by the refresh.
    node->setProperty("opacity", 0.5f);
    node->setProperty("x", 7.0f);
    QCOMPARE(node->property("opacity")->value().toFloat(), 0.5f);

    // A document written after this lands a fresh live tree on the same
    // state, whichever alias is pushed last.
    const QByteArray data = scene.toCbor();
    std::unique_ptr<Component> loaded = Component::fromCbor(data);
    QVERIFY(loaded);
    QScopedPointer<QObject> secondParentHolder(makeSceneParent());
    QVERIFY(loaded->createLiveTree(qobject_cast<QQuick3DObject *>(secondParentHolder.data())));
    QObject *reloaded = loaded->objectById("n")->liveObject();
    QVERIFY(reloaded);
    QCOMPARE(reloaded->property("position").value<QVector3D>(), QVector3D(7.0f, 0.0f, 0.0f));
}

// -----------------------------------------------------------------------------
// Keyframe animation (QtQuick.Timeline)
// -----------------------------------------------------------------------------

static bool fuzzyVec(const QVector3D &a, const QVector3D &b, float eps = 1e-3f)
{
    return (a - b).length() <= eps;
}

// root { cube (Node, rest position 1,2,3) }, and a Timeline resource "tl"
// (0..1000, enabled) with a linear position group on the cube: 0 -> (0,0,0),
// 1000 -> (100,0,0).
static std::unique_ptr<Component> makeTimelineScene(KeyframeGroup **groupOut = nullptr)
{
    auto scene = std::make_unique<Component>();
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene->addRoot(std::move(rootPtr));
    auto cubePtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    cubePtr->setId("cube");
    cubePtr->setObjectName("cube");
    cubePtr->setProperty("position", QVariant::fromValue(QVector3D(1, 2, 3)));
    root->addChild(std::move(cubePtr));

    auto timelinePtr = std::make_unique<Resource>(QByteArrayLiteral("Timeline"));
    timelinePtr->setId("tl");
    timelinePtr->setObjectName("tl");
    timelinePtr->setModule("QtQuick.Timeline");
    timelinePtr->setProperty("startFrame", 0.0);
    timelinePtr->setProperty("endFrame", 1000.0);
    timelinePtr->setProperty("enabled", true);
    timelinePtr->setMetadata({ { QStringLiteral("fps"), 30.0 } });
    Resource *timeline = scene->addResource(std::move(timelinePtr));

    auto group = std::make_unique<KeyframeGroup>();
    group->setTargetId("cube");
    group->setTargetProperty("position");
    group->setKeys({ { 0.0, QVariant::fromValue(QVector3D(0, 0, 0)), {}, false },
                     { 1000.0, QVariant::fromValue(QVector3D(100, 0, 0)), {}, false } });
    KeyframeGroup *raw = static_cast<KeyframeGroup *>(timeline->addOwned("keyframeGroups", std::move(group)));
    if (groupOut)
        *groupOut = raw;
    scene->rebuildIndex();
    return scene;
}

static QEasingCurve bezierCurve()
{
    QEasingCurve curve(QEasingCurve::BezierSpline);
    curve.addCubicBezierSegment(QPointF(0.25, 0.1), QPointF(0.25, 1.0), QPointF(1.0, 1.0));
    return curve;
}

void tst_SceneDescV2::keyframeGroupRoundTrip()
{
    Component scene;
    auto timelinePtr = std::make_unique<Resource>(QByteArrayLiteral("Timeline"));
    timelinePtr->setId("tl");
    timelinePtr->setModule("QtQuick.Timeline");
    timelinePtr->setMetadata({ { QStringLiteral("fps"), 24.0 } });
    Resource *timeline = scene.addResource(std::move(timelinePtr));

    auto vec = std::make_unique<KeyframeGroup>();
    vec->setTargetId("cube");
    vec->setTargetProperty("position");
    // Out of order and with a duplicate frame: sorted, the later one wins.
    vec->setKeys({ { 1000.0, QVariant::fromValue(QVector3D(4, 5, 6)), bezierCurve(), false },
                   { 0.0, QVariant::fromValue(QVector3D(1, 2, 3)), {}, true },
                   { 500.0, QVariant::fromValue(QVector3D(9, 9, 9)), QEasingCurve(QEasingCurve::InOutQuad), false },
                   { 500.0, QVariant::fromValue(QVector3D(7, 8, 9)), QEasingCurve(QEasingCurve::InOutQuad), false } });
    QCOMPARE(vec->keyCount(), 3);
    QCOMPARE(vec->keyAt(1).value.value<QVector3D>(), QVector3D(7, 8, 9));
    QVERIFY(!vec->isPackable()); // the bezier curve
    timeline->addOwned("keyframeGroups", std::move(vec));

    auto real = std::make_unique<KeyframeGroup>();
    real->setTargetId("light");
    real->setTargetProperty("brightness");
    QEasingCurve elastic(QEasingCurve::OutElastic);
    elastic.setAmplitude(2.0);
    // Ints convert to the type of the first key.
    real->setKeys({ { 0.0, 1.5, {}, false }, { 250.0, 3, elastic, false } });
    QCOMPARE(real->valueType(), QMetaType::fromType<double>());
    QCOMPARE(real->keyAt(1).value.metaType(), QMetaType::fromType<double>());
    timeline->addOwned("keyframeGroups", std::move(real));

    auto quat = std::make_unique<KeyframeGroup>();
    quat->setTargetId("cube");
    quat->setTargetProperty("rotation");
    const QQuaternion q = QQuaternion::fromEulerAngles(10, 20, 30);
    quat->setKeys({ { 0.0, QVariant::fromValue(QQuaternion()), {}, false }, { 100.0, QVariant::fromValue(q), {}, false } });
    QVERIFY(quat->isPackable());
    timeline->addOwned("keyframeGroups", std::move(quat));

    auto color = std::make_unique<KeyframeGroup>();
    color->setTargetId("mat");
    color->setTargetProperty("baseColor");
    color->setKeys({ { 0.0, QVariant::fromValue(QColor::fromRgbF(0.1f, 0.2f, 0.3f, 0.4f)), {}, false } });
    QVERIFY(!color->isPackable()); // colors would lose precision
    timeline->addOwned("keyframeGroups", std::move(color));

    auto text = std::make_unique<KeyframeGroup>();
    text->setTargetId("label");
    text->setTargetProperty("text");
    text->setKeys({ { 0.0, QStringLiteral("a"), {}, false }, { 10.0, QStringLiteral("b"), {}, false } });
    timeline->addOwned("keyframeGroups", std::move(text));

    auto clip = std::make_unique<Object>(QByteArrayLiteral("TimelineAnimation"));
    clip->setId("clip");
    clip->setModule("QtQuick.Timeline");
    clip->setProperty("loops", -2);
    timeline->addOwned("animations", std::move(clip));

    scene.rebuildIndex();
    QVERIFY(scene.objectById("clip"));

    const QByteArray cbor = scene.toCbor();
    std::unique_ptr<Component> loaded = Component::fromCbor(cbor);
    QVERIFY(loaded);
    QCOMPARE(loaded->resources().size(), size_t(1));
    const Resource *loadedTimeline = loaded->resources().front();
    QCOMPARE(loadedTimeline->metadata().value(QStringLiteral("fps")).toDouble(), 24.0);
    QCOMPARE(loadedTimeline->ownedListNames(), (QByteArrayList{ "keyframeGroups", "animations" }));
    const Object::OwnedList &groups = loadedTimeline->ownedObjects("keyframeGroups");
    QCOMPARE(groups.size(), size_t(5));
    const Object::OwnedList &clips = loadedTimeline->ownedObjects("animations");
    QCOMPARE(clips.size(), size_t(1));
    QCOMPARE(clips.front()->owner(), loadedTimeline);
    QCOMPARE(loaded->objectById("clip"), clips.front().get());

    const auto *lvec = dynamic_cast<const KeyframeGroup *>(groups[0].get());
    QVERIFY(lvec);
    QCOMPARE(lvec->targetId(), QByteArray("cube"));
    QCOMPARE(lvec->targetProperty(), QByteArray("position"));
    QCOMPARE(lvec->valueType(), QMetaType::fromType<QVector3D>());
    QCOMPARE(lvec->keyCount(), 3);
    QCOMPARE(lvec->frameAt(0), 0.0);
    QCOMPARE(lvec->frameAt(1), 500.0);
    QCOMPARE(lvec->frameAt(2), 1000.0);
    QCOMPARE(lvec->keyAt(0).value.value<QVector3D>(), QVector3D(1, 2, 3));
    QVERIFY(lvec->keyAt(0).hold);
    QVERIFY(!lvec->keyAt(1).hold);
    QCOMPARE(lvec->keyAt(1).easing.type(), QEasingCurve::InOutQuad);
    QCOMPARE(lvec->keyAt(2).easing.type(), QEasingCurve::BezierSpline);
    QCOMPARE(lvec->keyAt(2).easing.toCubicSpline(), bezierCurve().toCubicSpline());
    QCOMPARE(lvec->keyAt(2).value.value<QVector3D>(), QVector3D(4, 5, 6));

    const auto *lreal = dynamic_cast<const KeyframeGroup *>(groups[1].get());
    QVERIFY(lreal);
    QCOMPARE(lreal->keyAt(1).value.toDouble(), 3.0);
    QCOMPARE(lreal->keyAt(1).easing.type(), QEasingCurve::OutElastic);
    QCOMPARE(lreal->keyAt(1).easing.amplitude(), 2.0);

    const auto *lquat = dynamic_cast<const KeyframeGroup *>(groups[2].get());
    QVERIFY(lquat);
    QVERIFY(qFuzzyCompare(lquat->keyAt(1).value.value<QQuaternion>(), q));

    const auto *lcolor = dynamic_cast<const KeyframeGroup *>(groups[3].get());
    QVERIFY(lcolor);
    QCOMPARE(lcolor->keyAt(0).value.value<QColor>(), QColor::fromRgbF(0.1f, 0.2f, 0.3f, 0.4f));

    const auto *ltext = dynamic_cast<const KeyframeGroup *>(groups[4].get());
    QVERIFY(ltext);
    QCOMPARE(ltext->keyAt(1).value.toString(), QStringLiteral("b"));

    // A second round trip is byte-identical.
    QCOMPARE(loaded->toCbor(), cbor);

    // A deep clone carries owned objects and keys.
    std::unique_ptr<Object> copy = loadedTimeline->cloneObject();
    QVERIFY(dynamic_cast<Resource *>(copy.get()));
    QCOMPARE(copy->ownedObjects("keyframeGroups").size(), size_t(5));
    const auto *cvec = dynamic_cast<const KeyframeGroup *>(copy->ownedObjects("keyframeGroups")[0].get());
    QVERIFY(cvec);
    QCOMPARE(cvec->keyCount(), 3);
    QCOMPARE(cvec->keyAt(2).easing.type(), QEasingCurve::BezierSpline);
    QCOMPARE(copy->metadata().value(QStringLiteral("fps")).toDouble(), 24.0);

    // Every object is visited, including owned ones.
    int visited = 0;
    loaded->forEachObject([&visited](Object *) { ++visited; });
    QCOMPARE(visited, 7);
    QCOMPARE(collectIds(loadedTimeline), (QSet<QByteArray>{ "tl", "clip" }));
}

void tst_SceneDescV2::keyframeHoldAndPacking()
{
    KeyframeGroup group;
    group.setKeys({ { 0.0, 1.0, {}, true }, { 100.0, 2.0, {}, false }, { 200.0, 3.0, {}, false } });
    const QList<Keyframe> expanded = group.expandedKeys();
    QCOMPARE(expanded.size(), 4);
    QCOMPARE(expanded[1].frame, 100.0 - KeyframeGroup::HoldLead);
    QCOMPARE(expanded[1].value.toDouble(), 1.0);
    QVERIFY(group.isPackable());
    QVERIFY(!group.packedKeyframeData().isEmpty());

    QCOMPARE(group.indexOfKeyAt(100.0), 1);
    QCOMPARE(group.indexOfKeyAt(150.0), -1);
    QCOMPARE(group.lowerBound(150.0), 2);
    QCOMPARE(group.upsertKey({ 100.0, 5.0, {}, false }), 1);
    QCOMPARE(group.keyCount(), 3);
    QCOMPARE(group.keyAt(1).value.toDouble(), 5.0);
    QCOMPARE(group.upsertKey({ 150.0, 6.0, QEasingCurve(QEasingCurve::OutBounce), false }), 2);
    QCOMPARE(group.keyCount(), 4);
    QVERIFY(group.isPackable());
    QEasingCurve tuned(QEasingCurve::OutBack);
    tuned.setOvershoot(3.0);
    group.upsertKey({ 150.0, 6.0, tuned, false });
    QVERIFY(!group.isPackable()); // non-default parameters do not fit the binary format
    QVERIFY(group.packedKeyframeData().isEmpty());
    QVERIFY(group.removeKeyAt(2));
    QVERIFY(group.isPackable());
    QVERIFY(!group.removeKeyAt(10));
}

void tst_SceneDescV2::easingPropertyRoundTrip()
{
    Component scene;
    auto object = std::make_unique<Object>(QByteArrayLiteral("NumberAnimation"));
    object->setId("anim");
    object->setProperty("easing", QVariant::fromValue(bezierCurve()));
    QEasingCurve elastic(QEasingCurve::InElastic);
    elastic.setPeriod(0.5);
    object->setProperty("other", QVariant::fromValue(elastic));
    scene.addCustomObject(std::move(object));

    std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
    QVERIFY(loaded);
    const Object *anim = loaded->customObjects().front();
    const QEasingCurve easing = anim->property("easing")->value().value<QEasingCurve>();
    QCOMPARE(easing.type(), QEasingCurve::BezierSpline);
    QCOMPARE(easing.toCubicSpline(), bezierCurve().toCubicSpline());
    const QEasingCurve other = anim->property("other")->value().value<QEasingCurve>();
    QCOMPARE(other.type(), QEasingCurve::InElastic);
    QCOMPARE(other.period(), 0.5);
}

void tst_SceneDescV2::timelineLiveEvaluation()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    KeyframeGroup *group = nullptr;
    std::unique_ptr<Component> scene = makeTimelineScene(&group);
    Resource *timeline = scene->resources().front();

    // A quaternion group on the same cube, keyed from 1000 on only, so it
    // exercises the stretch before the first key too.
    auto rotation = std::make_unique<KeyframeGroup>();
    rotation->setTargetId("cube");
    rotation->setTargetProperty("rotation");
    const QQuaternion endRotation = QQuaternion::fromAxisAndAngle(0, 1, 0, 90);
    rotation->setKeys({ { 1000.0, QVariant::fromValue(endRotation), {}, false } });
    timeline->addOwned("keyframeGroups", std::move(rotation));

    // The QtQuick.Timeline module is imported on demand.
    QVERIFY(scene->createLiveTree(sceneParent));
    QObject *liveTimeline = timeline->liveObject();
    QVERIFY(liveTimeline);
    QCOMPARE(QByteArray(liveTimeline->metaObject()->className()), QByteArray("QQuickTimeline"));
    QObject *liveGroup = group->liveObject();
    QVERIFY(liveGroup);
    QCOMPARE(liveGroup->parent(), liveTimeline);
    QQmlListReference groups(liveTimeline, "keyframeGroups");
    QCOMPARE(groups.count(), 2);
    QCOMPARE(groups.at(0), liveGroup);
    QObject *liveCube = scene->objectById("cube")->liveObject();
    QCOMPARE(liveGroup->property("target").value<QObject *>(), liveCube);
    QCOMPARE(QQmlListReference(liveGroup, "keyframes").count(), 2);

    // Enabled and complete: frame 0 is applied.
    QVERIFY(liveTimeline->property("enabled").toBool());
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(0, 0, 0)));

    liveTimeline->setProperty("currentFrame", 500.0);
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(50, 0, 0)));
    // Before its only key the rotation eases from the value the cube had when
    // the timeline started, which is the pushed rest value (identity).
    const QQuaternion half = liveCube->property("rotation").value<QQuaternion>();
    QVERIFY(qFuzzyCompare(half, QQuaternion::slerp(QQuaternion(), endRotation, 0.5f)));

    // Disabling hands back the rest values.
    liveTimeline->setProperty("enabled", false);
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(1, 2, 3)));

    // Live changes of what the timeline drives are mirrored into the
    // description as usual when there is no sync policy: the frame, too.
    QCOMPARE(timeline->property("currentFrame")->value().toDouble(), 500.0);
}

void tst_SceneDescV2::liveKeyEditReevaluates()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    KeyframeGroup *group = nullptr;
    std::unique_ptr<Component> scene = makeTimelineScene(&group);
    QVERIFY(scene->createLiveTree(sceneParent));
    QObject *liveTimeline = scene->resources().front()->liveObject();
    QObject *liveCube = scene->objectById("cube")->liveObject();
    liveTimeline->setProperty("currentFrame", 500.0);
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(50, 0, 0)));

    // Editing a key applies at the current frame right away.
    group->upsertKey({ 1000.0, QVariant::fromValue(QVector3D(0, 200, 0)), {}, false });
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(0, 100, 0)));

    // A key in between.
    group->upsertKey({ 500.0, QVariant::fromValue(QVector3D(7, 7, 7)), {}, false });
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(7, 7, 7)));
    QVERIFY(group->removeKeyAt(1));
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(0, 100, 0)));

    // A bezier easing needs Keyframe objects; the values follow the curve.
    const QEasingCurve curve = bezierCurve();
    group->upsertKey({ 1000.0, QVariant::fromValue(QVector3D(0, 200, 0)), curve, false });
    QQmlListReference keys(group->liveObject(), "keyframes");
    QCOMPARE(keys.count(), 2);
    const float eased = 200.0f * float(curve.valueForProgress(0.5));
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(0, eased, 0)));

    // Back to linear: the same binary data as before is loaded again.
    group->upsertKey({ 1000.0, QVariant::fromValue(QVector3D(0, 200, 0)), {}, false });
    QCOMPARE(QQmlListReference(group->liveObject(), "keyframes").count(), 2);
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(0, 100, 0)));

    // A hold keeps the value until just before the next key.
    group->setKeys({ { 0.0, QVariant::fromValue(QVector3D(1, 1, 1)), {}, true },
                     { 1000.0, QVariant::fromValue(QVector3D(9, 9, 9)), {}, false } });
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(1, 1, 1)));
    liveTimeline->setProperty("currentFrame", 1000.0);
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(9, 9, 9)));
}

void tst_SceneDescV2::timelineSyncPolicy()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    std::unique_ptr<Component> scene = makeTimelineScene();
    Resource *timeline = scene->resources().front();
    Object *cube = scene->objectById("cube");
    bool previewing = false;
    scene->setSyncPolicy([&](const Object *object, const QByteArray &name) {
        if (object == timeline && (name == "enabled" || name == "currentFrame"))
            return SyncMode::DescriptionOnly;
        if (previewing && object == cube && (name == "position" || name == "x" || name == "y" || name == "z"))
            return SyncMode::LiveTransient;
        return SyncMode::Full;
    });
    QList<QByteArray> changes;
    scene->setPropertyChangedCallback([&](Object *, const QByteArray &name, const QVariant &) { changes.append(name); });

    QVERIFY(scene->createLiveTree(sceneParent));
    QObject *liveTimeline = timeline->liveObject();
    QObject *liveCube = cube->liveObject();
    // enabled is kept in the description only: the live timeline is off.
    QVERIFY(!liveTimeline->property("enabled").toBool());
    QVERIFY(timeline->property("enabled")->value().toBool());
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(1, 2, 3)));
    // Writing another property of the timeline refreshes its stored aliases
    // from the object; the one kept in the description is not among them.
    timeline->setProperty("endFrame", 2000.0);
    QCOMPARE(liveTimeline->property("endFrame").toDouble(), 2000.0);
    QVERIFY(!liveTimeline->property("enabled").toBool());
    QVERIFY(timeline->property("enabled")->value().toBool());

    // A preview drives the live objects; the description keeps the rest
    // value and nothing is reported.
    previewing = true;
    liveTimeline->setProperty("enabled", true);
    liveTimeline->setProperty("currentFrame", 250.0);
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(25, 0, 0)));
    QCOMPARE(cube->property("position")->value().value<QVector3D>(), QVector3D(1, 2, 3));
    QVERIFY(timeline->property("enabled")->value().toBool());
    QVERIFY(!timeline->property("currentFrame"));
    QVERIFY2(changes.isEmpty(), changes.join(", ").constData());
    // Nor does writing an unrelated property copy the animated live value
    // over the stored rest value.
    cube->setProperty("opacity", 0.5f);
    QCOMPARE(liveCube->property("opacity").toFloat(), 0.5f);
    QCOMPARE(cube->property("position")->value().value<QVector3D>(), QVector3D(1, 2, 3));
    QVERIFY(fuzzyVec(liveCube->property("position").value<QVector3D>(), QVector3D(25, 0, 0)));

    // LiveTransient still writes description changes to the live object.
    cube->setProperty("position", QVariant::fromValue(QVector3D(5, 5, 5)));
    QCOMPARE(liveCube->property("position").value<QVector3D>(), QVector3D(5, 5, 5));
    QVERIFY(cube->pushProperty("position"));
    QVERIFY(!cube->pushProperty("nonexistent"));

    // Other properties of the same object sync fully.
    liveCube->setProperty("visible", false);
    QCOMPARE(changes, QList<QByteArray>{ "visible" });
    QVERIFY(!cube->property("visible")->value().toBool());
}

void tst_SceneDescV2::removeTargetReleasesLiveReference()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    KeyframeGroup *group = nullptr;
    std::unique_ptr<Component> scene = makeTimelineScene(&group);
    // What the timeline animates stays out of the description, which keeps
    // the rest position to hand back.
    scene->setSyncPolicy([](const Object *object, const QByteArray &name) {
        const bool animated = name == "position" || name == "x" || name == "y" || name == "z";
        return object->id() == "cube" && animated ? SyncMode::LiveTransient : SyncMode::Full;
    });
    QVERIFY(scene->createLiveTree(sceneParent));
    QObject *liveTimeline = scene->resources().front()->liveObject();
    QObject *liveGroup = group->liveObject();
    Node *root = scene->roots().front();
    auto *cube = static_cast<Node *>(scene->objectById("cube"));
    QVERIFY(liveGroup->property("target").value<QObject *>());

    // Removing the target nulls the group's live target before the object
    // goes away; the description keeps the reference.
    std::unique_ptr<Node> removed = root->removeChild(cube);
    QVERIFY(removed);
    scene->rebuildIndex();
    QCOMPARE(liveGroup->property("target").value<QObject *>(), nullptr);
    QCOMPARE(group->targetId(), QByteArray("cube"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    liveTimeline->setProperty("currentFrame", 700.0);
    liveTimeline->setProperty("enabled", false);
    liveTimeline->setProperty("enabled", true);

    // Inserting it again points the group at the new instance.
    Node *back = root->addChild(std::move(removed));
    QObject *newCube = back->liveObject();
    QVERIFY(newCube);
    QCOMPARE(liveGroup->property("target").value<QObject *>(), newCube);
    liveTimeline->setProperty("currentFrame", 300.0);
    QVERIFY(fuzzyVec(newCube->property("position").value<QVector3D>(), QVector3D(30, 0, 0)));

    // Removing the whole timeline gives the cube its rest position back.
    std::unique_ptr<Resource> timeline = scene->removeResource(scene->resources().front());
    QVERIFY(timeline);
    QVERIFY(fuzzyVec(newCube->property("position").value<QVector3D>(), QVector3D(1, 2, 3)));
    QCOMPARE(back->property("position")->value().value<QVector3D>(), QVector3D(1, 2, 3));
    QVERIFY(!group->liveObject());
}

void tst_SceneDescV2::ownedObjectsLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    std::unique_ptr<Component> scene = makeTimelineScene();
    Resource *timeline = scene->resources().front();
    QVERIFY(scene->createLiveTree(sceneParent));
    QObject *liveTimeline = timeline->liveObject();
    QObject *liveCube = scene->objectById("cube")->liveObject();
    liveTimeline->setProperty("currentFrame", 500.0);

    // A group added to a live, enabled timeline applies right away.
    auto scalePtr = std::make_unique<KeyframeGroup>();
    scalePtr->setTargetId("cube");
    scalePtr->setTargetProperty("scale");
    scalePtr->setKeys({ { 0.0, QVariant::fromValue(QVector3D(1, 1, 1)), {}, false },
                        { 1000.0, QVariant::fromValue(QVector3D(3, 3, 3)), {}, false } });
    Object *scale = timeline->insertOwned("keyframeGroups", 0, std::move(scalePtr));
    QVERIFY(scale->liveObject());
    QQmlListReference groups(liveTimeline, "keyframeGroups");
    QCOMPARE(groups.count(), 2);
    QCOMPARE(groups.at(0), scale->liveObject());
    QCOMPARE(timeline->indexOfOwned(scale), size_t(0));
    QCOMPARE(timeline->indexOfOwned(timeline), std::numeric_limits<size_t>::max());
    QVERIFY(fuzzyVec(liveCube->property("scale").value<QVector3D>(), QVector3D(2, 2, 2)));

    // Removing it takes it out of the list and gives the scale back.
    std::unique_ptr<Object> taken = timeline->removeOwned(scale);
    QVERIFY(taken);
    QVERIFY(!taken->liveObject());
    QCOMPARE(QQmlListReference(liveTimeline, "keyframeGroups").count(), 1);
    QVERIFY(fuzzyVec(liveCube->property("scale").value<QVector3D>(), QVector3D(1, 1, 1)));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    liveTimeline->setProperty("currentFrame", 600.0);

    // And back again.
    timeline->addOwned("keyframeGroups", std::move(taken));
    QCOMPARE(QQmlListReference(liveTimeline, "keyframeGroups").count(), 2);
    QVERIFY(fuzzyVec(liveCube->property("scale").value<QVector3D>(), QVector3D(2.2f, 2.2f, 2.2f)));
}

// A template: the model a holder's component property makes, as in
// "delegate: Component { Model { materials: [mat] } }".
static std::unique_ptr<Component> makeTemplateScene()
{
    auto scene = std::make_unique<Component>();
    auto root = std::make_unique<Node>(QByteArrayLiteral("Node"));
    root->setId("root");
    scene->addRoot(std::move(root));
    auto mat = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    mat->setId("mat");
    mat->setProperty("baseColor", QColor(Qt::red));
    scene->addResource(std::move(mat));
    auto holder = std::make_unique<Resource>(QByteArrayLiteral("TemplateProbe"));
    holder->setModule("SceneDescV2Test");
    holder->setId("holder");
    Resource *raw = scene->addResource(std::move(holder));
    auto model = std::make_unique<Node>(QByteArrayLiteral("Model"));
    model->setId("tmplModel");
    model->setProperty("source", QUrl(QStringLiteral("#Cube")), Property::IsUrl);
    model->setProperty("materials", QVariant::fromValue(QByteArrayList{ "mat" }), Property::IsObjectRefList);
    raw->setTemplate("delegate", std::move(model));
    scene->rebuildIndex();
    return scene;
}

void tst_SceneDescV2::templates()
{
    std::unique_ptr<Component> scene = makeTemplateScene();
    Object *holder = scene->objectById("holder");
    QVERIFY(holder);
    QCOMPARE(holder->templateNames(), QByteArrayList{ "delegate" });

    // Its nodes are in the document, and know where they are held.
    Object *model = scene->objectById("tmplModel");
    QVERIFY(model);
    QCOMPARE(holder->templateRoot("delegate"), model);
    QByteArray property;
    QCOMPARE(model->templateHolder(&property), holder);
    QCOMPARE(property, QByteArray("delegate"));
    QVERIFY(!holder->templateHolder());
    QVERIFY(collectIds(holder).contains("tmplModel"));

    // Taken out of a document that is not live, its nodes leave the index,
    // and come back with it.
    std::unique_ptr<Node> takenRoot = holder->takeTemplate("delegate");
    QCOMPARE(takenRoot.get(), model);
    QCOMPARE(scene->objectById("tmplModel"), nullptr);
    QCOMPARE(holder->setTemplate("delegate", std::move(takenRoot)), model);
    QCOMPARE(scene->objectById("tmplModel"), model);

    // Saved and read back, and copied.
    std::unique_ptr<Component> read = Component::fromCbor(scene->toCbor());
    QVERIFY(read);
    Object *readHolder = read->objectById("holder");
    QVERIFY(readHolder && readHolder->templateRoot("delegate"));
    QCOMPARE(read->objectById("tmplModel"), readHolder->templateRoot("delegate"));
    QCOMPARE(readHolder->templateRoot("delegate")->property("materials")->value().value<QByteArrayList>(),
             QByteArrayList{ "mat" });
    std::unique_ptr<Object> copy = holder->cloneObject();
    QVERIFY(copy->templateRoot("delegate"));
    QCOMPARE(copy->templateRoot("delegate")->templateHolder(), copy.get());

    // Exported as an inline component, its references in scope.
    const QString qml = toQml(*scene);
    QVERIFY2(qml.contains(QLatin1String("delegate: Component {")), qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1String("materials: [mat]")), qPrintable(qml));
    QVERIFY2(qml.indexOf(QLatin1String("Model {")) > qml.indexOf(QLatin1String("delegate: Component {")), qPrintable(qml));

    // A holder that is itself owned (a shape an emitter declares) has its
    // template indexed and exported too.
    auto shape = std::make_unique<Object>(QByteArrayLiteral("TemplateProbe"));
    shape->setModule("SceneDescV2Test");
    shape->setId("ownedHolder");
    auto inner = std::make_unique<Node>(QByteArrayLiteral("Model"));
    inner->setId("innerModel");
    inner->setProperty("source", QUrl(QStringLiteral("#Sphere")), Property::IsUrl);
    shape->setTemplate("delegate", std::move(inner));
    scene->objectById("mat")->addOwned("probes", std::move(shape));
    scene->rebuildIndex();
    QVERIFY(scene->objectById("innerModel"));
    QCOMPARE(scene->objectById("innerModel")->templateHolder(), scene->objectById("ownedHolder"));
    QVERIFY2(toQml(*scene).contains(QLatin1String("\"#Sphere\"")), qPrintable(toQml(*scene)));

    // So is one on a node inside a template.
    auto nested = std::make_unique<Object>(QByteArrayLiteral("TemplateProbe"));
    nested->setModule("SceneDescV2Test");
    nested->setId("nestedHolder");
    auto nestedInner = std::make_unique<Node>(QByteArrayLiteral("Model"));
    nestedInner->setId("nestedModel");
    nested->setTemplate("delegate", std::move(nestedInner));
    holder->templateRoot("delegate")->addOwned("probes", std::move(nested));
    scene->rebuildIndex();
    QVERIFY(scene->objectById("nestedHolder"));
    QVERIFY(scene->objectById("nestedModel"));
    QCOMPARE(scene->objectById("nestedModel")->templateHolder(), scene->objectById("nestedHolder"));

    // Taken out, it goes from the holder.
    std::unique_ptr<Node> taken = holder->takeTemplate("delegate");
    QVERIFY(taken);
    QVERIFY(!taken->templateHolder());
    QVERIFY(holder->templateNames().isEmpty());
}

void tst_SceneDescV2::templatesLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    qmlRegisterType<TemplateProbe>("SceneDescV2Test", 1, 0, "TemplateProbe");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    std::unique_ptr<Component> scene = makeTemplateScene();
    QVERIFY(scene->createLiveTree(sceneParent));
    Object *holder = scene->objectById("holder");
    auto *probe = qobject_cast<TemplateProbe *>(holder->liveObject());
    QVERIFY(probe);

    // The component makes models from the description, materials resolved.
    QVERIFY(probe->delegate());
    auto *instance = qobject_cast<QQuick3DModel *>(probe->instance.data());
    QVERIFY(instance);
    QCOMPARE(instance->source(), QUrl(QStringLiteral("#Cube")));
    QQmlListReference materials(instance, "materials");
    QCOMPARE(materials.count(), 1);
    QCOMPARE(materials.at(0), scene->objectById("mat")->liveObject());
    // ...and the instance is the holder's to keep, not the document's.
    QVERIFY(!scene->objectByLive(instance));
    QVERIFY(!holder->property("delegate"));

    // The prototype can be edited like any node, outside the scene.
    Object *model = scene->objectById("tmplModel");
    auto *prototype = qobject_cast<QQuick3DModel *>(model->liveObject());
    QVERIFY(prototype);
    QVERIFY(!prototype->parentItem());
    QCOMPARE(prototype->parent(), probe);

    // A change to the description reaches the holder as a new component.
    const int before = probe->changes;
    model->setProperty("scale", QVariant::fromValue(QVector3D(2, 2, 2)));
    QCOMPARE(probe->changes, before + 1);
    instance = qobject_cast<QQuick3DModel *>(probe->instance.data());
    QVERIFY(instance);
    QCOMPARE(instance->scale(), QVector3D(2, 2, 2));

    // So does an edit of the prototype, which is mirrored as usual.
    prototype->setScale(QVector3D(3, 3, 3));
    QCOMPARE(model->property("scale")->value().value<QVector3D>(), QVector3D(3, 3, 3));
    QCOMPARE(probe->changes, before + 2);
    QCOMPARE(qobject_cast<QQuick3DModel *>(probe->instance.data())->scale(), QVector3D(3, 3, 3));

    // Taking the template out leaves the holder without a component.
    std::unique_ptr<Node> taken = holder->takeTemplate("delegate");
    QVERIFY(!probe->delegate());
    QVERIFY(!taken->liveObject());

    // Taken out, its ids lead nowhere; the caller may drop it.
    QCOMPARE(scene->objectById("tmplModel"), nullptr);

    // And a template set on a live holder is made at once.
    holder->setTemplate("delegate", std::move(taken));
    QVERIFY(probe->delegate());
    QVERIFY(qobject_cast<QQuick3DModel *>(probe->instance.data()));
    QCOMPARE(scene->objectById("tmplModel"), holder->templateRoot("delegate"));

    // Replaced by a tree with other ids, the old ids go with the old tree.
    auto other = std::make_unique<Node>(QByteArrayLiteral("Model"));
    other->setId("otherModel");
    holder->setTemplate("delegate", std::move(other));
    QCOMPARE(scene->objectById("tmplModel"), nullptr);
    QCOMPARE(scene->objectById("otherModel"), holder->templateRoot("delegate"));
    holder->setTemplate("delegate", nullptr);
    QCOMPARE(scene->objectById("otherModel"), nullptr);
}

// Only a holder that makes its instances through QQmlComponent::create()
// takes a template; Loader3D and Repeater3D go through an incubator.
void tst_SceneDescV2::templateHolders()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    for (const auto &[type, property] : { std::pair { "Loader3D", "sourceComponent" },
                                          std::pair { "Repeater3D", "delegate" } }) {
        Node holder(type);
        QVERIFY(holder.metaObject());
        QVERIFY(!holder.templateProperties().contains(property));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(".*cannot hold a template.*")));
        QCOMPARE(holder.setTemplate(property, std::make_unique<Node>(QByteArrayLiteral("Model"))), nullptr);
        QVERIFY(holder.templateNames().isEmpty());
    }

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick3D.Particles3D; ModelParticle3D { }", QUrl());
    std::unique_ptr<QObject> particle(component.create());
    if (!particle)
        QSKIP("QtQuick3D.Particles3D is not available");
    Node particleHolder(QByteArrayLiteral("ModelParticle3D"));
    particleHolder.setModule("QtQuick3D.Particles3D");
    QVERIFY(particleHolder.templateProperties().contains("delegate"));
}

// References between the nodes of a template go to the instance's own nodes,
// not to the prototype's (a skinned model to its own skeleton).
void tst_SceneDescV2::templateInstanceReferences()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    qmlRegisterType<TemplateProbe>("SceneDescV2Test", 1, 0, "TemplateProbe");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    std::unique_ptr<Component> scene = makeTemplateScene();
    Object *holder = scene->objectById("holder");
    auto group = std::make_unique<Node>(QByteArrayLiteral("Node"));
    group->setId("group");
    auto part = std::make_unique<Node>(QByteArrayLiteral("Node"));
    part->setId("part");
    group->addChild(std::move(part));
    group->setProperty("target", QByteArray("part"), Property::IsObjectRef | Property::IsDeclared);
    group->setProperty("material", QByteArray("mat"), Property::IsObjectRef | Property::IsDeclared);
    holder->setTemplate("delegate", std::move(group));
    scene->rebuildIndex();
    QVERIFY(scene->createLiveTree(sceneParent));

    auto *probe = qobject_cast<TemplateProbe *>(holder->liveObject());
    QVERIFY(probe && probe->instance);
    auto *instance = qobject_cast<QQuick3DNode *>(probe->instance.data());
    QVERIFY(instance);
    QObject *target = instance->property("target").value<QObject *>();
    QVERIFY(target);
    QCOMPARE(target, instance->childItems().value(0));
    QVERIFY(target != scene->objectById("part")->liveObject());
    // Outside the template, the document's objects.
    QCOMPARE(instance->property("material").value<QObject *>(), scene->objectById("mat")->liveObject());
}

// A plain list of objects (not a QML list property) holds references like
// one: written to the live object, and mirrored back from it, by id.
void tst_SceneDescV2::objectSequences()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    qmlRegisterType<NodeListProbe>("SceneDescV2Test", 1, 0, "NodeListProbe");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    for (const QByteArray &id : { QByteArrayLiteral("a"), QByteArrayLiteral("b") }) {
        auto child = std::make_unique<Node>(QByteArrayLiteral("Node"));
        child->setId(id);
        root->addChild(std::move(child));
    }
    auto probePtr = std::make_unique<Node>(QByteArrayLiteral("NodeListProbe"));
    probePtr->setId("probe");
    probePtr->setModule("SceneDescV2Test");
    probePtr->setProperty("nodes", QVariant::fromValue(QByteArrayList { "a", "b" }), Property::IsObjectRefList);
    Node *probeNode = root->addChild(std::move(probePtr));
    scene.rebuildIndex();
    QVERIFY(scene.createLiveTree(sceneParent));

    auto *probe = qobject_cast<NodeListProbe *>(probeNode->liveObject());
    auto *a = qobject_cast<QQuick3DNode *>(scene.objectById("a")->liveObject());
    auto *b = qobject_cast<QQuick3DNode *>(scene.objectById("b")->liveObject());
    QVERIFY(probe && a && b);
    QCOMPARE(probe->nodes(), (QList<QQuick3DNode *> { a, b }));

    probe->setNodes({ b });
    const Property *nodes = probeNode->property("nodes");
    QVERIFY(nodes);
    QVERIFY(nodes->flags().testFlag(Property::IsObjectRefList));
    QCOMPARE(nodes->value().value<QByteArrayList>(), QByteArrayList { "b" });

    probeNode->setProperty("nodes", QVariant::fromValue(QByteArrayList { "a" }), Property::IsObjectRefList);
    QCOMPARE(probe->nodes(), QList<QQuick3DNode *> { a });
}

// An owned object in an object property is an inline object, as in
// "instancing: InstanceList { }": its owner is its QObject parent, and it is
// the property's value, live and in QML.
void tst_SceneDescV2::inlineObjects()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("model");
    modelPtr->setProperty("source", QUrl(QStringLiteral("#Cube")), Property::IsUrl);
    // A reference stored before gives way to the inline object.
    modelPtr->setProperty("instancing", QByteArray("elsewhere"), Property::IsObjectRef);
    Node *model = root->addChild(std::move(modelPtr));
    auto list = std::make_unique<Object>(QByteArrayLiteral("InstanceList"));
    list->setId("instances");
    model->addOwned("instancing", std::move(list));
    QVERIFY(!model->property("instancing"));
    scene.rebuildIndex();

    QVERIFY(scene.createLiveTree(sceneParent));
    QObject *liveModel = model->liveObject();
    QObject *liveList = scene.objectById("instances")->liveObject();
    QVERIFY(liveList);
    QCOMPARE(liveList->parent(), liveModel);
    QCOMPARE(liveModel->property("instancing").value<QObject *>(), liveList);
    // Not mirrored back as a reference.
    QVERIFY(!model->property("instancing"));

    const QString qml = toQml(scene);
    QVERIFY2(qml.contains(QLatin1String("instancing: InstanceList {")), qPrintable(qml));

    // Saved and read back, it is still inline.
    std::unique_ptr<Component> read = Component::fromCbor(scene.toCbor());
    QCOMPARE(read->objectById("model")->ownedObjects("instancing").size(), size_t(1));

    // Taken out, the property is cleared.
    std::unique_ptr<Object> taken = model->removeOwned(scene.objectById("instances"));
    QVERIFY(taken);
    QVERIFY(!liveModel->property("instancing").value<QObject *>());
    // And put back.
    model->addOwned("instancing", std::move(taken));
    QVERIFY(liveModel->property("instancing").value<QObject *>());
}

// A ProceduralMesh is the mesh as data: lists of vectors and indexes, and
// subsets that are plain QObjects held in a list property. The lists arrive
// from QML as JavaScript arrays, the subsets are owned objects, and all of it
// has to survive saving, the live tree and QML export.
void tst_SceneDescV2::proceduralMeshLists()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick3D.Helpers; ProceduralMesh { }", QUrl());
        std::unique_ptr<QObject> mesh(component.create());
        if (!mesh)
            QSKIP("QtQuick3D.Helpers is not importable in this environment");
    }
    QTest::failOnWarning(QRegularExpression(QStringLiteral(".*written as a string literal.*")));

    const QList<QVector3D> positions = { QVector3D(-50, -50, 0), QVector3D(50, -50, 0), QVector3D(0, 50, 0),
                                         QVector3D(0, -50, 50) };
    const QList<unsigned int> indexes = { 0, 1, 2, 0, 1, 3 };

    Component scene;
    auto meshPtr = std::make_unique<Resource>(QByteArrayLiteral("ProceduralMesh"));
    meshPtr->setId("mesh");
    meshPtr->setModule("QtQuick3D.Helpers");
    // As a JavaScript array reaches C++: a QVariantList, of doubles for the
    // indexes. Stored as the properties' own list types.
    QVariantList jsPositions;
    for (const QVector3D &v : positions)
        jsPositions.append(QVariant::fromValue(v));
    QVariantList jsIndexes;
    for (unsigned int i : indexes)
        jsIndexes.append(double(i));
    meshPtr->setProperty("positions", jsPositions);
    meshPtr->setProperty("indexes", jsIndexes);
    QCOMPARE(meshPtr->property("positions")->value().metaType(), QMetaType::fromType<QList<QVector3D>>());
    QCOMPARE(meshPtr->property("positions")->value().value<QList<QVector3D>>(), positions);
    QCOMPARE(meshPtr->property("indexes")->value().metaType(), QMetaType::fromType<QList<unsigned int>>());
    QCOMPARE(meshPtr->property("indexes")->value().value<QList<unsigned int>>(), indexes);
    // A list the type does not declare is left alone.
    {
        Resource other(QByteArrayLiteral("ProceduralMesh"));
        other.setModule("QtQuick3D.Helpers");
        other.setProperty("undeclared", jsIndexes);
        QCOMPARE(other.property("undeclared")->value().metaType(), QMetaType::fromType<QVariantList>());
    }

    for (unsigned int first : { 0u, 3u }) {
        auto subset = std::make_unique<Object>(QByteArrayLiteral("ProceduralMeshSubset"));
        subset->setModule("QtQuick3D.Helpers");
        subset->setProperty("offset", first);
        subset->setProperty("count", 3u);
        meshPtr->addOwned("subsets", std::move(subset));
    }
    Resource *mesh = scene.addResource(std::move(meshPtr));

    auto modelPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    modelPtr->setId("model");
    modelPtr->setProperty("geometry", QByteArray("mesh"), Property::IsObjectRef);
    scene.addRoot(std::move(modelPtr));
    scene.rebuildIndex();

    // Saved and read back with the types intact, subsets included.
    {
        std::unique_ptr<Component> loaded = Component::fromCbor(scene.toCbor());
        QVERIFY(loaded);
        Object *loadedMesh = loaded->objectById("mesh");
        QVERIFY(loadedMesh);
        QCOMPARE(loadedMesh->property("positions")->value().value<QList<QVector3D>>(), positions);
        QCOMPARE(loadedMesh->property("indexes")->value().value<QList<unsigned int>>(), indexes);
        const Object::OwnedList &subsets = loadedMesh->ownedObjects("subsets");
        QCOMPARE(subsets.size(), size_t(2));
        QCOMPARE(subsets[1]->property("offset")->value().toUInt(), 3u);
    }

    // Live: the lists reach the mesh as data, and the subsets its list.
    {
        QQmlEngine engine;
        QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
        auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
        QVERIFY(sceneParent);
        QVERIFY(scene.createLiveTree(sceneParent));
        QObject *liveMesh = mesh->liveObject();
        QVERIFY(liveMesh);
        QCOMPARE(liveMesh->property("positions").value<QList<QVector3D>>(), positions);
        QCOMPARE(liveMesh->property("indexes").value<QList<unsigned int>>(), indexes);
        QQmlListReference liveSubsets(liveMesh, "subsets");
        QCOMPARE(liveSubsets.count(), 2);
        QCOMPARE(liveSubsets.at(1)->property("offset").toUInt(), 3u);
        QCOMPARE(scene.objectById("model")->liveObject()->property("geometry").value<QObject *>(), liveMesh);

        // An array written to the live mesh from QML is mirrored back typed.
        const QList<QVector3D> moved = { QVector3D(1, 2, 3) };
        liveMesh->setProperty("positions", QVariant::fromValue(moved));
        QCOMPARE(mesh->property("positions")->value().value<QList<QVector3D>>(), moved);
        mesh->setProperty("positions", jsPositions);
        QCOMPARE(liveMesh->property("positions").value<QList<QVector3D>>(), positions);
        mesh->detach();
        scene.objectById("model")->detach();
    }

    // Exported as arrays of the elements' own forms, and the document loads.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + QLatin1Char('/'));
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    const QString qml = toQml(scene, options);
    QVERIFY2(qml.contains(QLatin1StringView("positions: [Qt.vector3d(-50, -50, 0), Qt.vector3d(50, -50, 0), ")), qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1StringView("indexes: [0, 1, 2, 0, 1, 3]")), qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1StringView("import QtQuick3D.Helpers")), qPrintable(qml));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), baseUrl.resolved(QUrl(QStringLiteral("scene.qml"))));
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QObject *exportedMesh = root->property("geometry").value<QObject *>();
    QVERIFY(exportedMesh);
    QCOMPARE(exportedMesh->property("positions").value<QList<QVector3D>>(), positions);
    QCOMPARE(exportedMesh->property("indexes").value<QList<unsigned int>>(), indexes);
    QQmlListReference exportedSubsets(exportedMesh, "subsets");
    QCOMPARE(exportedSubsets.count(), 2);
    QCOMPARE(exportedSubsets.at(1)->property("offset").toUInt(), 3u);
    QCOMPARE(exportedSubsets.at(1)->property("count").toUInt(), 3u);
}

void tst_SceneDescV2::timelineAnimationRuns()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    std::unique_ptr<Component> scene = makeTimelineScene();
    Resource *timeline = scene->resources().front();
    auto clipPtr = std::make_unique<Object>(QByteArrayLiteral("TimelineAnimation"));
    clipPtr->setId("clip");
    clipPtr->setModule("QtQuick.Timeline");
    clipPtr->setProperty("from", 0.0);
    clipPtr->setProperty("to", 1000.0);
    clipPtr->setProperty("duration", 1000);
    clipPtr->setProperty("loops", -2);
    clipPtr->setProperty("running", true);
    Object *clip = timeline->addOwned("animations", std::move(clipPtr));
    scene->rebuildIndex();

    QVERIFY(scene->createLiveTree(sceneParent));
    QObject *liveClip = clip->liveObject();
    QVERIFY(liveClip);
    QCOMPARE(liveClip->parent(), timeline->liveObject());
    QCOMPARE(QQmlListReference(timeline->liveObject(), "animations").count(), 1);
    // Appending made the timeline the animation's target; that is not an edit.
    QVERIFY(!clip->property("target"));
    QTRY_VERIFY(timeline->liveObject()->property("currentFrame").toDouble() > 0.0);
    QVERIFY(liveClip->property("running").toBool());
}

void tst_SceneDescV2::reloadImportRepushesReferences()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl thingUrl = writeQmlComponent(dir, QStringLiteral("Thing.qml"), kThingQml);
    QVERIFY(!thingUrl.isEmpty());

    QQmlEngine engine;
    QScopedPointer<QObject> parentHolder(makeEngineSceneParent(&engine));
    auto *sceneParent = qobject_cast<QQuick3DObject *>(parentHolder.data());
    QVERIFY(sceneParent);

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    Node *root = scene.addRoot(std::move(rootPtr));
    auto importerPtr = std::make_unique<QmlImporter>(thingUrl);
    importerPtr->setId("thing");
    Node *importer = root->addChild(std::move(importerPtr));

    auto timelinePtr = std::make_unique<Resource>(QByteArrayLiteral("Timeline"));
    timelinePtr->setId("tl");
    timelinePtr->setModule("QtQuick.Timeline");
    timelinePtr->setProperty("endFrame", 100.0);
    Resource *timeline = scene.addResource(std::move(timelinePtr));
    auto group = std::make_unique<KeyframeGroup>();
    group->setTargetId("thing");
    group->setTargetProperty("opacity");
    group->setKeys({ { 0.0, 0.0, {}, false }, { 100.0, 1.0, {}, false } });
    Object *groupRaw = timeline->addOwned("keyframeGroups", std::move(group));

    int instantiated = 0;
    scene.setImportInstantiatedCallback([&](Object *object, QObject *live) {
        QCOMPARE(object, importer);
        QVERIFY(live);
        ++instantiated;
    });

    QVERIFY(scene.createLiveTree(sceneParent));
    QCOMPARE(instantiated, 1);
    QCOMPARE(groupRaw->liveObject()->property("target").value<QObject *>(), importer->liveObject());

    QVERIFY(importer->reloadImport());
    QCOMPARE(instantiated, 2);
    QCOMPARE(groupRaw->liveObject()->property("target").value<QObject *>(), importer->liveObject());
}

// An asset as an importer describes it: a model below the root, a camera
// and a timeline.
static std::unique_ptr<Component> makeAssetScene()
{
    std::unique_ptr<Component> scene = makeTimelineScene();
    Node *root = scene->roots().front();
    auto material = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
    material->setId("material");
    material->setProperty("metalness", 0.0); // the default
    material->setProperty("baseColor", QColor::fromRgbF(0.25f, 0.5f, 0.75f, 1.0f));
    scene->addResource(std::move(material));
    auto model = std::make_unique<Node>(QByteArrayLiteral("Model"));
    model->setId("quad");
    model->setProperty("position", QVariant::fromValue(QVector3D(2.5f, 0, 0)));
    model->setProperty("rotation", QVariant::fromValue(QQuaternion::fromEulerAngles(0, 90, 0)));
    model->setProperty("source", QUrl(QStringLiteral("#Rectangle")), Property::IsUrl);
    model->setProperty("materials", QVariant::fromValue(QByteArrayList { "material" }), Property::IsObjectRefList);
    root->addChild(std::move(model));
    auto camera = std::make_unique<Node>(QByteArrayLiteral("PerspectiveCamera"));
    camera->setId("camera");
    root->addChild(std::move(camera));
    scene->rebuildIndex();
    return scene;
}

void tst_SceneDescV2::qmlExportAssetOptions_data()
{
    QTest::addColumn<QString>("option");
    QTest::addColumn<QStringList>("present");
    QTest::addColumn<QStringList>("absent");
    QTest::newRow("defaults") << QString()
                              << QStringList { "position: Qt.vector3d(2.5, 0, 0)", "layers: root.layers",
                                               "framesPerSecond: 30", "enabled: true",
                                               "baseColor: Qt.rgba(" }
                              << QStringList { "metalness:", "timelineMap" };
    QTest::newRow("expandValueComponents")
            << QStringLiteral("expandValueComponents") << QStringList { "position.x: 2.5", "rotation.x:" }
            << QStringList { "Qt.vector3d(2.5" };
    QTest::newRow("designStudioWorkarounds")
            << QStringLiteral("designStudioWorkarounds")
            << QStringList { "position.x: 2.5", "rotation: Qt.quaternion(" } << QStringList { "rotation.x:" };
    QTest::newRow("manualAnimations")
            << QStringLiteral("manualAnimations")
            << QStringList { "property var timelineMap: ({ \"tl\": tl })", "property var timelineList: [tl]" }
            << QStringList {};
}

// A failed export leaves the previous file as it was rather than truncated.
void tst_SceneDescV2::qmlExportAssetKeepsFileOnFailure()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("My_quad.qml"));
    {
        QFile previous(path);
        QVERIFY(previous.open(QIODevice::WriteOnly));
        previous.write("// previous export\n");
    }

    Component empty;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Nothing to export.*")));
    const QString error = writeAssetQml(empty, QStringLiteral("/assets/my quad.gltf"), QDir(dir.path()), {});
    QVERIFY(!error.isEmpty());
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("// previous export\n"));
}

// A default font has a percentage spacing of 0, meaning none; nothing to warn
// about.
void tst_SceneDescV2::qmlExportDefaultFont()
{
    Component scene;
    auto nodePtr = std::make_unique<Node>(QByteArrayLiteral("Text3D"));
    nodePtr->setProperty("font", QFont(QStringLiteral("Arial")));
    scene.addRoot(std::move(nodePtr));
    QTest::failOnWarning(QRegularExpression(QStringLiteral("letter spacing")));
    const QString qml = toQml(scene);
    QVERIFY2(qml.contains(u"Arial"), qPrintable(qml));
}

// The importer options that shape the component balsam writes for an asset.
void tst_SceneDescV2::qmlExportAssetOptions()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");
    QFETCH(QString, option);
    QFETCH(QStringList, present);
    QFETCH(QStringList, absent);

    QJsonObject options;
    if (!option.isEmpty())
        options.insert(option, QJsonObject { { QStringLiteral("value"), true } });
    std::unique_ptr<Component> scene = makeAssetScene();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QStringList generated;
    const QString error = writeAssetQml(*scene, QStringLiteral("/assets/my quad.gltf"), QDir(dir.path()),
                                        QJsonObject { { QStringLiteral("options"), options } }, &generated);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(generated, QStringList { dir.filePath(QStringLiteral("My_quad.qml")) });
    QFile file(generated.first());
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString qml = QString::fromUtf8(file.readAll());
    for (const QString &text : std::as_const(present))
        QVERIFY2(qml.contains(text), qPrintable(text + u'\n' + qml));
    for (const QString &text : std::as_const(absent))
        QVERIFY2(!qml.contains(text), qPrintable(text + u'\n' + qml));
    // A camera's layers are the ones it renders.
    QCOMPARE(qml.count(QLatin1StringView("layers: root.layers")), 2);

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick3D\nimport \".\" as Asset\nView3D { Asset.My_quad { } }",
                      QUrl::fromLocalFile(dir.filePath(QStringLiteral("view.qml"))));
    std::unique_ptr<QObject> view(component.create());
    QVERIFY2(view, qPrintable(component.errorString() + u'\n' + qml));
    QObject *model = view->findChild<QObject *>(QStringLiteral("quad"), Qt::FindChildrenRecursively);
    if (!model) {
        for (QObject *object : view->findChildren<QObject *>()) {
            if (QByteArrayView(object->metaObject()->className()) == "QQuick3DModel")
                model = object;
        }
    }
    QVERIFY(model);
    QCOMPARE(model->property("position").value<QVector3D>(), QVector3D(2.5f, 0, 0));
}

// Without an id on the root there is nothing to bind the layers to.
void tst_SceneDescV2::qmlExportLayersWithoutRootId()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    std::unique_ptr<Component> scene = makeAssetScene();
    scene->roots().front()->setId(QByteArray());
    scene->rebuildIndex();
    QmlExportOptions options;
    options.bindLayersToRoot = true;
    const QString qml = toQml(*scene, options);
    QVERIFY2(!qml.contains(QLatin1StringView("layers:")), qPrintable(qml));
}

// A font is written as Qt.font() with only what differs from a plain font,
// and loads back as the same font.
void tst_SceneDescV2::qmlExportFont()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    Component scene;
    auto rootPtr = std::make_unique<Node>(QByteArrayLiteral("Node"));
    rootPtr->setId("root");
    QFont font(QStringLiteral("Helvetica"), 12);
    font.setBold(true);
    font.setItalic(true);
    rootPtr->setProperty("label", font, Property::IsDeclared);
    scene.addRoot(std::move(rootPtr));

    QmlExportOptions options;
    options.writeHeaderComment = false;
    const QString qml = toQml(scene, options);
    QVERIFY2(qml.contains(QLatin1StringView(
                     "property font label: Qt.font({ family: \"Helvetica\", pointSize: 12, weight: 700, italic: true })")),
             qPrintable(qml));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), QUrl());
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    const QFont loaded = object->property("label").value<QFont>();
    QCOMPARE(loaded.family(), QStringLiteral("Helvetica"));
    QCOMPARE(loaded.pointSize(), 12);
    QVERIFY(loaded.bold());
    QVERIFY(loaded.italic());

    // The rest of what Qt.font() takes comes back too.
    QFont detailed(QStringLiteral("Helvetica"), 12);
    detailed.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
    detailed.setHintingPreference(QFont::PreferNoHinting);
    detailed.setStyleStrategy(QFont::StyleStrategy(QFont::PreferNoShaping | QFont::ContextFontMerging));
    const QFont::Tag liga("liga");
    const QFont::Tag wght("wght");
    detailed.setFeature(liga, 0);
    detailed.setVariableAxis(wght, 650);
    scene.roots().front()->setProperty("detailed", detailed, Property::IsDeclared);
    // A percentage cannot be written: Qt.font() would take it as pixels.
    QFont percentage(QStringLiteral("Helvetica"), 12);
    percentage.setLetterSpacing(QFont::PercentageSpacing, 120);
    scene.roots().front()->setProperty("percentage", percentage, Property::IsDeclared);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("percentage letter spacing of 120")));
    const QString detailedQml = toQml(scene, options);
    QVERIFY2(!detailedQml.contains(QLatin1StringView("letterSpacing: 120")), qPrintable(detailedQml));

    QQmlComponent detailedComponent(&engine);
    detailedComponent.setData(detailedQml.toUtf8(), QUrl());
    QScopedPointer<QObject> detailedObject(detailedComponent.create());
    QVERIFY2(detailedObject, qPrintable(detailedComponent.errorString()));
    const QFont detailedLoaded = detailedObject->property("detailed").value<QFont>();
    QCOMPARE(detailedLoaded.letterSpacingType(), QFont::AbsoluteSpacing);
    QCOMPARE(detailedLoaded.letterSpacing(), 1.5);
    QCOMPARE(detailedLoaded.hintingPreference(), QFont::PreferNoHinting);
    QVERIFY(detailedLoaded.styleStrategy() & QFont::PreferNoShaping);
    QVERIFY(detailedLoaded.styleStrategy() & QFont::ContextFontMerging);
    QCOMPARE(detailedLoaded.featureValue(liga), 0u);
    QVERIFY(detailedLoaded.isFeatureSet(liga));
    QCOMPARE(detailedLoaded.variableAxisValue(wght), 650.0f);
    QCOMPARE(detailedObject->property("percentage").value<QFont>().letterSpacing(), 0.0);
}

// Variants recorded in metadata select a model's materials.
void tst_SceneDescV2::qmlExportMaterialVariants()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    std::unique_ptr<Component> scene = makeAssetScene();
    for (const char *id : { "red", "blue" }) {
        auto material = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
        material->setId(id);
        material->setProperty("baseColor", QColor(QString::fromLatin1(id)));
        scene->addResource(std::move(material));
    }
    Node *root = scene->roots().front();
    root->setMetadata({ { QStringLiteral("materialVariants"), QStringList { "Red", "Blue" } } });
    auto *quad = static_cast<Node *>(scene->objectById("quad"));
    quad->setMetadata({ { QStringLiteral("variantMaterials"),
                          QVariantMap { { QStringLiteral("Red"), QStringList { "red" } },
                                        { QStringLiteral("Blue"), QStringList { "blue" } } } } });
    scene->rebuildIndex();

    QmlExportOptions options;
    options.writeHeaderComment = false;
    const QString qml = toQml(*scene, options);
    QVERIFY2(qml.contains(QLatin1StringView("readonly property list<string> materialVariants: [\"Red\", \"Blue\"]")),
             qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1StringView("property string materialVariant: \"\"")), qPrintable(qml));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), QUrl());
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString() + u'\n' + qml));
    QObject *model = nullptr;
    for (QObject *child : object->findChildren<QObject *>()) {
        if (QByteArrayView(child->metaObject()->className()) == "QQuick3DModel")
            model = child;
    }
    QVERIFY(model);
    const auto baseColor = [model]() {
        QQmlListReference materials(model, "materials");
        return materials.count() == 1 ? materials.at(0)->property("baseColor").value<QColor>() : QColor();
    };
    QCOMPARE(baseColor(), QColor::fromRgbF(0.25f, 0.5f, 0.75f, 1.0f));
    object->setProperty("materialVariant", QStringLiteral("Blue"));
    QCOMPARE(baseColor(), QColor(Qt::blue));
    object->setProperty("materialVariant", QStringLiteral("Red"));
    QCOMPARE(baseColor(), QColor(Qt::red));
}

// An edit list that replaces a material updates the variants naming it, so
// they keep one material per subset.
void tst_SceneDescV2::editReplacesVariantMaterials()
{
    std::unique_ptr<Component> scene = makeAssetScene();
    for (const char *id : { "red", "blue" }) {
        auto material = std::make_unique<Resource>(QByteArrayLiteral("PrincipledMaterial"));
        material->setId(id);
        material->setObjectName(QByteArray(id).toUpper());
        scene->addResource(std::move(material));
    }
    auto *quad = static_cast<Node *>(scene->objectById("quad"));
    quad->setProperty("materials", QVariant::fromValue(QByteArrayList { "red" }), Property::IsObjectRefList);
    quad->setMetadata({ { QStringLiteral("variantMaterials"),
                          QVariantMap { { QStringLiteral("Red"), QStringList { "red" } },
                                        { QStringLiteral("Blue"), QStringList { "blue" } } } } });
    scene->rebuildIndex();

    const QJsonObject changes { { QStringLiteral("editList"),
                                  QJsonArray { QJsonObject { { QStringLiteral("command"), QStringLiteral("add") },
                                                             { QStringLiteral("type"), QStringLiteral("Material") },
                                                             { QStringLiteral("name"), QStringLiteral("RED") } } } } };
    applyEdit(*scene, changes, QString());

    const QByteArrayList materials = quad->property("materials")->value().value<QByteArrayList>();
    QCOMPARE(materials.size(), 1);
    QVERIFY(materials.first() != "red");
    QVERIFY(scene->objectById(materials.first()));
    const QVariantMap variants = quad->metadata().value(QStringLiteral("variantMaterials")).toMap();
    QCOMPARE(variants.value(QStringLiteral("Red")).toStringList(), QStringList { QString::fromUtf8(materials.first()) });
    QCOMPARE(variants.value(QStringLiteral("Blue")).toStringList(), QStringList { QStringLiteral("blue") });
}

void tst_SceneDescV2::qmlExportTimeline()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    KeyframeGroup *group = nullptr;
    std::unique_ptr<Component> scene = makeTimelineScene(&group);
    Resource *timeline = scene->resources().front();
    group->upsertKey({ 1000.0, QVariant::fromValue(QVector3D(100, 0, 0)), QEasingCurve(QEasingCurve::InOutQuad), false });
    auto rotation = std::make_unique<KeyframeGroup>();
    rotation->setTargetId("cube");
    rotation->setTargetProperty("eulerRotation.y");
    rotation->setKeys({ { 0.0, 0.0, {}, true }, { 1000.0, 90.0, bezierCurve(), false } });
    timeline->addOwned("keyframeGroups", std::move(rotation));
    auto clip = std::make_unique<Object>(QByteArrayLiteral("TimelineAnimation"));
    clip->setModule("QtQuick.Timeline");
    clip->setId("clip");
    clip->setProperty("from", 0.0);
    clip->setProperty("to", 1000.0);
    clip->setProperty("duration", 1000);
    clip->setProperty("loops", -2);
    clip->setProperty("running", false);
    // Mirrored from a live object; not written.
    clip->setProperty("target", QByteArray("tl"), Property::IsObjectRef);
    timeline->addOwned("animations", std::move(clip));
    // A name also held as a property (as a snapshot of a live object may) is
    // written once.
    timeline->setProperty("objectName", QString::fromUtf8(timeline->objectName()));
    scene->rebuildIndex();

    // Resolving element names and enums needs the types registered.
    {
        QQmlEngine engine;
        QQmlComponent importer(&engine);
        importer.setData("import QtQuick.Timeline\nTimeline {}\n", QUrl());
        std::unique_ptr<QObject> instance(importer.create());
        QVERIFY2(instance, qPrintable(importer.errorString()));
    }

    const QString qml = toQml(*scene);
    QVERIFY(qml.contains(QLatin1StringView("import QtQuick.Timeline")));
    QVERIFY(qml.contains(QLatin1StringView("Timeline {")));
    QVERIFY(qml.contains(QLatin1StringView("KeyframeGroup {")));
    QVERIFY(qml.contains(QLatin1StringView("target: cube")));
    QVERIFY(qml.contains(QLatin1StringView("Keyframe { frame: 0; value: Qt.vector3d(0, 0, 0) }")));
    QVERIFY(qml.contains(QLatin1StringView(
            "Keyframe { frame: 1000; value: Qt.vector3d(100, 0, 0); easing.type: Easing.InOutQuad }")));
    QVERIFY(qml.contains(QLatin1StringView("easing.bezierCurve: [")));
    QVERIFY(qml.contains(QLatin1StringView("animations: [")));
    QVERIFY(qml.contains(QLatin1StringView("loops: Animation.Infinite")));
    QVERIFY2(!qml.contains(QLatin1StringView("target: tl")), qPrintable(qml));
    QCOMPARE(qml.count(QLatin1StringView("objectName: \"tl\"")), 1);

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), QUrl());
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString() + qml));
    QObject *liveTimeline = root->findChild<QObject *>(QStringLiteral("tl"));
    QVERIFY(liveTimeline);
    QObject *cube = root->findChild<QObject *>(QStringLiteral("cube"));
    QVERIFY(cube);
    QCOMPARE(QQmlListReference(liveTimeline, "keyframeGroups").count(), 2);
    QCOMPARE(QQmlListReference(liveTimeline, "animations").count(), 1);
    liveTimeline->setProperty("currentFrame", 500.0);
    const float expected = 100.0f * float(QEasingCurve(QEasingCurve::InOutQuad).valueForProgress(0.5));
    QVERIFY(fuzzyVec(cube->property("position").value<QVector3D>(), QVector3D(expected, 0, 0)));
    // Held at 0 until just before 1000.
    QCOMPARE(cube->property("eulerRotation").value<QVector3D>().y(), 0.0f);
}

void tst_SceneDescV2::qmlExportKeyframeFiles()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + QLatin1Char('/'));

    std::unique_ptr<Component> scene = makeTimelineScene();
    QStringList written;
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    options.keyframeFileThreshold = 1;
    options.writtenFiles = &written;
    const QString qml = toQml(*scene, options);
    QCOMPARE(written.size(), 1);
    QVERIFY(QFileInfo::exists(written.front()));
    QVERIFY2(qml.contains(QLatin1StringView("keyframeSource: \"animations/tl_0_position.qad\"")), qPrintable(qml));
    QVERIFY(!qml.contains(QLatin1StringView("Keyframe {")));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), baseUrl.resolved(QUrl(QStringLiteral("scene.qml"))));
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QObject *liveTimeline = root->findChild<QObject *>(QStringLiteral("tl"));
    QObject *cube = root->findChild<QObject *>(QStringLiteral("cube"));
    QVERIFY(liveTimeline && cube);
    liveTimeline->setProperty("currentFrame", 250.0);
    QVERIFY(fuzzyVec(cube->property("position").value<QVector3D>(), QVector3D(25, 0, 0)));
}

void tst_SceneDescV2::blendTreeRoundTripAndExport()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    std::unique_ptr<Component> scene = makeTimelineScene();
    auto addResource = [&](const QByteArray &type, const QByteArray &module, const QByteArray &id) {
        auto resource = std::make_unique<Resource>(type);
        resource->setId(id);
        resource->setObjectName(id);
        resource->setModule(module);
        return scene->addResource(std::move(resource));
    };
    Resource *clipA = addResource("TimelineAnimation", "QtQuick.Timeline", "clipA");
    clipA->setProperty("from", 0.0);
    clipA->setProperty("to", 500.0);
    clipA->setProperty("duration", 500);
    Resource *clipB = addResource("TimelineAnimation", "QtQuick.Timeline", "clipB");
    clipB->setProperty("from", 500.0);
    clipB->setProperty("to", 1000.0);
    clipB->setProperty("duration", 500);
    Resource *nodeA = addResource("TimelineAnimationNode", "QtQuick.Timeline.BlendTrees", "nodeA");
    nodeA->setProperty("timeline", QByteArray("tl"), Property::IsObjectRef);
    nodeA->setProperty("animation", QByteArray("clipA"), Property::IsObjectRef);
    Resource *nodeB = addResource("TimelineAnimationNode", "QtQuick.Timeline.BlendTrees", "nodeB");
    nodeB->setProperty("timeline", QByteArray("tl"), Property::IsObjectRef);
    nodeB->setProperty("animation", QByteArray("clipB"), Property::IsObjectRef);
    Resource *blend = addResource("BlendAnimationNode", "QtQuick.Timeline.BlendTrees", "blend");
    blend->setProperty("source1", QByteArray("nodeA"), Property::IsObjectRef);
    blend->setProperty("source2", QByteArray("nodeB"), Property::IsObjectRef);
    blend->setProperty("weight", 0.25);
    blend->setProperty("outputEnabled", true);
    scene->rebuildIndex();

    std::unique_ptr<Component> loaded = Component::fromCbor(scene->toCbor());
    QVERIFY(loaded);
    QCOMPARE(loaded->resources().size(), size_t(6));
    QCOMPARE(loaded->objectById("blend")->property("source2")->value().toByteArray(), QByteArray("nodeB"));

    {
        QQmlEngine engine;
        QQmlComponent importer(&engine);
        importer.setData("import QtQuick.Timeline\nimport QtQuick.Timeline.BlendTrees\nBlendAnimationNode {}\n", QUrl());
        std::unique_ptr<QObject> instance(importer.create());
        if (!instance)
            QSKIP("QtQuick.Timeline.BlendTrees is not available");
    }
    const QString qml = toQml(*loaded);
    QVERIFY(qml.contains(QLatin1StringView("import QtQuick.Timeline.BlendTrees")));
    QVERIFY(qml.contains(QLatin1StringView("BlendAnimationNode {")));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), QUrl());
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString() + qml));
    QObject *liveBlend = root->findChild<QObject *>(QStringLiteral("blend"));
    QVERIFY(liveBlend);
    QCOMPARE(liveBlend->property("weight").toDouble(), 0.25);
    QCOMPARE(liveBlend->property("source1").value<QObject *>(), root->findChild<QObject *>(QStringLiteral("nodeA")));
}

// The built-in cube in the .mesh file format.
static QByteArray cubeMeshData()
{
    const QSSGMesh::Mesh mesh = QSSGBufferManager::loadMeshData(QSSGRenderPath(QStringLiteral("#Cube")));
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    mesh.save(&buffer);
    return data;
}

// A tiny but valid PNG.
static QByteArray pngData()
{
    QImage image(2, 2, QImage::Format_RGBA8888);
    image.fill(Qt::red);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

// A model whose mesh, and a texture whose image, are payloads.
static std::unique_ptr<Component> makePayloadScene()
{
    auto scene = std::make_unique<Component>();
    scene->setPayload(QStringLiteral("meshes/cube.mesh"), cubeMeshData());
    scene->setPayload(QStringLiteral("maps/red.png"), pngData());

    auto texture = std::make_unique<Resource>(QByteArrayLiteral("Texture"));
    texture->setId("tex");
    texture->setProperty("source", Component::payloadUrl(QStringLiteral("maps/red.png")), Property::IsUrl);
    scene->addResource(std::move(texture));

    auto root = std::make_unique<Node>(QByteArrayLiteral("Node"));
    root->setId("root");
    auto model = std::make_unique<Node>(QByteArrayLiteral("Model"));
    model->setId("model");
    model->setProperty("source", Component::payloadUrl(QStringLiteral("meshes/cube.mesh")), Property::IsUrl);
    root->addChild(std::move(model));
    scene->addRoot(std::move(root));
    scene->rebuildIndex();
    return scene;
}

void tst_SceneDescV2::payloadRoundTrip()
{
    std::unique_ptr<Component> scene = makePayloadScene();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path());

    std::unique_ptr<Component> read = Component::fromCbor(scene->toCbor(baseUrl), baseUrl);
    QVERIFY(read);
    QCOMPARE(read->payloadNames(), scene->payloadNames());
    for (const QString &name : scene->payloadNames())
        QCOMPARE(read->payload(name), scene->payload(name));

    const Object *model = read->objectById("model");
    QVERIFY(model);
    const Property *source = model->property("source");
    QVERIFY(source);
    QVERIFY(source->flags().testFlag(Property::IsUrl));
    QCOMPARE(source->value().toUrl(), Component::payloadUrl(QStringLiteral("meshes/cube.mesh")));

    // A document without payloads writes no payload section.
    Component empty;
    QVERIFY(!empty.toCbor().contains("payloads"));
}

void tst_SceneDescV2::payloadNames()
{
    Component scene;
    for (const QString &bad : { QString(), QStringLiteral("/abs.mesh"), QStringLiteral("../up.mesh"),
                                QStringLiteral(".."), QStringLiteral("a/../b.mesh"),
                                QStringLiteral("dir/"), QStringLiteral("./a.mesh"),
                                QStringLiteral("maps/wood#2.png"), QStringLiteral("a?b.png"),
                                QStringLiteral("100%.png"), QStringLiteral("a:b.png"),
                                QStringLiteral("dir\\a.png"), QStringLiteral("a\nb.png") }) {
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Invalid payload name")));
        QVERIFY2(!scene.setPayload(bad, "x"), qPrintable(bad));
    }
    QVERIFY(scene.payloadNames().isEmpty());

    // File names as people write them are fine.
    QVERIFY(scene.setPayload(QStringLiteral("My Model/wood grain.png"), "1"));
    QVERIFY(scene.setPayload(QStringLiteral("modèle/bois.png"), "1"));
    QVERIFY(scene.removePayload(QStringLiteral("My Model/wood grain.png")));
    QVERIFY(scene.removePayload(QStringLiteral("modèle/bois.png")));

    QVERIFY(scene.setPayload(QStringLiteral("a.bin"), "1"));
    QVERIFY(scene.setPayload(QStringLiteral("a.bin"), "2"));
    QCOMPARE(scene.payload(QStringLiteral("a.bin")), QByteArray("2"));
    QVERIFY(scene.removePayload(QStringLiteral("a.bin")));
    QVERIFY(!scene.removePayload(QStringLiteral("a.bin")));

    const QUrl url = Component::payloadUrl(QStringLiteral("meshes/my mesh.mesh"));
    QVERIFY(Component::isPayloadUrl(url));
    QCOMPARE(Component::payloadName(url), QStringLiteral("meshes/my mesh.mesh"));
    QVERIFY(!Component::isPayloadUrl(QUrl::fromLocalFile(QStringLiteral("/tmp/a.mesh"))));
    QCOMPARE(Component::payloadName(QUrl(QStringLiteral("#Cube"))), QString());
}

void tst_SceneDescV2::qmlExportPayloads()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    std::unique_ptr<Component> scene = makePayloadScene();
    // Only referenced payloads are written.
    scene->setPayload(QStringLiteral("unused.bin"), "x");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl baseUrl = QUrl::fromLocalFile(dir.path() + QLatin1Char('/'));
    QStringList written;
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    options.writtenFiles = &written;
    const QString qml = toQml(*scene, options);

    QVERIFY2(qml.contains(QLatin1StringView("source: \"meshes/cube.mesh\"")), qPrintable(qml));
    QVERIFY2(qml.contains(QLatin1StringView("source: \"maps/red.png\"")), qPrintable(qml));
    QCOMPARE(written.size(), 2);
    QFile mesh(dir.filePath(QStringLiteral("meshes/cube.mesh")));
    QVERIFY(mesh.open(QIODevice::ReadOnly));
    QCOMPARE(mesh.readAll(), scene->payload(QStringLiteral("meshes/cube.mesh")));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("unused.bin"))));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml.toUtf8(), baseUrl.resolved(QUrl(QStringLiteral("scene.qml"))));
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));

    // Without a local directory there is nowhere to put them.
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("needs a local baseUrl")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("needs a local baseUrl")));
    const QString detached = toQml(*scene);
    QVERIFY2(detached.contains(QLatin1StringView("source: \"payload:meshes/cube.mesh\"")), qPrintable(detached));
}

// Once the live tree is built, the payload bytes can go; the live objects keep
// what they were given.
void tst_SceneDescV2::dropPayloadData()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    std::unique_ptr<Component> scene = makePayloadScene();
    QVERIFY(scene->createLiveTree(sceneParent));
    scene->dropPayloadData();
    QVERIFY(scene->payload(QStringLiteral("meshes/cube.mesh")).isEmpty());
    QVERIFY(scene->hasPayload(QStringLiteral("meshes/cube.mesh")));

    const QUrl liveMesh = scene->objectById("model")->liveObject()->property("source").toUrl();
    QVERIFY(QSSGBufferManager::loadMeshData(QSSGRenderPath(liveMesh.toString())).isValid());
    const QUrl liveImage = scene->objectById("tex")->liveObject()->property("source").toUrl();
    QVERIFY(QFileInfo(liveImage.toLocalFile()).size() > 0);
}

void tst_SceneDescV2::payloadsLive()
{
    if (!m_quick3dRegistered)
        QSKIP("QtQuick3D QML types are not registered in this environment");

    QScopedPointer<QObject> sceneParentHolder(makeSceneParent());
    auto *sceneParent = qobject_cast<QQuick3DObject *>(sceneParentHolder.data());
    QVERIFY(sceneParent);

    std::unique_ptr<Component> scene = makePayloadScene();
    QVERIFY(scene->createLiveTree(sceneParent));
    Object *model = scene->objectById("model");
    Object *texture = scene->objectById("tex");
    QVERIFY(model && model->liveObject() && texture && texture->liveObject());

    const QUrl meshPayload = Component::payloadUrl(QStringLiteral("meshes/cube.mesh"));
    const QUrl liveMesh = model->liveObject()->property("source").toUrl();
    QVERIFY2(liveMesh.toString().startsWith(u'!'), qPrintable(liveMesh.toString()));
    QVERIFY(QSSGBufferManager::loadMeshData(QSSGRenderPath(liveMesh.toString())).isValid());
    QCOMPARE(scene->payloadUrlForLive(liveMesh), meshPayload);
    QCOMPARE(model->property("source")->value().toUrl(), meshPayload);

    const QUrl liveImage = texture->liveObject()->property("source").toUrl();
    QVERIFY(liveImage.isLocalFile());
    {
        // Closed again before the payload is released below; Windows does not
        // remove a file that is still open.
        QFile image(liveImage.toLocalFile());
        QVERIFY(image.open(QIODevice::ReadOnly));
        QCOMPARE(image.readAll(), scene->payload(QStringLiteral("maps/red.png")));
    }

    // A live edit to another URL is mirrored as usual; going back to the
    // payload's live URL mirrors the payload URL again.
    const QUrl other(QStringLiteral("#Sphere"));
    model->liveObject()->setProperty("source", other);
    QCOMPARE(model->property("source")->value().toUrl(), other);
    model->liveObject()->setProperty("source", liveMesh);
    QCOMPARE(model->property("source")->value().toUrl(), meshPayload);

    // Replaced data gets a new live URL when the property is pushed again.
    QVERIFY(scene->setPayload(QStringLiteral("maps/red.png"), pngData()));
    QVERIFY(texture->pushProperty("source"));
    const QUrl replaced = texture->liveObject()->property("source").toUrl();
    QVERIFY(replaced.isLocalFile());
    QVERIFY(replaced != liveImage);
    QCOMPARE(texture->property("source")->value().toUrl(),
             Component::payloadUrl(QStringLiteral("maps/red.png")));
    // The version it replaced is gone, and so is its directory.
    QVERIFY(!QFileInfo::exists(liveImage.toLocalFile()));
    QVERIFY(!QFileInfo(liveImage.toLocalFile()).absoluteDir().exists());
    QVERIFY(QFileInfo::exists(replaced.toLocalFile()));

    // Likewise a replaced mesh is unregistered once its successor is in use.
    QVERIFY(scene->setPayload(QStringLiteral("meshes/cube.mesh"), cubeMeshData()));
    QVERIFY(model->pushProperty("source"));
    const QUrl replacedMesh = model->liveObject()->property("source").toUrl();
    QVERIFY(replacedMesh != liveMesh);
    QVERIFY(QSSGBufferManager::loadMeshData(QSSGRenderPath(replacedMesh.toString())).isValid());
    QVERIFY(!QSSGBufferManager::loadMeshData(QSSGRenderPath(liveMesh.toString())).isValid());

    // A version several live objects use stays until the last of them moves
    // on. The first one pushed must not take it away from the others.
    auto secondPtr = std::make_unique<Node>(QByteArrayLiteral("Model"));
    secondPtr->setId("second");
    secondPtr->setProperty("source", meshPayload, Property::IsUrl);
    Node *second = scene->roots().front()->addChild(std::move(secondPtr));
    QCOMPARE(second->liveObject()->property("source").toUrl(), replacedMesh);
    QVERIFY(scene->setPayload(QStringLiteral("meshes/cube.mesh"), cubeMeshData()));
    QVERIFY(model->pushProperty("source"));
    const QUrl sharedNext = model->liveObject()->property("source").toUrl();
    QVERIFY(sharedNext != replacedMesh);
    QVERIFY(QSSGBufferManager::loadMeshData(QSSGRenderPath(replacedMesh.toString())).isValid());
    QVERIFY(second->pushProperty("source"));
    QCOMPARE(second->liveObject()->property("source").toUrl(), sharedNext);
    QVERIFY(!QSSGBufferManager::loadMeshData(QSSGRenderPath(replacedMesh.toString())).isValid());

    // A live object that moves to another URL itself lets go of it too.
    QVERIFY(scene->setPayload(QStringLiteral("meshes/cube.mesh"), cubeMeshData()));
    QVERIFY(model->pushProperty("source"));
    second->liveObject()->setProperty("source", other);
    QVERIFY(!QSSGBufferManager::loadMeshData(QSSGRenderPath(sharedNext.toString())).isValid());

    // A payload the document does not have resolves to nothing.
    QCOMPARE(scene->livePayloadUrl(QStringLiteral("missing.mesh")), QUrl());
}

QTEST_MAIN(tst_SceneDescV2)

#include "tst_scenedescv2.moc"
