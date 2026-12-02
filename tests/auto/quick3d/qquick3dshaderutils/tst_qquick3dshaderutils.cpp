// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/qqmlextensionplugin.h>
#include <QtQuick3D/private/qquick3dobject_p.h>
#include <QtQuick3D/private/qquick3dscenemanager_p.h>
#include <QtQuick3D/private/qquick3dshaderutils_p.h>
#include <QtQuick3D/private/qquick3dtexture_p.h>
#include <QtQuick3D/private/qquick3dcubemaptexture_p.h>
#include <QtQuick3D/private/qquick3dshaderimage_p.h>
#include <QtQuick3D/private/qquick3dshaderstoragebuffer_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderbuffer_p.h>
#include <QtQuick3D/private/qquick3dcustommaterial_p.h>
#include <QtQuick3D/private/qquick3deffect_p.h>
#include <QtQuick3D/qquick3dtextureproviderextension.h>
#include <QtQuick3DRuntimeRender/private/qssgrendercustommaterial_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderimage_p.h>
#include <ssg/qssgrendercontextcore.h>
#include <QtGui/private/qrhi_p.h>

#ifdef QT_STATIC
// Static builds need the QML plugins explicitly imported, since the test loads
// "import QtQuick3D" via QQmlComponent::setData() at runtime and the import
// scanner cannot discover it from the C++ sources.
Q_IMPORT_QML_PLUGIN(QtQuick2Plugin)
Q_IMPORT_QML_PLUGIN(QQuick3DPlugin)
#endif

// Minimal QQuick3DPropertyChangedTracker owner, the same setup RenderPass and
// SkyMaterial use, so the tracked property list can be inspected directly.
class TrackedOwner : public QQuick3DObject, public QQuick3DPropertyChangedTracker
{
    Q_OBJECT
public:
    explicit TrackedOwner(QQuick3DObject *parent = nullptr)
        : QQuick3DObject(parent)
        , QQuick3DPropertyChangedTracker(this, QQuick3DSuperClassInfo<TrackedOwner>())
    {
    }

    QByteArrayList trackedNames()
    {
        QByteArrayList names;
        for (const auto &property : extractProperties())
            names.append(property.name);
        return names;
    }

    using QQuick3DPropertyChangedTracker::extractProperties;

protected:
    void markTrackedPropertyDirty(QMetaProperty, DirtyPropertyHint) override { }
    void itemChange(ItemChange change, const ItemChangeData &value) override
    {
        QQuick3DObject::itemChange(change, value);
        if (change == ItemSceneChange)
            updateTrackedSceneManager(value.sceneManager);
    }
};

// TrackedOwner with a C++ texture property, which unlike a QML declared property
// gets no change notification from the engine when the texture is destroyed.
class TextureOwner : public TrackedOwner
{
    Q_OBJECT
    Q_PROPERTY(QQuick3DTexture *tex MEMBER texture NOTIFY textureChanged)
public:
    QQuick3DTexture *texture = nullptr;

Q_SIGNALS:
    void textureChanged();
};

// Two C++ texture properties, which unlike QML declared ones get no change
// notification from the engine when the texture is destroyed, so only the
// tracker's own handler notices it. Records the properties marked dirty.
class SharedTextureOwner : public TrackedOwner
{
    Q_OBJECT
    Q_PROPERTY(QQuick3DTexture *first MEMBER first NOTIFY firstChanged)
    Q_PROPERTY(QQuick3DTexture *second MEMBER second NOTIFY secondChanged)
public:
    QQuick3DTexture *first = nullptr;
    QQuick3DTexture *second = nullptr;
    QByteArrayList dirtied;

Q_SIGNALS:
    void firstChanged();
    void secondChanged();

protected:
    void markTrackedPropertyDirty(QMetaProperty property, DirtyPropertyHint) override
    {
        dirtied.append(property.name());
    }
};

class tst_QQuick3DShaderUtils : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void testTrackedReferenceDestroyed();
    void testTrackedReferenceReassigned();
    void sharedReferenceReassigned();
    void subclassTypedTextureProperty();
    void untypedResourceProperties();
    void nullSubclassTypedTextureProperty();
    void nullTextureInputIsExposedAndWatched();
    void droppedEntryIsReinsertedInOrder();
    void providerSamplerType_data();
    void providerSamplerType();
    void trackedSceneReferences_data();
    void trackedSceneReferences();
    void unreferencedTextureIsNotDereferenced();
    void customMaterialSamplerChanges_data();
    void customMaterialSamplerChanges();
};

void tst_QQuick3DShaderUtils::initTestCase()
{
    qmlRegisterType<TrackedOwner>("TrackerTest", 1, 0, "TrackedOwner");
}

static constexpr char trackedOwnerQml[] = R"(
import QtQuick3D
import TrackerTest
TrackedOwner {
    property real first: 1.0
    property Texture second
    property real third: 3.0
})";

void tst_QQuick3DShaderUtils::testTrackedReferenceDestroyed()
{
    // Destroying a referenced texture marks its property dirty twice, once from
    // QML nulling the property and once from the tracker's destroyed handler.
    // The second entry must not remove the property that follows it.
    QQmlEngine engine;
    QQuick3DSceneManager sceneManager;
    QQmlComponent component(&engine);
    component.setData(trackedOwnerQml, QUrl());
    QVERIFY2(!component.isError(), qPrintable(component.errorString()));
    QScopedPointer<TrackedOwner> owner(qobject_cast<TrackedOwner *>(component.create()));
    QVERIFY(owner);
    QQuick3DObjectPrivate::get(owner.data())->refSceneManager(sceneManager);

    QScopedPointer<QQuick3DTexture> texture(new QQuick3DTexture);
    owner->setProperty("second", QVariant::fromValue(texture.data()));
    QCOMPARE(owner->trackedNames(), QByteArrayList({ "first", "second", "third" }));

    texture.reset();
    QCOMPARE(owner->property("second").value<QQuick3DTexture *>(), nullptr);
    QCOMPARE(owner->trackedNames(), QByteArrayList({ "first", "second", "third" }));
}

void tst_QQuick3DShaderUtils::testTrackedReferenceReassigned()
{
    // A null texture keeps its sampler declaration. Reassigning it must preserve
    // the property order and move the scene manager reference to the new texture.
    QQmlEngine engine;
    QQuick3DSceneManager sceneManager;
    QQmlComponent component(&engine);
    component.setData(trackedOwnerQml, QUrl());
    QVERIFY2(!component.isError(), qPrintable(component.errorString()));
    QScopedPointer<TrackedOwner> owner(qobject_cast<TrackedOwner *>(component.create()));
    QVERIFY(owner);
    QQuick3DObjectPrivate::get(owner.data())->refSceneManager(sceneManager);

    QScopedPointer<QQuick3DTexture> texture1(new QQuick3DTexture);
    QScopedPointer<QQuick3DTexture> texture2(new QQuick3DTexture);
    owner->setProperty("second", QVariant::fromValue(texture1.data()));
    QCOMPARE(owner->trackedNames(), QByteArrayList({ "first", "second", "third" }));

    owner->setProperty("second", QVariant::fromValue<QQuick3DTexture *>(nullptr));
    QCOMPARE(owner->trackedNames(), QByteArrayList({ "first", "second", "third" }));

    owner->setProperty("second", QVariant::fromValue(texture2.data()));
    QCOMPARE(owner->trackedNames(), QByteArrayList({ "first", "second", "third" }));

    // Destroying the previous texture must not affect the replacement.
    texture1.reset();
    QCOMPARE(owner->trackedNames(), QByteArrayList({ "first", "second", "third" }));
}

void tst_QQuick3DShaderUtils::sharedReferenceReassigned()
{
    // Two properties refer to the same texture. Reassigning one of them must not
    // drop the other one's handling of the texture being destroyed.
    SharedTextureOwner owner;
    auto *shared = new QQuick3DTexture;
    QQuick3DTexture other;
    QVERIFY(owner.setProperty("first", QVariant::fromValue(shared)));
    QVERIFY(owner.setProperty("second", QVariant::fromValue(shared)));
    owner.extractProperties();

    QVERIFY(owner.setProperty("first", QVariant::fromValue(&other)));
    owner.dirtied.clear();

    delete shared;
    owner.second = nullptr;
    QCOMPARE(owner.dirtied, QByteArrayList({ "second" }));
}

// A minimal QQuick3DPropertyChangedTracker owner that counts the dirty notifications.
class TrackerObject : public QQuick3DObject, public QQuick3DPropertyChangedTracker
{
    Q_OBJECT
public:
    TrackerObject()
        : QQuick3DObject()
        , QQuick3DPropertyChangedTracker(this, QQuick3DSuperClassInfo<TrackerObject>())
    {
    }

    int dirtyCount = 0;

    using QQuick3DPropertyChangedTracker::extractProperties;

    // The object a Reference property currently holds the scene manager reference for.
    QQuick3DObject *referencedObject(const char *propertyName) const
    {
        const auto it = m_trackedProperties.constFind(metaObject()->indexOfProperty(propertyName));
        return it != m_trackedProperties.cend() ? it->object.data() : nullptr;
    }

protected:
    void markTrackedPropertyDirty(QMetaProperty, DirtyPropertyHint) override
    {
        ++dirtyCount;
    }
};

// Exercises the texture and variant handling of the tracker. The property order matters:
// 'input' and 'anything' must sort before 'scale' in the extracted list, since the
// regression being covered is an update of one entry clobbering its successor.
class TextureObject : public TrackerObject
{
    Q_OBJECT
    Q_PROPERTY(QQuick3DShaderUtilsTextureInput *input READ input WRITE setInput NOTIFY inputChanged)
    Q_PROPERTY(QVariant anything READ anything WRITE setAnything NOTIFY anythingChanged)
    Q_PROPERTY(float scale READ scale WRITE setScale NOTIFY scaleChanged)
public:
    QQuick3DShaderUtilsTextureInput *input() const { return m_input; }
    void setInput(QQuick3DShaderUtilsTextureInput *input)
    {
        if (m_input == input)
            return;
        m_input = input;
        emit inputChanged();
    }

    QVariant anything() const { return m_anything; }
    void setAnything(const QVariant &anything)
    {
        if (m_anything == anything)
            return;
        m_anything = anything;
        emit anythingChanged();
    }

    float scale() const { return m_scale; }
    void setScale(float scale)
    {
        if (qFuzzyCompare(m_scale, scale))
            return;
        m_scale = scale;
        emit scaleChanged();
    }

    const UniformProperty *find(const QList<UniformProperty> &list, const char *name) const
    {
        for (const auto &p : list) {
            if (p.name == name)
                return &p;
        }
        return nullptr;
    }

signals:
    void inputChanged();
    void anythingChanged();
    void scaleChanged();

private:
    QQuick3DShaderUtilsTextureInput *m_input = nullptr;
    QVariant m_anything;
    float m_scale = 1.0f;
};

// Emitted by TextureInput::setTexture() when there is no material or effect ancestor.
static const char orphanTextureInputWarning[] =
        "A TextureInput was defined without a CustomMaterial or Effect ancestor. This should be avoided.";

// A TextureInput without a texture must still produce a sampler uniform (the shader refers
// to it regardless, and a dummy texture gets bound), and assigning a texture later must be
// noticed; previously such a property was silently dropped and never watched.
void tst_QQuick3DShaderUtils::nullTextureInputIsExposedAndWatched()
{
    TextureObject object;
    QQuick3DShaderUtilsTextureInput input;
    object.setInput(&input);
    object.setAnything(1.0f);

    auto list = object.extractProperties();
    const auto *entry = object.find(list, "input");
    QVERIFY(entry);
    QCOMPARE(entry->shaderDataType, QSSGRenderShaderValue::Texture);
    QCOMPARE(entry->typeName, QByteArray("sampler2D"));
    QVERIFY(!entry->value.value<QSSGRenderImage *>());

    const int dirtyBefore = object.dirtyCount;

    QQuick3DTexture texture;
    QTest::ignoreMessage(QtWarningMsg, orphanTextureInputWarning);
    input.setTexture(&texture);
    QCOMPARE(object.dirtyCount, dirtyBefore + 1);

    list = object.extractProperties();
    entry = object.find(list, "input");
    QVERIFY(entry);
    QCOMPARE(entry->shaderDataType, QSSGRenderShaderValue::Texture);

    // Toggling the texture away and back keeps the entry and does not disturb its neighbours.
    QTest::ignoreMessage(QtWarningMsg, orphanTextureInputWarning);
    input.setTexture(nullptr);
    list = object.extractProperties();
    QVERIFY(object.find(list, "input"));
    QVERIFY(object.find(list, "anything"));
    QVERIFY(object.find(list, "scale"));
    QCOMPARE(list.size(), 3);

    // The texture-level watchers must follow a texture assigned after the first extraction.
    QTest::ignoreMessage(QtWarningMsg, orphanTextureInputWarning);
    input.setTexture(&texture);
    object.extractProperties();
    const int dirtyBeforeProvider = object.dirtyCount;
    emit texture.textureProviderChanged();
    QCOMPARE(object.dirtyCount, dirtyBeforeProvider + 1);

    // Reassigning the pointer property moves the scene manager reference to the new object.
    QCOMPARE(object.referencedObject("input"), &input);
    QQuick3DShaderUtilsTextureInput otherInput;
    const int dirtyBeforeReassign = object.dirtyCount;
    object.setInput(&otherInput);
    QCOMPARE(object.dirtyCount, dirtyBeforeReassign + 1);
    QCOMPARE(object.referencedObject("input"), &otherInput);
    object.setInput(nullptr);
    QCOMPARE(object.referencedObject("input"), nullptr);
    list = object.extractProperties();
    QVERIFY(object.find(list, "input"));
}

// An entry that was dropped from the extracted list (a QVariant property changing to an
// unsupported type) must be re-inserted at its sorted position when it becomes valid again,
// without overwriting the entry that follows it.
void tst_QQuick3DShaderUtils::droppedEntryIsReinsertedInOrder()
{
    TextureObject object;
    object.setAnything(1.0f);
    object.setScale(2.0f);

    auto list = object.extractProperties();
    QVERIFY(object.find(list, "anything"));
    QVERIFY(object.find(list, "scale"));

    object.setAnything(QStringLiteral("not a uniform"));
    list = object.extractProperties();
    QVERIFY(!object.find(list, "anything"));
    QVERIFY(object.find(list, "scale"));

    object.setAnything(3.0f);
    list = object.extractProperties();
    const auto *anything = object.find(list, "anything");
    const auto *scale = object.find(list, "scale");
    QVERIFY(anything);
    QVERIFY(scale);
    QCOMPARE(anything->value.toFloat(), 3.0f);
    QCOMPARE(scale->value.toFloat(), 2.0f);
    QVERIFY(anything->pid < scale->pid);
    for (qsizetype i = 1; i < list.size(); ++i)
        QVERIFY(list.at(i - 1).pid < list.at(i).pid);

    // A change to the successor after the re-insertion used to hit an assert.
    object.setScale(5.0f);
    list = object.extractProperties();
    scale = object.find(list, "scale");
    QVERIFY(scale);
    QCOMPARE(scale->value.toFloat(), 5.0f);
    QCOMPARE(list.size(), 3);
}

class ShaderMaterial : public QQuick3DCustomMaterial
{
    Q_OBJECT
    Q_PROPERTY(QQuick3DTexture *tex MEMBER texture NOTIFY textureChanged)
    Q_PROPERTY(QQuick3DShaderUtilsTextureInput *input MEMBER input NOTIFY inputChanged)
public:
    QQuick3DTexture *texture = nullptr;
    QQuick3DShaderUtilsTextureInput *input = nullptr;
    using QQuick3DCustomMaterial::extractProperties;
    using QQuick3DCustomMaterial::updateSpatialNode;

Q_SIGNALS:
    void textureChanged();
    void inputChanged();
};

class ShaderEffect : public QQuick3DEffect
{
    Q_OBJECT
    Q_PROPERTY(QQuick3DTexture *tex MEMBER texture NOTIFY textureChanged)
public:
    QQuick3DTexture *texture = nullptr;
    using QQuick3DEffect::extractProperties;

Q_SIGNALS:
    void textureChanged();
};

void tst_QQuick3DShaderUtils::providerSamplerType_data()
{
    using Hint = QQuick3DTextureProviderExtension::SamplerHint;
    QTest::addColumn<Hint>("hint");
    QTest::addColumn<QByteArray>("samplerType");
    QTest::newRow("2d") << Hint::Sampler2D << QByteArray("sampler2D");
    QTest::newRow("2d-array") << Hint::Sampler2DArray << QByteArray("sampler2DArray");
    QTest::newRow("3d") << Hint::Sampler3D << QByteArray("sampler3D");
    QTest::newRow("cube") << Hint::SamplerCube << QByteArray("samplerCube");
    QTest::newRow("cube-array") << Hint::SamplerCubeArray << QByteArray("samplerCubeArray");
    QTest::newRow("buffer") << Hint::SamplerBuffer << QByteArray("samplerBuffer");
}

void tst_QQuick3DShaderUtils::providerSamplerType()
{
    QFETCH(QQuick3DTextureProviderExtension::SamplerHint, hint);
    QFETCH(QByteArray, samplerType);

    QQuick3DTextureProviderExtension provider;
    provider.setSamplerHint(hint);
    QQuick3DTexture texture;
    texture.setTextureProvider(&provider);
    QCOMPARE(QSSGShaderUtils::samplerTypeName(&texture), samplerType);
}

void tst_QQuick3DShaderUtils::customMaterialSamplerChanges_data()
{
    QTest::addColumn<bool>("wrapped");
    QTest::newRow("texture") << false;
    QTest::newRow("texture-input") << true;
}

void tst_QQuick3DShaderUtils::customMaterialSamplerChanges()
{
    QFETCH(bool, wrapped);
    QRhiNullInitParams params;
    std::unique_ptr<QRhi> rhi(QRhi::create(QRhi::Null, &params));
    QVERIFY(rhi);
    QQuick3DWindowAttachment attachment(nullptr);
    attachment.setRci(std::make_shared<QSSGRenderContextInterface>(rhi.get()));
    QQuick3DSceneManager manager;
    manager.wattached = &attachment;

    ShaderMaterial material;
    QQuick3DShaderUtilsTextureInput input(&material);
    if (wrapped)
        QVERIFY(material.setProperty("input", QVariant::fromValue(&input)));
    QQuick3DObjectPrivate::get(&material)->refSceneManager(manager);
    const auto sampler = wrapped ? QByteArray("input") : QByteArray("tex");
    material.setFragmentShaderCode(QString::fromLatin1("void MAIN() { BASE_COLOR = vec4(float(textureSize(%1, 0).x)); }")
                                  .arg(QString::fromLatin1(sampler)));
    std::unique_ptr<QSSGRenderCustomMaterial> node(
            static_cast<QSSGRenderCustomMaterial *>(material.updateSpatialNode(nullptr)));
    QVERIFY(node);
    const auto initialKey = node->m_shaderPathKey[0];

    const auto setTexture = [&](QQuick3DTexture *texture) {
        if (wrapped)
            input.setTexture(texture);
        else
            material.setProperty("tex", QVariant::fromValue(texture));
        material.updateSpatialNode(node.get());
    };

    QQuick3DTexture texture2d;
    setTexture(&texture2d);
    QCOMPARE(node->m_shaderPathKey[0], initialKey);

    QQuick3DCubeMapTexture cube;
    setTexture(&cube);
    const auto cubeKey = node->m_shaderPathKey[0];
    QVERIFY(cubeKey != initialKey);

    QQuick3DCubeMapTexture otherCube;
    setTexture(&otherCube);
    QCOMPARE(node->m_shaderPathKey[0], cubeKey);

    setTexture(nullptr);
    QCOMPARE(node->m_shaderPathKey[0], initialKey);
}

void tst_QQuick3DShaderUtils::subclassTypedTextureProperty()
{
    // A property declared with a subclass of Texture is a texture property as well.
    QQmlEngine engine;
    QQuick3DSceneManager sceneManager;
    QQmlComponent component(&engine);
    component.setData(R"(
import QtQuick3D
import TrackerTest
TrackedOwner {
    property CubeMapTexture cube: CubeMapTexture { }
})", QUrl());
    QVERIFY2(!component.isError(), qPrintable(component.errorString()));
    QScopedPointer<TrackedOwner> owner(qobject_cast<TrackedOwner *>(component.create()));
    QVERIFY(owner);
    QQuick3DObjectPrivate::get(owner.data())->refSceneManager(sceneManager);

    const auto properties = owner->extractProperties();
    const auto entry = std::find_if(properties.cbegin(), properties.cend(),
                                    [](const auto &p) { return p.name == QByteArrayView("cube"); });
    QVERIFY(entry != properties.cend());
    QCOMPARE(entry->shaderDataType, QSSGRenderShaderValue::Texture);
    QCOMPARE(entry->typeName, QByteArray("samplerCube"));

    // RenderPass and ComputePass resolve the property value to the render image.
    QList<QSSGBaseTypeProperty> resolved{ *entry };
    QByteArrayList metadata;
    QSSGShaderUtils::resolveResourceProperties(owner.data(), resolved, metadata);
    QCOMPARE(resolved.first().value.metaType(), QMetaType::fromType<QSSGRenderImage *>());
}

void tst_QQuick3DShaderUtils::untypedResourceProperties()
{
    // An untyped (var or QtObject) property holding a texture, buffer or image is
    // extracted with the type of the held object, and RenderPass and ComputePass
    // resolve its value to the backend node by that type as well.
    QQmlEngine engine;
    QQuick3DSceneManager sceneManager;
    QQmlComponent component(&engine);
    component.setData(R"(
import QtQml
import QtQuick3D
import TrackerTest
TrackedOwner {
    property var varTexture: Texture { }
    property QtObject objectTexture: Texture { }
    property QtObject objectBuffer: ShaderStorageBuffer { size: 16 }
    property QtObject objectImage: ShaderImage { width: 4; height: 4; format: ShaderImage.RGBA8 }
})", QUrl());
    QVERIFY2(!component.isError(), qPrintable(component.errorString()));
    QScopedPointer<TrackedOwner> owner(qobject_cast<TrackedOwner *>(component.create()));
    QVERIFY(owner);
    QQuick3DObjectPrivate::get(owner.data())->refSceneManager(sceneManager);

    // Creates the backend node, as the scene manager would when syncing the object.
    QList<QQuick3DObject *> objects;
    const auto nodeFor = [&objects, &owner](const char *name) {
        auto *object = qobject_cast<QQuick3DObject *>(owner->property(name).value<QObject *>());
        auto *d = QQuick3DObjectPrivate::get(object);
        d->spatialNode = QQuick3DObjectPrivate::updateSpatialNode(object, nullptr);
        objects.append(object);
        return d->spatialNode;
    };
    // This scene manager has no window attachment to hand the nodes to, so release
    // them before the objects leave the scene.
    const auto releaseNodes = qScopeGuard([&objects] {
        for (QQuick3DObject *object : std::as_const(objects)) {
            auto *d = QQuick3DObjectPrivate::get(object);
            delete d->spatialNode;
            d->spatialNode = nullptr;
        }
    });
    auto *varTextureNode = nodeFor("varTexture");
    auto *objectTextureNode = nodeFor("objectTexture");
    auto *bufferNode = nodeFor("objectBuffer");
    auto *imageNode = nodeFor("objectImage");
    QVERIFY(varTextureNode && objectTextureNode && bufferNode && imageNode);

    QList<QSSGBaseTypeProperty> properties;
    for (const auto &property : owner->extractProperties())
        properties.append(property);
    const auto find = [&properties](QByteArrayView name) -> const QSSGBaseTypeProperty * {
        for (const auto &property : std::as_const(properties)) {
            if (property.name == name)
                return &property;
        }
        return nullptr;
    };
    QCOMPARE(properties.size(), 4);
    QCOMPARE(find("varTexture")->shaderDataType, QSSGRenderShaderValue::Texture);
    QCOMPARE(find("objectTexture")->shaderDataType, QSSGRenderShaderValue::Texture);
    QCOMPARE(find("objectBuffer")->shaderDataType, QSSGRenderShaderValue::StorageBuffer);
    QCOMPARE(find("objectImage")->shaderDataType, QSSGRenderShaderValue::Image);

    const auto verifyResolved = [&] {
        QCOMPARE(find("varTexture")->value.value<QSSGRenderImage *>(), varTextureNode);
        QCOMPARE(find("objectTexture")->value.value<QSSGRenderImage *>(), objectTextureNode);
        QCOMPARE(find("objectBuffer")->value.value<QSSGShaderBuffer>().buffer, bufferNode);
        QCOMPARE(find("objectImage")->value.value<QSSGShaderImage>().image, imageNode);
    };

    QByteArrayList metadata;
    QVERIFY(QSSGShaderUtils::resolveResourceProperties(owner.data(), properties, metadata));
    verifyResolved();
    if (QTest::currentTestFailed())
        return;

    // Clear the resolved nodes, keeping the rest of each value, and resolve them again.
    for (auto &property : properties) {
        if (property.shaderDataType == QSSGRenderShaderValue::Texture) {
            property.value = QVariant::fromValue<QSSGRenderImage *>(nullptr);
        } else if (property.shaderDataType == QSSGRenderShaderValue::StorageBuffer) {
            auto buffer = property.value.value<QSSGShaderBuffer>();
            buffer.buffer = nullptr;
            property.value = QVariant::fromValue(buffer);
        } else if (property.shaderDataType == QSSGRenderShaderValue::Image) {
            auto image = property.value.value<QSSGShaderImage>();
            image.image = nullptr;
            property.value = QVariant::fromValue(image);
        }
    }
    QSSGShaderUtils::updateResourceProperties(owner.data(), properties);
    verifyResolved();
}

void tst_QQuick3DShaderUtils::nullSubclassTypedTextureProperty()
{
    // A null texture has no type of its own, so a property declared as
    // CubeMapTexture declares a samplerCube, while a Texture one declares a sampler2D.
    QQmlEngine engine;
    QQuick3DSceneManager sceneManager;
    QQmlComponent component(&engine);
    component.setData(R"(
import QtQuick3D
import TrackerTest
TrackedOwner {
    property CubeMapTexture cube
    property Texture plain
})", QUrl());
    QVERIFY2(!component.isError(), qPrintable(component.errorString()));
    QScopedPointer<TrackedOwner> owner(qobject_cast<TrackedOwner *>(component.create()));
    QVERIFY(owner);
    QQuick3DObjectPrivate::get(owner.data())->refSceneManager(sceneManager);

    QHash<QByteArray, QByteArray> samplers;
    for (const auto &property : owner->extractProperties())
        samplers.insert(property.name, property.typeName);
    QCOMPARE(samplers.value("cube"), QByteArray("samplerCube"));
    QCOMPARE(samplers.value("plain"), QByteArray("sampler2D"));

    // Assigning and removing a cube map keeps the declaration.
    QQuick3DCubeMapTexture texture;
    QVERIFY(owner->setProperty("cube", QVariant::fromValue(&texture)));
    QVERIFY(owner->setProperty("cube", QVariant::fromValue<QQuick3DCubeMapTexture *>(nullptr)));
    for (const auto &property : owner->extractProperties()) {
        if (property.name == QByteArrayView("cube"))
            QCOMPARE(property.typeName, QByteArray("samplerCube"));
    }
}

void tst_QQuick3DShaderUtils::trackedSceneReferences_data()
{
    QTest::addColumn<QByteArray>("owner");
    QTest::newRow("tracked-owner") << QByteArray("tracked-owner");
    QTest::newRow("custom-material") << QByteArray("custom-material");
    QTest::newRow("effect") << QByteArray("effect");
}

template<typename T>
static void verifyTrackedSceneReferences()
{
    QQuick3DSceneManager firstManager;
    QQuick3DSceneManager secondManager;
    QQuick3DTexture firstTexture;
    QQuick3DTexture secondTexture;
    auto owner = std::make_unique<T>();
    QVERIFY(owner->setProperty("tex", QVariant::fromValue(&firstTexture)));
    owner->extractProperties();
    QCOMPARE(QQuick3DObjectPrivate::get(&firstTexture)->sceneRefCount, 0);

    auto *ownerPrivate = QQuick3DObjectPrivate::get(owner.get());
    ownerPrivate->refSceneManager(firstManager);
    QCOMPARE(QQuick3DObjectPrivate::get(&firstTexture)->sceneRefCount, 1);
    QCOMPARE(QQuick3DObjectPrivate::get(&firstTexture)->sceneManager, &firstManager);

    ownerPrivate->derefSceneManager();
    QCOMPARE(QQuick3DObjectPrivate::get(&firstTexture)->sceneRefCount, 0);
    QVERIFY(!QQuick3DObjectPrivate::get(&firstTexture)->sceneManager);

    ownerPrivate->refSceneManager(secondManager);
    QCOMPARE(QQuick3DObjectPrivate::get(&firstTexture)->sceneRefCount, 1);
    QCOMPARE(QQuick3DObjectPrivate::get(&firstTexture)->sceneManager, &secondManager);

    QVERIFY(owner->setProperty("tex", QVariant::fromValue(&secondTexture)));
    QCOMPARE(QQuick3DObjectPrivate::get(&firstTexture)->sceneRefCount, 0);
    QCOMPARE(QQuick3DObjectPrivate::get(&secondTexture)->sceneRefCount, 1);

    owner.reset();
    QCOMPARE(QQuick3DObjectPrivate::get(&secondTexture)->sceneRefCount, 0);
    QVERIFY(!QQuick3DObjectPrivate::get(&secondTexture)->sceneManager);
}

void tst_QQuick3DShaderUtils::trackedSceneReferences()
{
    QFETCH(QByteArray, owner);
    if (owner == "tracked-owner")
        verifyTrackedSceneReferences<TextureOwner>();
    else if (owner == "custom-material")
        verifyTrackedSceneReferences<ShaderMaterial>();
    else if (owner == "effect")
        verifyTrackedSceneReferences<ShaderEffect>();
    else
        QFAIL("Unknown owner type");
}

void tst_QQuick3DShaderUtils::unreferencedTextureIsNotDereferenced()
{
    QQuick3DSceneManager manager;
    QQuick3DTexture texture;
    QQuick3DObjectPrivate::get(&texture)->refSceneManager(manager);

    TextureOwner owner;
    QVERIFY(owner.setProperty("tex", QVariant::fromValue(&texture)));
    owner.extractProperties();
    QVERIFY(owner.setProperty("tex", QVariant::fromValue<QQuick3DTexture *>(nullptr)));
    // The tracker had no scene manager, so it must leave the existing reference alone.
    QCOMPARE(QQuick3DObjectPrivate::get(&texture)->sceneRefCount, 1);
    QCOMPARE(QQuick3DObjectPrivate::get(&texture)->sceneManager, &manager);
}

QTEST_MAIN(tst_QQuick3DShaderUtils)

#include "tst_qquick3dshaderutils.moc"
