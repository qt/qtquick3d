// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "qssgscenedescv2edit_p.h"
#include "qssgscenedescv2_p.h"
#include "qssgscenedescv2keyframes_p.h"
#include "qssgscenedescv2names_p.h"

#include <QtCore/qdir.h>
#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qjsonarray.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qloggingcategory.h>
#include <QtCore/qmetaobject.h>
#include <QtCore/qset.h>
#include <QtGui/qcolor.h>
#include <QtGui/qquaternion.h>
#include <QtGui/qvector2d.h>
#include <QtGui/qvector3d.h>
#include <QtGui/qvector4d.h>
#include <QtQuick3D/private/qquick3dabstractlight_p.h>
#include <QtQuick3D/private/qquick3dcamera_p.h>
#include <QtQuick3D/private/qquick3dmaterial_p.h>
#include <QtQuick3D/private/qquick3dtexture_p.h>
#include <QtQuick3DAssetImport/private/qssgassetimportmanager_p.h>

#include <algorithm>

QT_BEGIN_NAMESPACE

using namespace Qt::StringLiterals;

Q_STATIC_LOGGING_CATEGORY(lcSceneDescV2Edit, "qt.quick3d.assetutils.scenedescv2.edit")

namespace QSSGSceneDescV2 {

namespace {

constexpr auto kReferenceImageFiles = "referenceImageFiles"_L1;

// Where the files an edit names are, and whether a texture refers to its
// image file rather than carrying it.
struct Files
{
    QString sourceDir;
    bool referenceImageFiles = false;
};

bool inherits(const Object &object, const QMetaObject &base)
{
    const QMetaObject *mo = object.metaObject();
    return mo && mo->inherits(&base);
}

bool isCategory(const Object &object, QByteArrayView category)
{
    if (category == "Transform")
        return object.typeName() == "Node";
    if (category == "Camera")
        return inherits(object, QQuick3DCamera::staticMetaObject);
    if (category == "Light")
        return inherits(object, QQuick3DAbstractLight::staticMetaObject);
    if (category == "Material")
        return inherits(object, QQuick3DMaterial::staticMetaObject);
    if (category == "Texture")
        return inherits(object, QQuick3DTexture::staticMetaObject);
    // Model, Skin, Skeleton, Joint and MorphTarget are their own type. A
    // mesh is data rather than an object, so it cannot be edited.
    return object.typeName() == category;
}

Node *findNode(Node &node, QByteArrayView name, QByteArrayView category)
{
    if (node.objectName() == name && isCategory(node, category))
        return &node;
    for (const std::unique_ptr<Node> &child : node.children()) {
        if (Node *found = findNode(*child, name, category))
            return found;
    }
    return nullptr;
}

Node *findNode(const Component &component, QByteArrayView name, QByteArrayView category)
{
    if (name.isEmpty())
        return nullptr;
    for (Node *root : component.roots()) {
        if (Node *found = findNode(*root, name, category))
            return found;
    }
    return nullptr;
}

Resource *findResource(const Component &component, QByteArrayView name, QByteArrayView category)
{
    if (name.isEmpty())
        return nullptr;
    for (Resource *resource : component.resources()) {
        if (resource->objectName() == name && isCategory(*resource, category))
            return resource;
    }
    return nullptr;
}

// {"<category>": "<name>"}
Object *objectFromJson(const Component &component, const QJsonObject &reference)
{
    if (reference.isEmpty())
        return nullptr;
    const QByteArray category = reference.constBegin().key().toUtf8();
    const QByteArray name = reference.constBegin().value().toString().toUtf8();
    if (Resource *resource = findResource(component, name, category))
        return resource;
    return findNode(component, name, category);
}

QByteArray uniqueId(const Component &component, const QString &name)
{
    QByteArray base = qmlId(name).toUtf8();
    if (base.isEmpty())
        base = QByteArrayLiteral("object");
    QByteArray id = base;
    for (int n = 1; component.objectById(id); ++n)
        id = base + QByteArray::number(n);
    return id;
}

QString uniquePayloadName(const Component &component, const QString &name)
{
    QSet<QString> taken;
    for (const QString &existing : component.payloadNames())
        taken.insert(existing.toLower());
    const QFileInfo info(name);
    QString candidate = name;
    for (int n = 1; taken.contains(candidate.toLower()); ++n) {
        candidate = info.path() + u'/' + info.completeBaseName() + QString::number(n)
                + (info.suffix().isEmpty() ? QString() : u'.' + info.suffix());
    }
    return candidate;
}

QVariant vectorFromJson(const QJsonArray &array, QMetaType type)
{
    QList<float> v;
    for (const QJsonValue &value : array) {
        if (!value.isDouble())
            return QVariant();
        v.append(float(value.toDouble()));
    }
    switch (type.id()) {
    case QMetaType::QVector2D:
        return v.size() == 2 ? QVariant(QVector2D(v[0], v[1])) : QVariant();
    case QMetaType::QVector3D:
        return v.size() == 3 ? QVariant(QVector3D(v[0], v[1], v[2])) : QVariant();
    case QMetaType::QVector4D:
        return v.size() == 4 ? QVariant(QVector4D(v[0], v[1], v[2], v[3])) : QVariant();
    case QMetaType::QQuaternion:
        // As Qt.quaternion() takes them
        return v.size() == 4 ? QVariant(QQuaternion(v[0], v[1], v[2], v[3])) : QVariant();
    case QMetaType::QColor:
        if (v.size() == 3 || v.size() == 4)
            return QColor::fromRgbF(v[0], v[1], v[2], v.size() == 4 ? v[3] : 1.0f);
        return QVariant();
    default:
        return QVariant();
    }
}

void setProperty(Component &component, Object &object, const QString &propertyName, const QJsonValue &json,
                 const Files &files)
{
    const QByteArray name = propertyName.toUtf8();
    const QMetaObject *mo = object.metaObject();
    const int index = mo ? mo->indexOfProperty(name.constData()) : -1;
    const QMetaProperty mp = index >= 0 ? mo->property(index) : QMetaProperty();

    QVariant value;
    Property::Flags flags = Property::NoFlag;
    if (json.isArray()) {
        if (mp.isValid())
            value = vectorFromJson(json.toArray(), mp.metaType());
        if (!value.isValid()) {
            QByteArrayList ids;
            for (const QJsonValue &element : json.toArray()) {
                if (const Object *target = objectFromJson(component, element.toObject()))
                    ids.append(target->id());
                else
                    qCWarning(lcSceneDescV2Edit) << "Could not find node for" << element;
            }
            value = QVariant::fromValue(ids);
            flags = Property::IsObjectRefList;
        }
    } else if (json.isObject()) {
        const QJsonObject reference = json.toObject();
        if (reference.contains(u"url")) {
            const QString path = reference.value(u"url").toString();
            const QString file = QFileInfo(path).isRelative() && !files.sourceDir.isEmpty()
                    ? QDir(files.sourceDir).filePath(path)
                    : path;
            QFile data(file);
            const QFileInfo info(file);
            const QString payload = uniquePayloadName(
                    component, "maps/"_L1 + payloadFileName(info.completeBaseName(), info.suffix()));
            if (inherits(object, QQuick3DTexture::staticMetaObject) && !files.referenceImageFiles
                && data.open(QIODevice::ReadOnly) && component.setPayload(payload, data.readAll())) {
                value = Component::payloadUrl(payload);
            } else {
                value = info.exists() ? fileUrl(info.absoluteFilePath()) : QUrl(path);
            }
            flags = Property::IsUrl;
        } else {
            const Object *target = objectFromJson(component, reference);
            if (!target)
                qCWarning(lcSceneDescV2Edit) << "Could not find node for" << reference;
            value = target ? target->id() : QByteArray();
            flags = Property::IsObjectRef;
        }
    } else {
        value = json.toVariant();
        if (mp.isValid() && mp.isEnumType()) {
            bool ok = false;
            int key = value.toInt(&ok);
            if (!ok) {
                const QByteArray text = value.toString().toUtf8();
                const QByteArray keyName = text.mid(text.lastIndexOf('.') + 1);
                key = mp.isFlagType() ? mp.enumerator().keysToValue(keyName.constData(), &ok)
                                      : mp.enumerator().keyToValue(keyName.constData(), &ok);
            }
            if (!ok) {
                qCWarning(lcSceneDescV2Edit) << "No value" << value << "for" << propertyName;
                return;
            }
            value = key;
            flags = Property::IsEnumFlag;
        } else if (mp.isValid() && value.metaType() != mp.metaType() && value.canConvert(mp.metaType())) {
            value.convert(mp.metaType());
        }
    }
    object.setProperty(name, value, flags);
}

bool isReservedKey(QStringView key)
{
    return key == u"name" || key == u"type" || key == u"comment" || key == u"command";
}

void setProperties(Component &component, Object &object, const QJsonObject &properties, const Files &files)
{
    for (auto it = properties.constBegin(); it != properties.constEnd(); ++it) {
        if (!isReservedKey(it.key()))
            setProperty(component, object, it.key(), it.value(), files);
    }
}

void replaceReferences(Component &component, const QByteArray &from, const QByteArray &to)
{
    component.forEachObject([&](Object *object) {
        QList<std::pair<QByteArray, Property>> updates;
        for (const Property &property : object->properties()) {
            if (property.flags().testFlag(Property::IsObjectRef) && property.value().toByteArray() == from) {
                updates.append({ property.name(), Property(property.name(), to, property.flags()) });
            } else if (property.flags().testFlag(Property::IsObjectRefList)) {
                QByteArrayList ids = property.value().value<QByteArrayList>();
                if (ids.contains(from)) {
                    std::replace(ids.begin(), ids.end(), from, to);
                    updates.append({ property.name(),
                                     Property(property.name(), QVariant::fromValue(ids), property.flags()) });
                }
            }
        }
        for (const auto &[name, property] : std::as_const(updates))
            object->setProperty(name, property.value(), property.flags());

        // A model's material variants name their materials by id too.
        QVariantMap metadata = object->metadata();
        const auto variantsIt = metadata.find(QStringLiteral("variantMaterials"));
        if (variantsIt == metadata.end())
            return;
        const QString fromId = QString::fromUtf8(from);
        QVariantMap variants = variantsIt->toMap();
        bool changed = false;
        for (QVariant &materials : variants) {
            QStringList ids = materials.toStringList();
            if (ids.contains(fromId)) {
                std::replace(ids.begin(), ids.end(), fromId, QString::fromUtf8(to));
                materials = ids;
                changed = true;
            }
        }
        if (changed) {
            *variantsIt = variants;
            object->setMetadata(metadata);
        }
    });
}

void addResource(Component &component, const QJsonObject &addition, const Files &files)
{
    const QString name = addition.value(u"name").toString();
    QByteArray typeName = addition.value(u"type").toString().toUtf8();
    if (name.isEmpty() || typeName.isEmpty()) {
        qCWarning(lcSceneDescV2Edit, "Can't create node without name or type");
        return;
    }
    const QByteArray category = typeName == "Texture" ? QByteArrayLiteral("Texture") : QByteArrayLiteral("Material");
    if (typeName == "Material") {
        const bool isSpecGlossy = addition.contains(u"albedoColor") || addition.contains(u"albedoMap")
                || addition.contains(u"glossinessMap") || addition.contains(u"glossiness");
        typeName = isSpecGlossy ? QByteArrayLiteral("SpecularGlossyMaterial") : QByteArrayLiteral("PrincipledMaterial");
    }
    if (typeName != "PrincipledMaterial" && typeName != "SpecularGlossyMaterial" && typeName != "Texture") {
        qCWarning(lcSceneDescV2Edit) << "Not supported. Don't know how to create" << typeName;
        return;
    }

    Resource *previous = findResource(component, name.toUtf8(), category);
    auto resource = std::make_unique<Resource>(typeName);
    resource->setId(uniqueId(component, name));
    resource->setObjectName(name.toUtf8());
    Resource *added = component.addResource(std::move(resource));
    component.indexObject(added);
    setProperties(component, *added, addition, files);
    if (previous) {
        replaceReferences(component, previous->id(), added->id());
        component.removeResource(previous);
    }
}

// The ids an object's properties refer to.
QByteArrayList referencedIds(const Object &object)
{
    QByteArrayList result;
    for (const Property &property : object.properties()) {
        if (property.flags().testFlag(Property::IsObjectRef))
            result.append(property.value().toByteArray());
        else if (property.flags().testFlag(Property::IsObjectRefList))
            result.append(property.value().value<QByteArrayList>());
    }
    return result;
}

void collectReferences(const Node &node, QSet<QByteArray> &references)
{
    for (const QByteArray &id : referencedIds(node))
        references.insert(id);
    for (const std::unique_ptr<Node> &child : node.children())
        collectReferences(*child, references);
}

void collectIds(const Node &node, QSet<QByteArray> &ids)
{
    ids.insert(node.id());
    for (const std::unique_ptr<Node> &child : node.children())
        collectIds(*child, ids);
}

void deleteNode(Component &component, const QJsonObject &deletion)
{
    const QByteArray name = deletion.value(u"name").toString().toUtf8();
    const QByteArray category = deletion.value(u"type").toString().toUtf8();
    Node *node = findNode(component, name, category);
    if (!node)
        return;
    Node *parent = node->parent();
    if (!parent) {
        qCWarning(lcSceneDescV2Edit, "Delete: could not find parent for node");
        return;
    }
    QSet<QByteArray> ids;
    collectIds(*node, ids);
    QSet<QByteArray> usedByDeleted;
    collectReferences(*node, usedByDeleted);
    parent->removeChild(node);

    // A skin needs every one of its joints: without one, the joints, the
    // inverse bind poses and the vertex joint indices are out of step. So a
    // skin that loses a joint goes, as the importer drops a skin it cannot
    // complete, and its models are no longer skinned. Skins and morph
    // targets only the deleted models used go too; they are resources, not
    // part of the subtree.
    // An animation does not keep what it animates: the weight channels of a
    // morph target only the deleted models used go with it, below.
    QSet<QByteArray> stillUsed;
    component.forEachObject([&stillUsed](Object *object) {
        if (dynamic_cast<KeyframeGroup *>(object))
            return;
        for (const QByteArray &id : referencedIds(*object))
            stillUsed.insert(id);
    });
    QList<Resource *> dropped;
    for (Resource *resource : component.resources()) {
        const bool isSkin = resource->typeName() == "Skin";
        if (!isSkin && resource->typeName() != "MorphTarget")
            continue;
        if (usedByDeleted.contains(resource->id()) && !stillUsed.contains(resource->id())) {
            dropped.append(resource);
            continue;
        }
        if (!isSkin)
            continue;
        const Property *joints = resource->property("joints");
        const QByteArrayList jointIds = joints ? joints->value().value<QByteArrayList>() : QByteArrayList();
        if (std::any_of(jointIds.cbegin(), jointIds.cend(), [&ids](const QByteArray &id) { return ids.contains(id); })) {
            qCWarning(lcSceneDescV2Edit, "Delete: skin '%s' loses a joint; its models are no longer skinned",
                      resource->id().constData());
            dropped.append(resource);
        }
    }
    for (Resource *resource : std::as_const(dropped)) {
        ids.insert(resource->id());
        component.removeResource(resource);
    }

    // Animations of what is gone go with it.
    QList<Object *> groups;
    component.forEachObject([&](Object *object) {
        if (auto *group = dynamic_cast<KeyframeGroup *>(object); group && ids.contains(group->targetId()))
            groups.append(group);
    });
    for (Object *group : std::as_const(groups)) {
        if (Object *owner = group->owner())
            owner->removeOwned(group);
    }
    component.rebuildIndex();
    for (const QByteArray &id : std::as_const(ids))
        component.clearReferencesTo(id);
}

// Drops the payloads that what is left no longer refers to, such as the
// mesh data of deleted models.
void removeUnusedPayloads(Component &component)
{
    QSet<QString> used;
    component.forEachObject([&used](Object *object) {
        for (const Property &property : object->properties()) {
            if (property.flags().testFlag(Property::IsUrl) && Component::isPayloadUrl(property.value().toUrl()))
                used.insert(Component::payloadName(property.value().toUrl()));
        }
    });
    for (const QString &name : component.payloadNames()) {
        if (!used.contains(name))
            component.removePayload(name);
    }
}

} // namespace

bool referencesImageFiles(const QJsonObject &options)
{
    // Inside the "options" object when there is one, as balsam passes them
    const QJsonObject scope = options.contains(u"options") ? options.value(u"options").toObject() : options;
    const QJsonValue value = scope.value(kReferenceImageFiles);
    return (value.isObject() ? value.toObject().value(u"value") : value).toBool();
}

QJsonObject setReferencesImageFiles(QJsonObject options, bool on)
{
    QJsonObject scope = options.contains(u"options") ? options.value(u"options").toObject() : options;
    if (on)
        scope.insert(kReferenceImageFiles, QJsonObject{ { u"value"_s, true } });
    else
        scope.remove(kReferenceImageFiles);
    if (!options.contains(u"options"))
        return scope;
    options.insert(u"options"_s, scope);
    return options;
}

QJsonObject assetImportOptions(const QString &file, const QVariantMap &values)
{
    QSSGAssetImportManager importManager;
    QJsonObject options = importManager.getOptionsForFile(file);
    if (values.isEmpty())
        return options;
    // The values go next to their descriptions, where the importer reads them
    QJsonObject named = options.value(u"options").toObject();
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        QJsonObject option = named.value(it.key()).toObject();
        option.insert(u"value"_s, QJsonValue::fromVariant(it.value()));
        named.insert(it.key(), option);
    }
    options.insert(u"options"_s, named);
    return options;
}

QUrl fileUrl(const QString &path)
{
    // A resource path (":/...") is not a valid URL of any kind
    if (path.startsWith(u':')) {
        QUrl url;
        url.setScheme(u"qrc"_s);
        url.setPath(path.mid(1));
        return url;
    }
    return QUrl::fromLocalFile(path);
}

void applyEdit(Component &component, const QJsonObject &changes, const QString &sourceDir)
{
    const QJsonArray editList = changes.value(u"editList").toArray();
    if (editList.isEmpty())
        return;
    component.rebuildIndex();
    const Files files{ sourceDir, referencesImageFiles(changes) };

    // The additions go first, since the edits may refer to them.
    for (const QJsonValue &edit : editList) {
        const QJsonObject entry = edit.toObject();
        if (entry.value(u"command").toString() == u"add")
            addResource(component, entry, files);
    }

    bool deleted = false;
    for (const QJsonValue &edit : editList) {
        const QJsonObject entry = edit.toObject();
        const QString command = entry.value(u"command").toString(QStringLiteral("edit"));
        if (command == u"edit") {
            const QByteArray name = entry.value(u"name").toString().toUtf8();
            const QByteArray category = entry.value(u"type").toString().toUtf8();
            Object *object = findNode(component, name, category);
            if (!object)
                object = findResource(component, name, category);
            if (object)
                setProperties(component, *object, entry, files);
        } else if (command == u"delete") {
            deleteNode(component, entry);
            deleted = true;
        }
    }
    if (deleted)
        removeUnusedPayloads(component);
}

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE
