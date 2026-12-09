// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#pragma once

#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2names_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2keyframes_p.h>
#include <QtQuick3DGltf/private/qssggltfdocument_p.h>
#include <QtQuick3DUtils/private/qssgmesh_p.h>

#include <QtCore/qfileinfo.h>
#include <QtCore/qhash.h>
#include <QtCore/qjsonobject.h>

#include <type_traits>

QT_BEGIN_NAMESPACE

struct GltfMorphTargetInfo
{
    int count = 0;
    bool hasPositions = false;
    bool hasNormals = false;
    bool hasTangents = false;
};

// Converts a QSSGGltfDocument into a v2 scene description
class GltfSceneConverter
{
public:
    struct Options
    {
        bool designStudioWorkarounds = false;
        bool joinIdenticalVertices = true;
        bool useFloatJointIndices = false;
        bool generateSmoothNormals = false;
        bool forceTangentGeneration = false;
        bool generateMipMaps = false;
        bool generateMeshLODs = false;
        float lodNormalMergeAngle = 60.0f;
        float lodNormalSplitAngle = 25.0f;
        float globalScaleValue = 1.0f;
        float animationSampleRate = 30.0f;
        bool referenceImageFiles = false;
        QString materialVariant; // KHR_materials_variants variant name to import
        int materialVariantIndex = -1; // resolved from materialVariant per document
    };

    // Returns an empty string on success, the error message otherwise.
    QString convert(const QSSGGltfDocument &document, const QJsonObject &optionsObject,
                    QSSGSceneDescV2::Component &target);

private:
    using Object = QSSGSceneDescV2::Object;
    using Node = QSSGSceneDescV2::Node;
    using Resource = QSSGSceneDescV2::Resource;

    struct BuiltMesh {
        QSSGMesh::Mesh mesh;
        QList<int> usedPrimitives;
        GltfMorphTargetInfo morphInfo;
    };
    // References are recorded as objects and written as ids once every
    // object has its id (see assignIds()).
    struct Reference {
        Object *object;
        QByteArray property;
        QList<Object *> targets;
        bool list;
    };

    Node *addNode(Node &parent, const QByteArray &typeName);
    Resource *addResource(const QByteArray &typeName);
    void setName(Object &object, const QString &name);
    bool hasName(const Object &object) const { return m_names.contains(&object); }
    void setReference(Object &object, const QByteArray &property, Object *target);
    void setReferences(Object &object, const QByteArray &property, const QList<Object *> &targets);
    void assignIds();

    template<typename T>
    static void set(Object &object, const char *name, const T &value)
    {
        if constexpr (std::is_enum_v<T>)
            object.setProperty(name, int(value), QSSGSceneDescV2::Property::IsEnumFlag);
        else
            object.setProperty(name, QVariant::fromValue(value));
    }
    template<typename T>
    static void set(Object &object, const char *name, QFlags<T> value)
    {
        object.setProperty(name, value.toInt(), QSSGSceneDescV2::Property::IsEnumFlag);
    }

    void processNode(int nodeIndex, Node &parent);
    Node *createSceneNode(const QSSGGltf::Node &node, Node &parent);
    void setNodeProperties(Node &target, const QSSGGltf::Node &source);
    void setCameraProperties(Node &target, const QSSGGltf::Camera &source);
    void setLightProperties(Node &target, const QSSGGltf::Light &source);
    void convertAnimations();
    void convertSkins();
    Resource *convertInstancing(const QSSGGltf::Node &source);
    void setModelProperties(Node &target, const QSSGGltf::Node &source, int nodeIndex);
    void setMaterialProperties(Resource &target, const QSSGGltf::Material &source);
    void setSpecularGlossyProperties(Resource &target, const QSSGGltf::Material &source);
    Resource *ensureMaterial(int materialIndex);
    Resource *ensureTexture(const QSSGGltf::TextureInfo &textureInfo);
    QString imagePayload(int imageIndex, const QSSGGltf::Image &image);
    QString filePayload(const QString &path);

    static Options parseOptions(const QJsonObject &optionsObject);

    const QSSGGltfDocument *m_document = nullptr;
    QSSGSceneDescV2::Component *m_component = nullptr;
    Node *m_root = nullptr;
    Options m_options;
    QSSGSceneDescV2::ImportNames m_importNames;
    QHash<const Object *, QString> m_names; // object -> its name, for the id and objectName
    QList<Reference> m_references;
    QList<std::pair<QSSGSceneDescV2::KeyframeGroup *, Object *>> m_groupTargets;
    QHash<Node *, QList<QList<Object *>>> m_variantMaterials; // model -> materials per variant
    QList<std::pair<Resource *, QByteArray>> m_instanceTables; // written once the ids are known
    QHash<int, Node *> m_nodeMap; // glTF node index -> scene node
    QHash<int, QString> m_meshMap; // glTF mesh index -> mesh payload
    QHash<int, QList<int>> m_meshUsedPrimitives; // glTF mesh index -> primitives that became subsets
    QHash<int, GltfMorphTargetInfo> m_meshMorphInfo; // glTF mesh index -> morph target info
    QHash<int, BuiltMesh> m_builtMeshes; // glTF mesh index -> pre-built mesh data
    QHash<int, QList<Resource *>> m_morphTargetMap; // glTF node index -> morph targets
    QHash<int, Resource *> m_materialMap; // glTF material index -> material (-1 = default)
    QHash<QByteArray, Resource *> m_textureMap; // dedup key -> texture
    QHash<int, QString> m_imagePayloads; // glTF image index -> embedded image payload
    QHash<QString, QString> m_filePayloads; // image file -> payload
    QHash<int, Resource *> m_skinMap; // glTF skin index -> skin resource
    QList<std::pair<Object *, Resource *>> m_skinnedModels; // referenced once the skin is complete
    QStringList m_materialVariants;
};

QT_END_NAMESPACE
