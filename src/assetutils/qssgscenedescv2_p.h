// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGSCENEDESCRIPTION_V2_P_H
#define QSSGSCENEDESCRIPTION_V2_P_H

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

// The v2 scene description: a scene's nodes, resources and properties, held
// independently of any live object. A Component round-trips through CBOR on
// its own, and can be attached to a live QtQuick3D tree that it then keeps in
// sync in both directions.

#include <QtQuick3DAssetUtils/private/qtquick3dassetutilsglobal_p.h>

#include <QtCore/qbytearray.h>
#include <QtCore/qbytearraylist.h>
#include <QtCore/qhash.h>
#include <QtCore/qmap.h>
#include <QtCore/qmetaobject.h>
#include <QtCore/qpointer.h>
#include <QtCore/qset.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qurl.h>
#include <QtCore/qvariant.h>

#include <functional>
#include <memory>
#include <vector>

class tst_SceneDescV2;

QT_BEGIN_NAMESPACE

class QCborStreamReader;
class QCborStreamWriter;
class QIODevice;
class QQuick3DObject;

namespace QSSGSceneDescV2 {

class Object;
class Node;
class Component;
class SyncAgent;
class TemplateComponent;

// Which side wins when an Object is attached to a live QObject.
enum class AttachMode { PushDescToObject, AdoptObjectValues };

// How one property of an attached Object is synced; see
// Component::setSyncPolicy(). DescriptionOnly is for values that must not
// reach the live tree, such as an animation's running flag while an editor
// previews it. LiveTransient is for values something else drives for a
// while, such as properties a preview animates; the description keeps the
// value they rest at.
enum class SyncMode : quint8 {
    Full,            // both directions
    DescriptionOnly, // neither direction
    LiveTransient,   // description to live object only
};

// A stored property. The flags say how to interpret the value.
class Q_QUICK3DASSETUTILS_EXPORT Property
{
public:
    enum Flag : quint8 {
        NoFlag = 0x0,
        IsObjectRef = 0x1,     // m_value is a QByteArray id referencing another Object
        IsObjectRefList = 0x2, // m_value is a QByteArrayList of ids
        IsUrl = 0x4,           // m_value is a QUrl
        IsEnumFlag = 0x8,      // m_value is an int holding an enum/flag value
        // Declared by the object itself, as a CustomMaterial declares its
        // uniforms; a dynamic property on a live object that lacks it
        IsDeclared = 0x10,
    };
    Q_DECLARE_FLAGS(Flags, Flag)

    Property() = default;
    Property(const QByteArray &name, const QVariant &value, Flags flags = NoFlag)
        : m_name(name), m_value(value), m_flags(flags)
    {
    }

    QByteArray name() const { return m_name; }
    const QVariant &value() const { return m_value; }
    void setValue(const QVariant &value)
    {
        m_value = value;
        m_dirty = AllDirty;
    }

    Flags flags() const { return m_flags; }
    void setFlags(Flags flags) { m_flags = flags; }

    // Changed in the description but not yet written to the live object.
    bool isDirty() const { return m_dirty != 0; }
    void clearDirty() { m_dirty = 0; }

private:
    static constexpr quint8 AllDirty = 0xFF;

    QByteArray m_name;
    QVariant m_value;
    int m_metaPropIndex = -1; // cached index into the live object's QMetaObject
    Flags m_flags = NoFlag;
    quint8 m_dirty = AllDirty;

    friend class Object;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(Property::Flags)

// Maps QML element names to meta objects through the QML type registry,
// looking in the given module first and then in all modules. Without
// registered types nothing resolves; serialization does not need it.
class Q_QUICK3DASSETUTILS_EXPORT Factory
{
public:
    static const QMetaObject *resolveMetaObject(const QByteArray &typeName,
                                                const QByteArray &module = QByteArray());

    static QObject *create(const QByteArray &typeName, QObject *parent = nullptr,
                           const QByteArray &module = QByteArray());

    // Returns the nearest creatable, named type in the hierarchy; a composite
    // type resolves to its C++ base.
    static QByteArray resolveElementName(const QMetaObject *metaObject, QByteArray *module = nullptr);
};

// An Object is anything in a description: an element type name and a
// property bag.
// Behaviour follows from the type's meta object, not from subclasses.
class Q_QUICK3DASSETUTILS_EXPORT Object
{
public:
    // Importers are instantiated from importSource(), not from the type.
    enum class Kind : quint8 { Object, Node, Resource, Importer, ResourceImporter };

    explicit Object(const QByteArray &typeName, Kind kind = Kind::Object);
    virtual ~Object();

    Q_DISABLE_COPY(Object)

    QByteArray id() const { return m_id; }
    void setId(const QByteArray &id);

    QByteArray objectName() const { return m_objectName; }
    // Also sets the live object's objectName.
    void setObjectName(const QByteArray &name);

    QByteArray typeName() const { return m_typeName; }
    Kind kind() const { return m_kind; }
    bool isImporter() const { return m_kind == Kind::Importer || m_kind == Kind::ResourceImporter; }

    QUrl importSource() const { return m_importSource; }
    void setImportSource(const QUrl &source) { m_importSource = source; }

    // The type's module URI. Empty means QtQuick3D for export and any module
    // for resolution; attaching fills it in.
    QByteArray module() const { return m_module; }
    void setModule(const QByteArray &module) { m_module = module; }

    // The live object's while attached, otherwise the resolved type's; null
    // for a detached importer.
    const QMetaObject *metaObject() const;

    // Whether the property is worth mirroring into the description: writable,
    // and designable or declared in a QML document, but not a component
    // property, which holds a template.
    static bool isUserFacingProperty(const QMetaProperty &property);

    // A QVariantList for a value-list property is stored as the list type.
    Property *setProperty(const QByteArray &name, const QVariant &value, Property::Flags flags = Property::NoFlag);
    const Property *property(const QByteArray &name) const;
    Property *property(const QByteArray &name);
    const std::vector<Property> &properties() const { return m_properties; }

    bool pushProperty(const QByteArray &name);
    // Like pushProperty(), but also writes during a structural change; see
    // writeProperty().
    bool repushReference(const QByteArray &name);

    // Data for tools. It is serialized, but never written to a live object or
    // to QML.
    const QVariantMap &metadata() const { return m_metadata; }
    void setMetadata(const QVariantMap &metadata) { m_metadata = metadata; }

    // Owned objects live in one of the owner's list properties, as a
    // Timeline's KeyframeGroups do. Unlike references they are serialized and
    // cloned with the owner, and their live objects are QObject children of
    // the owner's, since types like KeyframeGroup find their container through
    // parent().
    using OwnedList = std::vector<std::unique_ptr<Object>>;
    Object *owner() const { return m_ownerObject; }
    QByteArray ownerListProperty() const { return m_ownerList; }
    QByteArrayList ownedListNames() const;
    const OwnedList &ownedObjects(const QByteArray &listProperty) const;
    Object *addOwned(const QByteArray &listProperty, std::unique_ptr<Object> object);
    Object *insertOwned(const QByteArray &listProperty, size_t index, std::unique_ptr<Object> object);
    // Returns std::numeric_limits<size_t>::max() when object is not owned by
    // this; there is no list to give the size of.
    size_t indexOfOwned(const Object *object) const;
    std::unique_ptr<Object> removeOwned(Object *object);
    // Visits them depth first, recursively.
    void forEachOwned(const std::function<void(Object *)> &visitor) const;

    // Templates are node trees held in QQmlComponent properties, such as a
    // ModelParticle3D's delegate. They belong to the holder like owned objects
    // but are not in the scene. While live, the template is instantiated once
    // as an editable prototype, and the property gets a component that
    // instantiates the description. Any change in the template replaces that
    // component, so the holder rebuilds what it made from the old one.
    QByteArrayList templateNames() const;
    Node *templateRoot(const QByteArray &property) const;
    // Destroys the previous template in property.
    Node *setTemplate(const QByteArray &property, std::unique_ptr<Node> root);
    std::unique_ptr<Node> takeTemplate(const QByteArray &property);
    // Returns null unless this is a node in a template.
    Object *templateHolder(QByteArray *property = nullptr) const;
    // Only properties whose class instantiates the component through the
    // virtual QQmlComponent::create() can take a template: the particle
    // delegates (ModelParticle3D, ModelBlendParticle3D and
    // ParticleModelShape3D), and any registered with
    // registerTemplateProperty(). setTemplate() refuses others.
    static bool isTemplateProperty(const QMetaProperty &property);
    static void registerTemplateProperty(const QByteArray &className, const QByteArray &property);
    QByteArrayList templateProperties() const;
    // Visits them depth first, with their owned objects and nested templates.
    void forEachTemplateObject(const std::function<void(Object *)> &visitor) const;

    // Returns a detached deep copy; ids are copied as they are.
    virtual std::unique_ptr<Object> cloneObject() const;

    // Lets readObject() create a subclass, such as KeyframeGroup, for a type.
    using TypeFactory = std::function<std::unique_ptr<Object>()>;
    static void registerType(const QByteArray &typeName, const QByteArray &module, TypeFactory factory);

    QObject *liveObject() const { return m_obj; }
    // Returns null while detached.
    Component *component() const { return m_component; }

    // Keeps this and live in sync until detach() or until live is destroyed.
    // Moving a live node to another parent from QML or JavaScript is not
    // mirrored: it reads as a removal, so the node leaves the description.
    // Use Node::takeChild() and addChild() to move one.
    void attach(QObject *live, Component *owner, AttachMode mode);
    virtual void detach();

    // Each object is one CBOR map; subclasses add keys through writeExtra().
    void write(QCborStreamWriter &writer) const;
    void read(QCborStreamReader &reader);

    // Creates the type's registered subclass, or makeDefault() without one.
    // The type must come before any other key but the id, name and module,
    // as write() puts it; otherwise the default class is used.
    static std::unique_ptr<Object> readObject(QCborStreamReader &reader,
                                              const std::function<std::unique_ptr<Object>()> &makeDefault);

protected:
    // readExtra() gets keys Object does not know; true if it read the value.
    virtual void writeExtra(QCborStreamWriter &writer) const { Q_UNUSED(writer); }
    virtual bool readExtra(const QString &key, QCborStreamReader &reader)
    {
        Q_UNUSED(key);
        Q_UNUSED(reader);
        return false;
    }

    // Writes state outside the property bag, after the properties.
    virtual void pushExtra() {}
    virtual bool observesProperty(const QMetaProperty &property) const
    {
        Q_UNUSED(property);
        return true;
    }

    void copyInto(Object &copy) const;
    bool readKey(const QString &key, QCborStreamReader &reader);

    // Shared by Node and Resource, which each pass their own importer kind.
    void writeImporterKeys(QCborStreamWriter &writer) const;
    bool readImporterKey(const QString &key, QCborStreamReader &reader, Kind importerKind);

    // Uses the engine of engineSource or of a QObject ancestor. After a
    // reload the document is loaded under a new url, since the engine caches
    // compiled documents by url.
    QObject *createImported(QObject *engineSource) const;

    void bindLive(QObject *live, Component *owner);
    void pushProperties();
    // refreshAliases rereads the other stored properties afterwards, in case
    // they alias the written one; a bulk push has nothing to reread yet.
    // ignoreSyncGuard writes during a structural change, which a reference
    // to an instance that just appeared or is about to go must do.
    void writeProperty(Property &p, bool refreshAliases = true, bool ignoreSyncGuard = false);
    void refreshStoredAliases(const Property &written);
    void adoptLiveValues();
    void startObserving();
    QVariant coerce(const Property &p, const QMetaProperty &mp) const;
    QVariant declaredValue(const Property &p) const;
    void pullProperty(const QMetaProperty &mp, bool notify);
    void handleLivePropertyChanged(int metaPropIndex);

    // Instantiation in stages, so that a QQmlParserStatus outside QtQuick3D
    // gets classBegin() on creation and componentComplete() after its owned
    // objects, as the QML engine would do. An object the engine created
    // (created is false) is complete already.
    void bindCreated(QObject *live, Component *owner, bool created = true);
    void createOwnedLive(Component *owner);
    void pushLiveTree();
    void completeLiveTree();
    void observeLiveTree();
    void rebuildLiveList(const QByteArray &listProperty);
    // Whether the live object is completed after the node tree; see
    // bindCreated().
    bool isDeferredLive() const;

    QByteArray m_id;
    QByteArray m_objectName;
    QByteArray m_typeName;
    QByteArray m_module;
    Kind m_kind = Kind::Object;
    QUrl m_importSource;
    int m_reloadCount = 0; // transient; see createImported()
    mutable const QMetaObject *m_metaObject = nullptr;
    mutable bool m_metaObjectResolved = false;
    QPointer<QObject> m_obj; // live object, null when detached
    QObject *m_liveKey = nullptr; // what m_obj was registered under, see detach()
    Component *m_component = nullptr;
    // The Component whose id index holds this object, live or not; kept by
    // Component::indexObject(), unindexObject() and rebuildIndex(). An object
    // taken out of a document stays bound to its live object, so the binding
    // says nothing about which index, if any, holds it.
    Component *m_document = nullptr;
    Component *indexOwner() const { return m_document; }
    std::unique_ptr<SyncAgent> m_agent;
    std::vector<Property> m_properties;
    QVariantMap m_metadata;

    struct OwnedSlot
    {
        QByteArray listProperty;
        OwnedList objects;
    };
    std::vector<OwnedSlot> m_owned;
    Object *m_ownerObject = nullptr;
    QByteArray m_ownerList;
    bool m_classBegun = false; // classBegin() called, componentComplete() pending

    struct TemplateSlot
    {
        QByteArray property;
        std::unique_ptr<Node> root;
        bool ready = false; // the prototype is made and the property has its component
    };
    std::vector<TemplateSlot> m_templates;
    // Only a template's root has these set.
    Object *m_templateHolder = nullptr;
    QByteArray m_templateProperty;
    void createTemplatesLive();
    void destroyTemplateLive(TemplateSlot &slot);
    void writeTemplateComponent(const QByteArray &property);
    // Called on any object in a template when it changes.
    void templateChanged();

    friend class Component;
    friend class SyncAgent;
    friend class Node;
    friend class Resource;
    friend class TemplateComponent;
};

// A Resource is a material, texture or other object outside the node tree.
class Q_QUICK3DASSETUTILS_EXPORT Resource : public Object
{
public:
    explicit Resource(const QByteArray &typeName, Kind kind = Kind::Resource) : Object(typeName, kind) {}

    std::unique_ptr<Object> cloneObject() const override;

    // Replaces the live object with a new instance of importSource() and
    // points the references at it. When loading fails there is no live
    // object, and references are null, until a reload succeeds.
    bool reloadImport();

protected:
    void writeExtra(QCborStreamWriter &writer) const override;
    bool readExtra(const QString &key, QCborStreamReader &reader) override;

private:
    Component *m_owner = nullptr;

    friend class Component;
};

// A Node is an object in the node tree. It owns its children.
class Q_QUICK3DASSETUTILS_EXPORT Node : public Object
{
public:
    using ChildList = std::vector<std::unique_ptr<Node>>;

    explicit Node(const QByteArray &typeName, Kind kind = Kind::Node);

    Node *parent() const { return m_parent; }
    const ChildList &children() const { return m_children; }

    // When live, the child is instantiated, or reparented if it is live.
    Node *addChild(std::unique_ptr<Node> child);
    Node *insertChild(size_t index, std::unique_ptr<Node> child);
    // Returns children().size() when child is not a child.
    size_t indexOfChild(const Node *child) const;

    // Ids are copied as they are; make them unique before adding the copy to
    // the same Component.
    std::unique_ptr<Node> clone() const;
    std::unique_ptr<Object> cloneObject() const override { return clone(); }

    // Destroys the subtree's live objects; addChild() makes them again.
    std::unique_ptr<Node> removeChild(Node *child);
    // Leaves the live tree alone, for moving a node to another parent.
    std::unique_ptr<Node> takeChild(Node *child);

    void detach() override;

    // Whether an importer's document is a 2D Item. Stored, so exporters know
    // without a live tree. The live object is then a Node holding the item.
    bool imports2D() const { return m_imports2D; }
    void setImports2D(bool on) { m_imports2D = on; }

    // For a live asset importer: the description the asset importer built.
    const Component *importedComponent() const;
    // Asset importer options, such as "globalScale"; unused for QML documents.
    QVariantMap importOptions() const { return m_importOptions; }
    void setImportOptions(const QVariantMap &options) { m_importOptions = options; }

    // Replaces the live object with a new instance of importSource(), with
    // the children instantiated under it. When loading fails there is no
    // live object until a reload succeeds.
    bool reloadImport();

protected:
    void writeExtra(QCborStreamWriter &writer) const override;
    bool readExtra(const QString &key, QCborStreamReader &reader) override;

private:
    void handleLiveChildAdded(QQuick3DObject *child);
    void handleLiveChildRemoved(QQuick3DObject *child);

    // Binds the whole subtree before pushing, so references inside it resolve.
    void createAndBindSubtree(QQuick3DObject *parentItem, Component *owner);
    void pushAndObserveSubtree();
    QObject *createImportedLive(QQuick3DObject *parentItem, Component *owner);
    QObject *createImportedAsset(QQuick3DObject *parentItem, Component *owner);

    Node *m_parent = nullptr;
    ChildList m_children;
    bool m_imports2D = false;
    QPointer<QObject> m_importedHolder; // owns importedComponent()
    QVariantMap m_importOptions;

    friend class Object;
    friend class Component;
    friend class SyncAgent;
    friend class TemplateComponent;
};

// An Importer is a node instantiated from a document, such as a QML file or a
// glTF scene.
// The description holds the source and the properties set on top of it; the
// document's own children are not mirrored. After a CBOR round trip an
// importer is a plain Node, so test kind(), not the C++ type.
class Q_QUICK3DASSETUTILS_EXPORT Importer : public Node
{
public:
    explicit Importer(const QUrl &source, const QByteArray &typeName = QByteArrayLiteral("Importer"));

    QUrl source() const { return importSource(); }
    void setSource(const QUrl &source) { setImportSource(source); }
};

class Q_QUICK3DASSETUTILS_EXPORT QmlImporter : public Importer
{
public:
    explicit QmlImporter(const QUrl &source) : Importer(source, QByteArrayLiteral("QmlImporter")) {}
};

class Q_QUICK3DASSETUTILS_EXPORT AssetImporter : public Importer
{
public:
    explicit AssetImporter(const QUrl &source) : Importer(source, QByteArrayLiteral("AssetImporter")) {}
};

// Returns true for anything but a .qml file.
Q_QUICK3DASSETUTILS_EXPORT bool isAssetSource(const QUrl &source);

// A ResourceImporter is a resource instantiated from a QML document; see
// Importer.
class Q_QUICK3DASSETUTILS_EXPORT ResourceImporter : public Resource
{
public:
    explicit ResourceImporter(const QUrl &source, const QByteArray &typeName = QByteArrayLiteral("ResourceImporter"));

    QUrl source() const { return importSource(); }
    void setSource(const QUrl &source) { setImportSource(source); }
};

class Q_QUICK3DASSETUTILS_EXPORT QmlResourceImporter : public ResourceImporter
{
public:
    explicit QmlResourceImporter(const QUrl &source) : ResourceImporter(source, QByteArrayLiteral("QmlResourceImporter")) {}
};

// A Component is a whole description. It owns the roots, resources and
// custom objects, and resolves references through its id index.
class Q_QUICK3DASSETUTILS_EXPORT Component
{
public:
    Component();
    ~Component();

    Q_DISABLE_COPY(Component)

    Node *addRoot(std::unique_ptr<Node> node);
    Resource *addResource(std::unique_ptr<Resource> resource);
    // Also instantiates the resource when there is a live tree.
    Resource *addResourceLive(std::unique_ptr<Resource> resource);
    Object *addCustomObject(std::unique_ptr<Object> object);

    // Destroys the live objects. References to a removed resource stay; see
    // clearReferencesTo().
    std::unique_ptr<Node> removeRoot(Node *root);
    std::unique_ptr<Resource> removeResource(Resource *resource);

    // Returns the number of properties changed.
    int clearReferencesTo(const QByteArray &id);

    // Points live references at id's current instance. The Component does
    // this itself whenever it creates or destroys a live object, so callers
    // rarely need to. Returns the number of properties written.
    int repushReferencesTo(const QByteArray &id);
    int repushReferencesTo(const QSet<QByteArray> &ids);

    // The visit includes owned objects and templates.
    void forEachObject(const std::function<void(Object *)> &visitor) const;

    // Returns null without a live tree.
    QQuick3DObject *liveSceneParent() const;

    const std::vector<Node *> &roots() const { return m_roots; }
    const std::vector<Resource *> &resources() const { return m_resources; }
    const std::vector<Object *> &customObjects() const { return m_customObjects; }

    // Payloads are files the document carries, such as meshes and images,
    // named by relative path and referenced through payloadUrl(). Live
    // objects get a URL the renderer can load instead. New data reaches a
    // live object when its property is pushed again; the old version is
    // released once no live property holds it.
    bool setPayload(const QString &name, const QByteArray &data);
    QByteArray payload(const QString &name) const { return m_payloads.value(name); }
    bool hasPayload(const QString &name) const { return m_payloads.contains(name); }
    QStringList payloadNames() const { return m_payloads.keys(); }
    bool removePayload(const QString &name);

    static QUrl payloadUrl(const QString &name);
    static bool isPayloadUrl(const QUrl &url);
    static QString payloadName(const QUrl &url);
    // Whether name is a relative path that cannot leave its directory and
    // holds nothing that changes its meaning in a URL ('#', '?', '%', ':')
    // or that Windows does not allow in a file name.
    static bool isValidPayloadName(const QString &name);

    QUrl livePayloadUrl(const QString &name);
    QUrl payloadUrlForLive(const QUrl &liveUrl) const;
    // Also writes the rest of name's folder, so relative paths in it resolve,
    // as a new copy each time; releaseLivePayloadFolder() removes it.
    QUrl livePayloadFolderUrl(const QString &name);
    void releaseLivePayloadFolder(const QUrl &liveUrl);
    // The payloads in name's folder and below it; for a payload at the top
    // level, the other top level ones.
    QStringList payloadFolder(const QString &name) const;

    // Adding, inserting, removing and taking objects, and setId(), keep the
    // index, live or not. A rebuild is needed after addCustomObject(), after
    // QML adds children to a live tree, and to bring back an id a removed or
    // renamed duplicate shadowed: until then the object indexed last under
    // an id has it, and a rebuild gives it to the roots over the resources.
    void rebuildIndex();
    Object *objectById(const QByteArray &id) const;

    Object *resolveReference(const Property &property) const;

    // URLs below baseUrl are stored relative to it, so a document can move
    // together with the files next to it.
    QByteArray toCbor(const QUrl &baseUrl = QUrl()) const;
    bool toCbor(QIODevice *device, const QUrl &baseUrl = QUrl()) const;
    static std::unique_ptr<Component> fromCbor(const QByteArray &data, const QUrl &baseUrl = QUrl());
    static std::unique_ptr<Component> fromCbor(QIODevice *device, const QUrl &baseUrl = QUrl());

    // Version 3 added owned objects, object metadata and specialized types
    // (keyframe groups), version 4 payloads, version 5 templates; version 2
    // documents are still read.
    static constexpr int formatVersion = 5;
    static constexpr int oldestReadableFormatVersion = 2;

    // Returns the first root's live object.
    QQuick3DObject *createLiveTree(QQuick3DObject *sceneParent);

    Object *objectByLive(QObject *live) const;
    void registerLive(QObject *live, Object *object);
    void unregisterLive(QObject *live, Object *object);

    // Called when a live change reaches the description; oldValue is invalid
    // if the property was not set.
    using PropertyChangedCallback = std::function<void(Object *, const QByteArray &, const QVariant &oldValue)>;
    void setPropertyChangedCallback(PropertyChangedCallback callback) { m_propertyChanged = std::move(callback); }
    void notifyPropertyChanged(Object *object, const QByteArray &name, const QVariant &oldValue);

    // Turned off by users that never read changes back, such as the runtime
    // loader, to save the connections. Set before createLiveTree().
    void setObservingLive(bool observing) { m_observingLive = observing; }
    bool isObservingLive() const { return m_observingLive; }

    // Drops the bytes of the payloads, keeping what the live objects were
    // given for them (registered meshes, files). For users that only
    // instantiate a description, such as the runtime loader, so a mesh is not
    // held twice. The payloads keep their names but are empty afterwards, so
    // the description can no longer be saved or exported.
    void dropPayloadData();

    // Called on every sync in either direction, so it must be cheap.
    using SyncPolicy = std::function<SyncMode(const Object *, const QByteArray &)>;
    void setSyncPolicy(SyncPolicy policy) { m_syncPolicy = std::move(policy); }
    SyncMode syncMode(const Object *object, const QByteArray &property) const
    {
        return m_syncPolicy ? m_syncPolicy(object, property) : SyncMode::Full;
    }

    // Called before the overrides are pushed, so a consumer can, for
    // instance, stop the animations the document starts.
    using ImportInstantiatedCallback = std::function<void(Object *importer, QObject *live)>;
    void setImportInstantiatedCallback(ImportInstantiatedCallback callback)
    {
        m_importInstantiated = std::move(callback);
    }
    void notifyImportInstantiated(Object *importer, QObject *live) const;

    // Both include the node subtree, owned objects and templates.
    void indexObject(Object *object);
    void unindexObject(Object *object);

private:
    // Record which payload versions live properties hold.
    void holdLivePayload(const Object *object, const Property &property);
    void holdLiveUrl(const Object *object, const QByteArray &property, const QUrl &liveUrl);
    void releaseLivePayloads(const Object *object);

    QObject *createResourceLive(Resource *resource, QQuick3DObject *sceneParent) const;
    void instantiateResource(Resource *resource, QQuick3DObject *sceneParent);

    std::vector<std::unique_ptr<Node>> m_rootStorage;
    std::vector<std::unique_ptr<Resource>> m_resourceStorage;
    std::vector<std::unique_ptr<Object>> m_customStorage;

    std::vector<Node *> m_roots;
    std::vector<Resource *> m_resources;
    std::vector<Object *> m_customObjects;

    // Sorted, so that the output is deterministic.
    QMap<QString, QByteArray> m_payloads;
    struct LivePayloads;
    std::unique_ptr<LivePayloads> m_livePayloads;

    QHash<QByteArray, Object *> m_byId;
    // While a template instance is made, its own objects, which share the
    // prototype's ids; innermost last.
    std::vector<const QHash<QByteArray, Object *> *> m_idScopes;
    QHash<QObject *, Object *> m_byLive;
    PropertyChangedCallback m_propertyChanged;
    SyncPolicy m_syncPolicy;
    bool m_observingLive = true;
    ImportInstantiatedCallback m_importInstantiated;
    // They instantiate from this description, so they must not outlive it.
    QList<QPointer<TemplateComponent>> m_templateComponents;

    friend class Object;
    friend class TemplateComponent;
    friend class ::tst_SceneDescV2; // checks m_byLive, which no lookup can show
};

// Returns the non-empty ids of object and of everything indexObject() would
// index.
Q_QUICK3DASSETUTILS_EXPORT QSet<QByteArray> collectIds(const Object *object);

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_P_H
