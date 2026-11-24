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
#include <QtQuick3DRuntimeRender/private/qssgrenderimage_p.h>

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
    void nullSubclassTypedTextureProperty();
    void nullTextureInputIsExposedAndWatched();
    void droppedEntryIsReinsertedInOrder();
    void trackedSceneReferences_data();
    void trackedSceneReferences();
    void unreferencedTextureIsNotDereferenced();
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
