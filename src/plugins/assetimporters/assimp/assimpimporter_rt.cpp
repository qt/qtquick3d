// Copyright (C) 2021 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default


#include "assimpimporter.h"

#include <assimputils.h>

#include <QtCore/qbuffer.h>
#include <QtCore/qurl.h>
#include <QtCore/qbytearrayalgorithms.h>
#include <QtCore/qloggingcategory.h>
#include <QtGui/qimage.h>
#include <QtGui/QQuaternion>
#include <QtQml/QQmlFile>

#include <QtQuick3DAssetImport/private/qssgassetimporterfactory_p.h>
#include <QtQuick3DAssetImport/private/qssgassetimporter_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2edit_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2keyframes_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2names_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2qml_p.h>

#include <QtQuick3D/private/qquick3dmorphtarget_p.h>
#include <QtQuick3D/private/qquick3dperspectivecamera_p.h>
#include <QtQuick3D/private/qquick3dprincipledmaterial_p.h>
#include <QtQuick3D/private/qquick3dspecularglossymaterial_p.h>
#include <QtQuick3D/private/qquick3dtexture_p.h>
#include <QtQuick3DUtils/private/qssgutils_p.h>

// ASSIMP INC
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/Logger.hpp>
#include <assimp/DefaultLogger.hpp>
#include <assimp/postprocess.h>
#include <assimp/material.h>
#include <assimp/GltfMaterial.h>
#include <assimp/importerdesc.h>
#include <assimp/IOSystem.hpp>
#include <assimp/IOStream.hpp>

// ASSIMP INC

#include <optional>

QT_BEGIN_NAMESPACE

Q_STATIC_LOGGING_CATEGORY(lcAssimpImport, "qt.quick3d.assetimport.assimp")

////////////////////////  ASSIMP IMP

#define AI_GLTF_FILTER_NEAREST                  0x2600
#define AI_GLTF_FILTER_LINEAR                   0x2601
#define AI_GLTF_FILTER_NEAREST_MIPMAP_NEAREST   0x2700
#define AI_GLTF_FILTER_LINEAR_MIPMAP_NEAREST    0x2701
#define AI_GLTF_FILTER_NEAREST_MIPMAP_LINEAR    0x2702
#define AI_GLTF_FILTER_LINEAR_MIPMAP_LINEAR     0x2703

Q_REQUIRED_RESULT static inline QColor aiColorToQColor(const aiColor3D &color)
{
    return QColor::fromRgbF(color.r, color.g, color.b, 1.0f);
}

Q_REQUIRED_RESULT static inline QColor aiColorToQColor(const aiColor4D &color)
{
    return QColor::fromRgbF(color.r, color.g, color.b, color.a);
}

static QByteArray fromAiString(const aiString &string)
{
    const qsizetype length = string.length;
    return QByteArray(string.data, length);
}

[[nodiscard]] static inline bool isEqual(const aiUVTransform &a, const aiUVTransform &b)
{
    return (a.mTranslation == b.mTranslation && a.mScaling == b.mScaling && a.mRotation == b.mRotation);
};

struct TextureInfo
{
    aiTextureMapMode modes[3] {};
    aiTextureMapping mapping = aiTextureMapping::aiTextureMapping_UV;
    unsigned int minFilter { AI_GLTF_FILTER_LINEAR };
    unsigned int magFilter { AI_GLTF_FILTER_LINEAR };
    uint uvIndex { 0 };
    aiUVTransform transform;
};

bool operator==(const TextureInfo &a, const TextureInfo &b)
{
    return (a.mapping == b.mapping)
            && (std::memcmp(a.modes, b.modes, sizeof(a.modes)) == 0)
            && (a.minFilter == b.minFilter)
            && (a.magFilter == b.magFilter)
            && (a.uvIndex == b.uvIndex)
            && isEqual(a.transform, b.transform);
}

struct TextureKey
{
    QByteArray name;
    TextureInfo info;
};

size_t qHash(const TextureKey &key, size_t seed)
{
    static_assert(std::is_same_v<decltype(key.info.transform), aiUVTransform>, "Unexpected type");
    const auto infoKey = quintptr(key.info.mapping)
                         ^ (quintptr(key.info.modes[0]) ^ quintptr(key.info.modes[1]) ^ quintptr(key.info.modes[2]))
                         ^ quintptr(key.info.minFilter ^ key.info.magFilter)
                         ^ quintptr(key.info.uvIndex)
                         ^ qHashBits(&key.info.transform, sizeof(aiUVTransform), seed);

    return qHash(key.name, seed) ^ infoKey;
}

bool operator==(const TextureKey &a, const TextureKey &b)
{
    return (a.name == b.name) && (a.info == b.info);
}

struct SceneOptions
{
    bool gltfMode = false;
    bool fbxMode = false;
    bool binaryKeyframes = false;
    bool forceMipMapGeneration = false;
    bool useFloatJointIndices = false;
    bool designStudioWorkarounds = false;
    bool referenceImageFiles = false;

    float globalScaleValue = 1.0;

    bool generateMeshLODs = false;
    float lodNormalMergeAngle = 60.0;
    float lodNormalSplitAngle = 25.0;
};

class ResourceIOStream : public Assimp::IOStream
{
public:
    ResourceIOStream(const char *pFile, const char *pMode);

    // IOStream interface
    size_t Read(void *pvBuffer, size_t pSize, size_t pCount) override;
    size_t Write(const void *pvBuffer, size_t pSize, size_t pCount) override;
    aiReturn Seek(size_t pOffset, aiOrigin pOrigin) override;
    size_t Tell() const override;
    size_t FileSize() const override;
    void Flush() override;

private:
    QFile file;
};

ResourceIOStream::ResourceIOStream(const char *pFile, const char *pMode) : file(QString::fromStdString(pFile))
{
    QByteArray mode = QByteArray(pMode);
    QFile::OpenMode openMode = QFile::NotOpen;
    if (mode.startsWith("r"))
        openMode |= QFile::ReadOnly;
    else if (mode.startsWith("w"))
        openMode |= QFile::WriteOnly;
    if (mode.endsWith("t"))
        openMode |= QFile::Text;
    if (!file.open(openMode)) {
        qWarning("Failed to open file %s: %s",
                 qPrintable(file.fileName()), qPrintable(file.errorString()));
    }
}

size_t ResourceIOStream::Read(void *pvBuffer, size_t pSize, size_t pCount)
{
    size_t ret = 0;
    auto buffer = static_cast<char *>(pvBuffer);
    for (ret = 0; ret < pCount; ret++) {
        size_t read = file.read(buffer, pSize);
        if (read != pSize)
            return ret;
        buffer += read;
    }
    return ret;
}

size_t ResourceIOStream::Write(const void *pvBuffer, size_t pSize, size_t pCount)
{
    Q_UNUSED(pvBuffer);
    Q_UNUSED(pSize);
    Q_UNUSED(pCount);
    Q_UNIMPLEMENTED();
    return 0;
}

aiReturn ResourceIOStream::Seek(size_t pOffset, aiOrigin pOrigin)
{
    switch (pOrigin) {
    case aiOrigin_SET:
        file.seek(pOffset);
        break;
    case aiOrigin_CUR:
        file.seek(file.pos() + pOffset);
        break;
    case aiOrigin_END:
        file.seek(file.size() + pOffset);
        break;
    default:
        return aiReturn_FAILURE;
    }
    return aiReturn_SUCCESS;
}

size_t ResourceIOStream::Tell() const
{
    return file.pos();
}

size_t ResourceIOStream::FileSize() const
{
    return file.size();
}

void ResourceIOStream::Flush()
{
}

class ResourceIOSystem : public Assimp::IOSystem
{
public:
    ResourceIOSystem();
    // IOSystem interface
    bool Exists(const char *pFile) const override;
    char getOsSeparator() const override;
    Assimp::IOStream *Open(const char *pFile, const char *pMode) override;
    void Close(Assimp::IOStream *pFile) override;
};

ResourceIOSystem::ResourceIOSystem() : Assimp::IOSystem() { }

bool ResourceIOSystem::Exists(const char *pFile) const
{
    return QFile::exists(QString::fromStdString(pFile));
}

char ResourceIOSystem::getOsSeparator() const
{
    return QDir::separator().toLatin1();
}

Assimp::IOStream *ResourceIOSystem::Open(const char *pFile, const char *pMode)
{
    return new ResourceIOStream(pFile, pMode);
}

void ResourceIOSystem::Close(Assimp::IOStream *pFile)
{
    delete pFile;
}

static bool checkBooleanOption(const QString &optionName, const QJsonObject &options)
{
    const auto it = options.constFind(optionName);
    const auto end = options.constEnd();
    QJsonValue value;
    if (it != end) {
        if (it->isObject())
            value = it->toObject().value("value");
        else
            value = it.value();
    }
    return value.toBool();
}

static qreal getRealOption(const QString &optionName, const QJsonObject &options)
{
    const auto it = options.constFind(optionName);
    const auto end = options.constEnd();
    QJsonValue value;
    if (it != end) {
        if (it->isObject())
            value = it->toObject().value("value");
        else
            value = it.value();
    }

    return value.toDouble();
}

#define demonPostProcessPresets ( \
    aiProcess_CalcTangentSpace              |  \
    aiProcess_JoinIdenticalVertices         |  \
    aiProcess_ImproveCacheLocality          |  \
    aiProcess_RemoveRedundantMaterials      |  \
    aiProcess_SplitLargeMeshes              |  \
    aiProcess_Triangulate                   |  \
    aiProcess_GenUVCoords                   |  \
    aiProcess_SortByPType                   |  \
    aiProcess_FindDegenerates               |  \
    aiProcess_FindInvalidData               |  \
    0 )

static aiPostProcessSteps processOptions(const QJsonObject &optionsObject, std::unique_ptr<Assimp::Importer> &importer) {
    aiPostProcessSteps postProcessSteps = aiPostProcessSteps(aiProcess_Triangulate | aiProcess_SortByPType);;

    // Setup import settings based given options
    // You can either pass the whole options object, or just the "options" object
    // so get the right scope.
    QJsonObject options = optionsObject;

    if (auto it = options.constFind("options"), end = options.constEnd(); it != end)
        options = it->toObject();

    if (options.isEmpty())
        return postProcessSteps;

    // parse the options list for values

    if (checkBooleanOption(QStringLiteral("calculateTangentSpace"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_CalcTangentSpace);

    if (checkBooleanOption(QStringLiteral("joinIdenticalVertices"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_JoinIdenticalVertices);

    if (checkBooleanOption(QStringLiteral("generateNormals"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_GenNormals);

    if (checkBooleanOption(QStringLiteral("generateSmoothNormals"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_GenSmoothNormals);

    if (checkBooleanOption(QStringLiteral("splitLargeMeshes"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_SplitLargeMeshes);

    if (checkBooleanOption(QStringLiteral("preTransformVertices"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_PreTransformVertices);

    if (checkBooleanOption(QStringLiteral("improveCacheLocality"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_ImproveCacheLocality);

    if (checkBooleanOption(QStringLiteral("removeRedundantMaterials"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_RemoveRedundantMaterials);

    if (checkBooleanOption(QStringLiteral("fixInfacingNormals"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_FixInfacingNormals);

    if (checkBooleanOption(QStringLiteral("findDegenerates"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_FindDegenerates);

    if (checkBooleanOption(QStringLiteral("findInvalidData"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_FindInvalidData);

    if (checkBooleanOption(QStringLiteral("transformUVCoordinates"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_TransformUVCoords);

    if (checkBooleanOption(QStringLiteral("findInstances"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_FindInstances);

    if (checkBooleanOption(QStringLiteral("optimizeMeshes"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_OptimizeMeshes);

    if (checkBooleanOption(QStringLiteral("optimizeGraph"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_OptimizeGraph);

    if (checkBooleanOption(QStringLiteral("dropNormals"), options))
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_DropNormals);

    aiComponent removeComponents = aiComponent(0);

    if (checkBooleanOption(QStringLiteral("removeComponentNormals"), options))
        removeComponents = aiComponent(removeComponents | aiComponent_NORMALS);

    if (checkBooleanOption(QStringLiteral("removeComponentTangentsAndBitangents"), options))
        removeComponents = aiComponent(removeComponents | aiComponent_TANGENTS_AND_BITANGENTS);

    if (checkBooleanOption(QStringLiteral("removeComponentColors"), options))
        removeComponents = aiComponent(removeComponents | aiComponent_COLORS);

    if (checkBooleanOption(QStringLiteral("removeComponentUVs"), options))
        removeComponents = aiComponent(removeComponents | aiComponent_TEXCOORDS);

    if (checkBooleanOption(QStringLiteral("removeComponentBoneWeights"), options))
        removeComponents = aiComponent(removeComponents | aiComponent_BONEWEIGHTS);

    if (checkBooleanOption(QStringLiteral("removeComponentAnimations"), options))
        removeComponents = aiComponent(removeComponents | aiComponent_ANIMATIONS);

    if (checkBooleanOption(QStringLiteral("removeComponentTextures"), options))
        removeComponents = aiComponent(removeComponents | aiComponent_TEXTURES);

    if (removeComponents != aiComponent(0)) {
        postProcessSteps = aiPostProcessSteps(postProcessSteps | aiProcess_RemoveComponent);
        importer->SetPropertyInteger(AI_CONFIG_PP_RVC_FLAGS, removeComponents);
    }

    bool preservePivots = checkBooleanOption(QStringLiteral("fbxPreservePivots"), options);
    importer->SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, preservePivots);

    return postProcessSteps;
}

static SceneOptions processSceneOptions(const QJsonObject &optionsObject)
{
    SceneOptions sceneOptions;
    sceneOptions.referenceImageFiles = QSSGSceneDescV2::referencesImageFiles(optionsObject);

    // Setup import settings based given options
    // You can either pass the whole options object, or just the "options" object
    // so get the right scope.
    QJsonObject options = optionsObject;

    if (auto it = options.constFind("options"), end = options.constEnd(); it != end)
        options = it->toObject();

    if (options.isEmpty())
        return sceneOptions;

    if (checkBooleanOption(QStringLiteral("globalScale"), options)) {
        sceneOptions.globalScaleValue = getRealOption(QStringLiteral("globalScaleValue"), options);
        if (sceneOptions.globalScaleValue == 0.0)
            sceneOptions.globalScaleValue = 1.0;
    }

    sceneOptions.designStudioWorkarounds = checkBooleanOption(QStringLiteral("designStudioWorkarounds"), options);
    sceneOptions.useFloatJointIndices = checkBooleanOption(QStringLiteral("useFloatJointIndices"), options);
    sceneOptions.forceMipMapGeneration = checkBooleanOption(QStringLiteral("generateMipMaps"), options);
    sceneOptions.binaryKeyframes = checkBooleanOption(QStringLiteral("useBinaryKeyframes"), options);
    sceneOptions.generateMeshLODs = checkBooleanOption(QStringLiteral("generateMeshLevelsOfDetail"), options);
    if (sceneOptions.generateMeshLODs) {
        bool recalculateLODNormals = checkBooleanOption(QStringLiteral("recalculateLodNormals"), options);
        if (recalculateLODNormals) {
            qreal mergeAngle = getRealOption(QStringLiteral("recalculateLodNormalsMergeAngle"), options);
            sceneOptions.lodNormalMergeAngle = qBound(0.0, mergeAngle, 270.0);
            qreal splitAngle = getRealOption(QStringLiteral("recalculateLodNormalsSplitAngle"), options);
            sceneOptions.lodNormalSplitAngle = qBound(0.0, splitAngle, 270.0);
        } else {
            sceneOptions.lodNormalMergeAngle = 0.0;
            sceneOptions.lodNormalSplitAngle = 0.0;
        }
    }
    return sceneOptions;
}

// Reads the file with the post processing the options ask for. The scene
// belongs to importer.
static const aiScene *readScene(const QUrl &url, const QJsonObject &options,
                                std::unique_ptr<Assimp::Importer> &importer, QFileInfo &sourceFile,
                                QString &errorString)
{
    auto filePath = url.path();

    const bool maybeLocalFile = QQmlFile::isLocalFile(url);
    if (maybeLocalFile && !QFileInfo::exists(filePath))
        filePath = QQmlFile::urlToLocalFileOrQrc(url);

    sourceFile = QFileInfo(filePath);
    if (!sourceFile.exists()) {
        errorString = QLatin1String("File not found");
        return nullptr;
    }

    importer.reset(new Assimp::Importer());

    // Setup import from Options
    // How image files are carried is no processing option; on its own it
    // leaves the presets in place.
    const QJsonObject processing = QSSGSceneDescV2::setReferencesImageFiles(options, false);
    aiPostProcessSteps postProcessSteps;
    if (processing.isEmpty())
        postProcessSteps = aiPostProcessSteps(demonPostProcessPresets);
    else
        postProcessSteps = processOptions(processing, importer);

    // Remove primitives that are not Triangles
    importer->SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE, aiPrimitiveType_POINT | aiPrimitiveType_LINE);
    importer->SetPropertyInteger(AI_CONFIG_IMPORT_COLLADA_USE_COLLADA_NAMES, 1);

    if (filePath.startsWith(":"))
        importer->SetIOHandler(new ResourceIOSystem);
#ifdef Q_OS_WASM
    // Always use QFile-based IO on wasm, so that URL schemes like
    // weblocalfile: are handled by Qt's file engine abstraction.
    else
        importer->SetIOHandler(new ResourceIOSystem);
#endif

    const aiScene *sourceScene = importer->ReadFile(filePath.toStdString(), postProcessSteps);
    if (!sourceScene) {
        // Scene failed to load, use logger to get the reason
        errorString = QString::fromLocal8Bit(importer->GetErrorString());
    }
    return sourceScene;
}

namespace {

template<typename T>
std::optional<T> materialValue(const aiMaterial &material, const char *key, unsigned int type, unsigned int index)
{
    T value;
    if (material.Get(key, type, index, value) == aiReturn_SUCCESS)
        return value;
    return std::nullopt;
}

// Builds a v2 scene description from an Assimp scene
class SceneConverter
{
public:
    SceneConverter(const aiScene &scene, const SceneOptions &options, const QDir &workingDir)
        : m_scene(scene), m_options(options), m_workingDir(workingDir) { }

    void convert(QSSGSceneDescV2::Component &target);

private:
    using Object = QSSGSceneDescV2::Object;
    using Node = QSSGSceneDescV2::Node;
    using Resource = QSSGSceneDescV2::Resource;
    using Property = QSSGSceneDescV2::Property;

    // References are recorded as objects and written as ids once every
    // object has its id (see assignIds()).
    struct Reference
    {
        Object *object;
        QByteArray property;
        QList<Object *> targets;
        bool list;
    };

    Node *addNode(Node &parent, const QByteArray &typeName)
    {
        return parent.addChild(std::make_unique<Node>(typeName));
    }
    Resource *addResource(const QByteArray &typeName)
    {
        return m_component->addResource(std::make_unique<Resource>(typeName));
    }
    void setName(Object &object, const QString &name) { m_names.insert(&object, name); }
    void setDefaultName(Object &object, const aiString &name)
    {
        if (!m_names.contains(&object))
            setName(object, QString::fromUtf8(name.length > 0 ? fromAiString(name) : object.typeName()));
    }
    void setReference(Object &object, const QByteArray &property, Object *target);
    void setReferences(Object &object, const QByteArray &property, const QList<Object *> &targets);
    void assignIds();

    template<typename T>
    static void set(Object &object, const char *name, const T &value)
    {
        if constexpr (std::is_enum_v<T>)
            object.setProperty(name, int(value), Property::IsEnumFlag);
        else
            object.setProperty(name, QVariant::fromValue(value));
    }
    template<typename T>
    static void set(Object &object, const char *name, QFlags<T> value)
    {
        object.setProperty(name, value.toInt(), Property::IsEnumFlag);
    }

    void findNamedNodes();
    void processNode(const aiNode &source, Node &parent);
    void setNodeProperties(Node &target, const aiNode &source, const aiMatrix4x4 *correction);
    Node *createCamera(const aiCamera &source, const aiNode &sourceNode, Node &parent);
    Node *createLight(const aiLight &source, const aiNode &sourceNode, Node &parent);
    void setModelProperties(Node &target, const aiNode &source);
    Resource *ensureMaterial(unsigned int materialIndex);
    void setPrincipledProperties(Resource &target, const aiMaterial &source);
    void setSpecularGlossyProperties(Resource &target, const aiMaterial &source);
    Resource *ensureTexture(const aiMaterial &material, aiTextureType textureType, unsigned int index);
    void setTextureProperties(Resource &target, const TextureInfo &texInfo);
    QString meshPayload(const QByteArray &name, const AssimpUtils::MeshList &meshes);
    QString embeddedTexturePayload(int index, const aiTexture &texture);
    QString filePayload(const QString &path);
    void convertSkins();
    void convertAnimation(const aiAnimation &animation);

    const aiScene &m_scene;
    const SceneOptions m_options;
    const QDir m_workingDir;
    QSSGSceneDescV2::Component *m_component = nullptr;
    Node *m_root = nullptr;
    QSSGSceneDescV2::ImportNames m_importNames;
    QHash<const Object *, QString> m_names; // object -> its name, for the id and objectName
    QList<Reference> m_references;
    QList<std::pair<QSSGSceneDescV2::KeyframeGroup *, Object *>> m_groupTargets;
    // node -> camera or light index, true for a camera
    QHash<const aiNode *, std::pair<unsigned int, bool>> m_nodeTypes;
    // Assimp refers to nodes by name; the first object of each name an
    // animation or a skin refers to
    QHash<QByteArray, Object *> m_namedNodes;
    QHash<unsigned int, Resource *> m_materials;
    QHash<unsigned int, QString> m_meshPayloads; // mesh index -> payload, for models of one mesh
    QHash<TextureKey, Resource *> m_textures;
    QHash<int, QString> m_embeddedPayloads; // embedded texture index -> payload
    QHash<QString, QString> m_filePayloads; // image file -> payload
    QHash<int, Resource *> m_skins; // mesh index -> skin
    QList<std::pair<Resource *, const aiMesh *>> m_skinMeshes; // in creation order
    QList<std::pair<Object *, Resource *>> m_skinnedModels; // referenced once the skin is complete
    bool m_firstTimeline = true;
};

void SceneConverter::setReference(Object &object, const QByteArray &property, Object *target)
{
    object.setProperty(property, QByteArray(), Property::IsObjectRef);
    m_references.append({ &object, property, { target }, false });
}

void SceneConverter::setReferences(Object &object, const QByteArray &property, const QList<Object *> &targets)
{
    object.setProperty(property, QVariant::fromValue(QByteArrayList()), Property::IsObjectRefList);
    m_references.append({ &object, property, targets, true });
}

// Ids are made from the names in tree order first, then for the resources,
// so that the names a reader recognizes get the plain id, and then the
// references are written with them.
void SceneConverter::assignIds()
{
    const auto assign = [this](Object &object) {
        // An embedded texture's "*N" is kept as its name, which edit lists and
        // RuntimeLoader::query() look it up by, but makes a poor id.
        const QString name = m_names.value(&object);
        if (!name.isEmpty())
            object.setObjectName(name.toUtf8());
        const bool named = !name.isEmpty() && !name.startsWith(u'*');
        object.setId(m_importNames.id(named ? name : QString::fromUtf8(object.typeName())));
    };
    const std::function<void(Node &)> assignTree = [&](Node &node) {
        assign(node);
        for (const std::unique_ptr<Node> &child : node.children())
            assignTree(*child);
    };
    assignTree(*m_root);
    for (Resource *resource : m_component->resources()) {
        assign(*resource);
        if (resource->typeName() == "Timeline") {
            for (const std::unique_ptr<Object> &clip : resource->ownedObjects(QByteArrayLiteral("animations")))
                clip->setId(m_importNames.id(m_names.value(resource) + QStringLiteral("Animation")));
        }
    }

    for (const Reference &reference : std::as_const(m_references)) {
        QByteArrayList ids;
        for (const Object *target : reference.targets)
            ids.append(target->id());
        if (reference.list)
            reference.object->setProperty(reference.property, QVariant::fromValue(ids), Property::IsObjectRefList);
        else
            reference.object->setProperty(reference.property, ids.value(0), Property::IsObjectRef);
    }

    for (const auto &[group, target] : std::as_const(m_groupTargets))
        group->setTargetId(target->id());
}

void SceneConverter::convert(QSSGSceneDescV2::Component &target)
{
    m_component = &target;
    m_root = target.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    setName(*m_root, QStringLiteral("Root"));

    const float globalScale = m_options.globalScaleValue;
    if (!qFuzzyCompare(globalScale, 1.0f) && !qFuzzyCompare(globalScale, 0.0f))
        set(*m_root, "scale", QVector3D { globalScale, globalScale, globalScale });

    findNamedNodes();
    if (m_scene.mRootNode)
        processNode(*m_scene.mRootNode, *m_root);
    convertSkins();
    for (unsigned int i = 0; i < m_scene.mNumAnimations; ++i)
        convertAnimation(*m_scene.mAnimations[i]);

    assignIds();
    target.rebuildIndex();
}

// Cameras and lights are found by node name, and so are the nodes that
// animations and skins refer to.
void SceneConverter::findNamedNodes()
{
    const aiNode *rootNode = m_scene.mRootNode;
    if (!rootNode)
        return;
    for (unsigned int i = 0; i < m_scene.mNumLights; ++i) {
        if (const aiNode *node = rootNode->FindNode(m_scene.mLights[i]->mName))
            m_nodeTypes.insert(node, { i, false });
    }
    for (unsigned int i = 0; i < m_scene.mNumCameras; ++i) {
        if (const aiNode *node = rootNode->FindNode(m_scene.mCameras[i]->mName))
            m_nodeTypes.insert(node, { i, true });
    }

    for (unsigned int i = 0; i < m_scene.mNumAnimations; ++i) {
        const aiAnimation &animation = *m_scene.mAnimations[i];
        for (unsigned int c = 0; c < animation.mNumChannels; ++c) {
            const aiString &nodeName = animation.mChannels[c]->mNodeName;
            if (nodeName.length > 0)
                m_namedNodes.insert(fromAiString(nodeName), nullptr);
        }
        for (unsigned int c = 0; c < animation.mNumMorphMeshChannels; ++c) {
            const aiMeshMorphAnim &channel = *animation.mMorphMeshChannels[c];
            if (channel.mName.length == 0 || channel.mNumKeys == 0)
                continue;
            // A morph target's animation goes by "<node name>_morph<target index>"
            for (unsigned int t = 0; t < channel.mKeys[0].mNumValuesAndWeights; ++t)
                m_namedNodes.insert(fromAiString(channel.mName) + "_morph" + QByteArray::number(t), nullptr);
        }
    }

    for (unsigned int i = 0; i < m_scene.mNumMeshes; ++i) {
        const aiMesh &mesh = *m_scene.mMeshes[i];
        for (unsigned int b = 0; b < mesh.mNumBones; ++b) {
            if (mesh.mBones[b]->mName.length > 0)
                m_namedNodes.insert(fromAiString(mesh.mBones[b]->mName), nullptr);
        }
    }
}

void SceneConverter::processNode(const aiNode &source, Node &parent)
{
    Node *node = nullptr;
    if (source.mNumMeshes != 0) {
        node = addNode(parent, QByteArrayLiteral("Model"));
        setModelProperties(*node, source);

        QList<Object *> morphTargets;
        for (unsigned int i = 0; i < source.mNumMeshes; ++i) {
            const aiMesh &mesh = *m_scene.mMeshes[source.mMeshes[i]];
            if (!mesh.mAnimMeshes)
                continue;
            for (unsigned int j = 0; j < mesh.mNumAnimMeshes; ++j) {
                const aiAnimMesh &animMesh = *mesh.mAnimMeshes[j];
                QQuick3DMorphTarget::MorphTargetAttributes attributes;
                if (animMesh.HasPositions())
                    attributes |= QQuick3DMorphTarget::MorphTargetAttribute::Position;
                if (animMesh.HasNormals())
                    attributes |= QQuick3DMorphTarget::MorphTargetAttribute::Normal;
                if (animMesh.HasTangentsAndBitangents()) {
                    attributes |= QQuick3DMorphTarget::MorphTargetAttribute::Tangent;
                    attributes |= QQuick3DMorphTarget::MorphTargetAttribute::Binormal;
                }
                Resource *morphTarget = addResource(QByteArrayLiteral("MorphTarget"));
                set(*morphTarget, "weight", animMesh.mWeight);
                set(*morphTarget, "attributes", attributes);
                if (animMesh.mName.length > 0)
                    setName(*morphTarget, QString::fromUtf8(fromAiString(animMesh.mName)));
                const QByteArray animationName = fromAiString(source.mName) + "_morph"
                        + QByteArray::number(morphTargets.size());
                if (auto it = m_namedNodes.find(animationName); it != m_namedNodes.end() && !it.value())
                    it.value() = morphTarget;
                morphTargets.append(morphTarget);
            }
        }
        if (!morphTargets.isEmpty())
            setReferences(*node, "morphTargets", morphTargets);
    } else if (const auto it = m_nodeTypes.constFind(&source); it != m_nodeTypes.cend()) {
        const auto [index, isCamera] = it.value();
        node = isCamera ? createCamera(*m_scene.mCameras[index], source, parent)
                        : createLight(*m_scene.mLights[index], source, parent);
    } else {
        node = addNode(parent, QByteArrayLiteral("Node"));
        setNodeProperties(*node, source, nullptr);
    }

    if (auto it = m_namedNodes.find(fromAiString(source.mName)); it != m_namedNodes.end() && !it.value())
        it.value() = node;

    for (unsigned int i = 0; i < source.mNumChildren; ++i)
        processNode(*source.mChildren[i], *node);
}

void SceneConverter::setNodeProperties(Node &target, const aiNode &source, const aiMatrix4x4 *correction)
{
    setDefaultName(target, source.mName);

    const aiMatrix4x4 transformMatrix = correction ? source.mTransformation * *correction : source.mTransformation;
    aiVector3D scaling;
    aiQuaternion rotation;
    aiVector3D translation;
    transformMatrix.Decompose(scaling, rotation, translation);

    if (!m_options.designStudioWorkarounds) {
        set(target, "position", QVector3D { translation.x, translation.y, translation.z });
    } else {
        set(target, "x", translation.x);
        set(target, "y", translation.y);
        set(target, "z", translation.z);
    }
    set(target, "rotation", QQuaternion(rotation.w, rotation.x, rotation.y, rotation.z));
    set(target, "scale", QVector3D { scaling.x, scaling.y, scaling.z });
}

SceneConverter::Node *SceneConverter::createCamera(const aiCamera &source, const aiNode &sourceNode, Node &parent)
{
    // Assimp has no camera type, but this holds for glTF
    const bool perspective = source.mHorizontalFOV != 0.0f;
    Node *target = addNode(parent, perspective ? QByteArrayLiteral("PerspectiveCamera")
                                               : QByteArrayLiteral("OrthographicCamera"));

    // Quick3D cameras look along -z with y up
    aiMatrix4x4 correctionMatrix;
    bool needsCorrection = false;
    if (m_options.fbxMode) {
        // Assimp's mLookAt and mUp are not reliable for FBX
        aiMatrix4x4::RotationY(ai_real(M_PI / 2), correctionMatrix);
        needsCorrection = true;
    } else {
        aiVector3D upQuick3D = aiVector3D(0, 1, 0);
        if (source.mLookAt != aiVector3D(0, 0, -1)) {
            aiMatrix4x4 lookAtCorrection;
            aiMatrix4x4::FromToMatrix(aiVector3D(0, 0, -1), source.mLookAt, lookAtCorrection);
            correctionMatrix *= lookAtCorrection;
            needsCorrection = true;
            upQuick3D *= lookAtCorrection;
        }
        if (source.mUp != upQuick3D) {
            aiMatrix4x4 upCorrection;
            aiMatrix4x4::FromToMatrix(upQuick3D, source.mUp, upCorrection);
            correctionMatrix = upCorrection * correctionMatrix;
            needsCorrection = true;
        }
    }
    setNodeProperties(*target, sourceNode, needsCorrection ? &correctionMatrix : nullptr);

    set(*target, "clipNear", source.mClipPlaneNear);
    set(*target, "clipFar", source.mClipPlaneFar);
    if (perspective) {
        set(*target, "fieldOfView", qRadiansToDegrees(source.mHorizontalFOV));
        set(*target, "fieldOfViewOrientation", QQuick3DPerspectiveCamera::FieldOfViewOrientation::Horizontal);
    } else {
        const float width = source.mOrthographicWidth * 2.0f;
        set(*target, "horizontalMagnification", width);
        set(*target, "verticalMagnification", width / source.mAspect);
    }
    return target;
}

SceneConverter::Node *SceneConverter::createLight(const aiLight &source, const aiNode &sourceNode, Node &parent)
{
    QByteArray typeName;
    switch (source.mType) {
    case aiLightSource_AMBIENT:
    case aiLightSource_DIRECTIONAL:
        typeName = QByteArrayLiteral("DirectionalLight");
        break;
    case aiLightSource_SPOT:
        typeName = QByteArrayLiteral("SpotLight");
        break;
    default:
        typeName = QByteArrayLiteral("PointLight");
        break;
    }
    Node *target = addNode(parent, typeName);

    // Quick3D lights point along -z
    aiMatrix4x4 correctionMatrix;
    const bool needsCorrection = source.mDirection != aiVector3D(0, 0, 0) && source.mDirection != aiVector3D(0, 0, -1);
    if (needsCorrection)
        aiMatrix4x4::FromToMatrix(aiVector3D(0, 0, -1), source.mDirection, correctionMatrix);
    setNodeProperties(*target, sourceNode, needsCorrection ? &correctionMatrix : nullptr);

    // Assimp multiplies the intensity into the colors; the brightness is
    // their largest component
    float brightness = qMax(qMax(1.0f, source.mColorDiffuse.r), qMax(source.mColorDiffuse.g, source.mColorDiffuse.b));
    if (source.mType == aiLightSource_AMBIENT) {
        brightness = qMax(qMax(brightness, source.mColorAmbient.r),
                          qMax(source.mColorAmbient.g, source.mColorAmbient.b));
        set(*target, "ambientColor", QColor::fromRgbF(source.mColorAmbient.r / brightness,
                                                      source.mColorAmbient.g / brightness,
                                                      source.mColorAmbient.b / brightness));
    }
    set(*target, "color", QColor::fromRgbF(source.mColorDiffuse.r / brightness, source.mColorDiffuse.g / brightness,
                                           source.mColorDiffuse.b / brightness));
    set(*target, "brightness", brightness);

    if (source.mType == aiLightSource_POINT || source.mType == aiLightSource_SPOT) {
        // A constant attenuation of 0 would make the light infinite at its
        // position, so the default is kept then
        if (!qFuzzyIsNull(source.mAttenuationConstant))
            set(*target, "constantFade", source.mAttenuationConstant);
        set(*target, "linearFade", source.mAttenuationLinear * 100.0f);
        set(*target, "quadraticFade", source.mAttenuationQuadratic * 10000.0f);
        if (source.mType == aiLightSource_SPOT) {
            set(*target, "coneAngle", qRadiansToDegrees(source.mAngleOuterCone) * 2.0f);
            set(*target, "innerConeAngle", qRadiansToDegrees(source.mAngleInnerCone) * 2.0f);
        }
    }
    return target;
}

void SceneConverter::setModelProperties(Node &target, const aiNode &source)
{
    setNodeProperties(target, source, nullptr);

    QList<Object *> materials;
    materials.reserve(source.mNumMeshes);
    // The meshes of a node become the subsets of one mesh. Morph targets
    // and the skin (the first one) apply to all of them.
    int skinMesh = -1;
    const auto useSkin = [&](unsigned int meshIndex) {
        if (skinMesh < 0 && m_scene.mMeshes[meshIndex]->HasBones())
            skinMesh = int(meshIndex);
    };

    QString payload;
    if (source.mNumMeshes > 1) {
        AssimpUtils::MeshList meshes;
        for (unsigned int i = 0; i < source.mNumMeshes; ++i) {
            const aiMesh &mesh = *m_scene.mMeshes[source.mMeshes[i]];
            materials.append(ensureMaterial(mesh.mMaterialIndex));
            useSkin(source.mMeshes[i]);
            meshes.append(&mesh);
        }
        payload = meshPayload(fromAiString(source.mName), meshes);
    } else {
        const unsigned int meshIndex = source.mMeshes[0];
        const aiMesh &mesh = *m_scene.mMeshes[meshIndex];
        if (const auto it = m_meshPayloads.constFind(meshIndex); it != m_meshPayloads.cend()) {
            payload = it.value();
        } else {
            payload = meshPayload(fromAiString(mesh.mName), { &mesh });
            m_meshPayloads.insert(meshIndex, payload);
            // Only the first model of a shared mesh is skinned, the others
            // keep their own transform
            useSkin(meshIndex);
        }
        materials.append(ensureMaterial(mesh.mMaterialIndex));
    }

    if (!payload.isEmpty())
        target.setProperty("source", QSSGSceneDescV2::Component::payloadUrl(payload), Property::IsUrl);
    if (skinMesh >= 0) {
        Resource *skin = m_skins.value(skinMesh);
        if (!skin) {
            skin = addResource(QByteArrayLiteral("Skin"));
            m_skins.insert(skinMesh, skin);
            m_skinMeshes.append({ skin, m_scene.mMeshes[skinMesh] });
        }
        m_skinnedModels.append({ &target, skin });
    }
    setReferences(target, "materials", materials);
}

QString SceneConverter::meshPayload(const QByteArray &name, const AssimpUtils::MeshList &meshes)
{
    QString errorString;
    const QSSGMesh::Mesh mesh = AssimpUtils::generateMeshData(m_scene, meshes, m_options.useFloatJointIndices,
                                                              m_options.generateMeshLODs,
                                                              m_options.lodNormalMergeAngle,
                                                              m_options.lodNormalSplitAngle, errorString);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    if (!mesh.isValid() || mesh.save(&buffer) == 0) {
        qCWarning(lcAssimpImport) << "Cannot store the data of mesh" << name << errorString;
        return QString();
    }
    const QString payload = m_importNames.payload(QStringLiteral("meshes/"), QString::fromUtf8(name),
                                                  QStringLiteral(".mesh"));
    m_component->setPayload(payload, data);
    return payload;
}

SceneConverter::Resource *SceneConverter::ensureMaterial(unsigned int materialIndex)
{
    if (Resource *material = m_materials.value(materialIndex))
        return material;

    const aiMaterial &source = *m_scene.mMaterials[materialIndex];
    const bool specularGlossy = materialValue<ai_real>(source, AI_MATKEY_GLOSSINESS_FACTOR).has_value();
    Resource *material = addResource(specularGlossy ? QByteArrayLiteral("SpecularGlossyMaterial")
                                                    : QByteArrayLiteral("PrincipledMaterial"));
    m_materials.insert(materialIndex, material);
    setDefaultName(*material, source.GetName());
    if (specularGlossy)
        setSpecularGlossyProperties(*material, source);
    else
        setPrincipledProperties(*material, source);
    return material;
}

void SceneConverter::setPrincipledProperties(Resource &target, const aiMaterial &source)
{
    using Material = QQuick3DPrincipledMaterial;

    if (const auto baseColor = materialValue<aiColor4D>(source, AI_MATKEY_BASE_COLOR)) {
        // Linear in the asset, sRGB in Qt Quick
        set(target, "baseColor", QSSGUtils::color::linearTosRGB(QVector4D(baseColor->r, baseColor->g,
                                                                           baseColor->b, baseColor->a)));
    } else if (const auto diffuseColor = materialValue<aiColor3D>(source, AI_MATKEY_COLOR_DIFFUSE)) {
        set(target, "baseColor", aiColorToQColor(*diffuseColor));
    }

    if (Resource *texture = ensureTexture(source, AI_MATKEY_BASE_COLOR_TEXTURE)) {
        setReference(target, "baseColorMap", texture);
        set(target, "opacityChannel", Material::TextureChannelMapping::A);
    } else if (Resource *texture = ensureTexture(source, aiTextureType_DIFFUSE, 0)) {
        setReference(target, "baseColorMap", texture);
    }

    if (Resource *texture = ensureTexture(source, AI_MATKEY_GLTF_PBRMETALLICROUGHNESS_METALLICROUGHNESS_TEXTURE)) {
        setReference(target, "metalnessMap", texture);
        set(target, "metalnessChannel", Material::TextureChannelMapping::B);
        setReference(target, "roughnessMap", texture);
        set(target, "roughnessChannel", Material::TextureChannelMapping::G);
    }
    if (const auto metalness = materialValue<ai_real>(source, AI_MATKEY_METALLIC_FACTOR))
        set(target, "metalness", float(*metalness));
    if (const auto roughness = materialValue<ai_real>(source, AI_MATKEY_ROUGHNESS_FACTOR))
        set(target, "roughness", float(*roughness));

    if (Resource *texture = ensureTexture(source, aiTextureType_NORMALS, 0)) {
        setReference(target, "normalMap", texture);
        if (const auto scale = materialValue<ai_real>(source, AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_NORMALS, 0)))
            set(target, "normalStrength", float(*scale));
    }

    if (Resource *texture = ensureTexture(source, aiTextureType_LIGHTMAP, 0)) {
        setReference(target, "occlusionMap", texture);
        set(target, "occlusionChannel", Material::TextureChannelMapping::R);
        if (const auto strength = materialValue<ai_real>(source,
                                                         AI_MATKEY_GLTF_TEXTURE_STRENGTH(aiTextureType_LIGHTMAP, 0)))
            set(target, "occlusionAmount", float(*strength));
    }

    if (Resource *texture = ensureTexture(source, aiTextureType_EMISSIVE, 0))
        setReference(target, "emissiveMap", texture);
    if (const auto emissive = materialValue<aiColor3D>(source, AI_MATKEY_COLOR_EMISSIVE))
        set(target, "emissiveFactor", QVector3D { emissive->r, emissive->g, emissive->b });

    if (materialValue<bool>(source, AI_MATKEY_TWOSIDED).value_or(false))
        set(target, "cullMode", Material::CullMode::NoCulling);

    if (const auto alphaMode = materialValue<aiString>(source, AI_MATKEY_GLTF_ALPHAMODE)) {
        const QByteArrayView mode(alphaMode->C_Str());
        if (mode == "OPAQUE") {
            set(target, "alphaMode", Material::AlphaMode::Opaque);
        } else if (mode == "MASK") {
            set(target, "alphaMode", Material::AlphaMode::Mask);
            // Masked materials need the opaque prepass to render correctly
            set(target, "depthDrawMode", QQuick3DMaterial::OpaquePrePassDepthDraw);
        } else if (mode == "BLEND") {
            set(target, "alphaMode", Material::AlphaMode::Blend);
        }
    }
    if (const auto alphaCutoff = materialValue<ai_real>(source, AI_MATKEY_GLTF_ALPHACUTOFF))
        set(target, "alphaCutoff", float(*alphaCutoff));

    if (materialValue<int>(source, AI_MATKEY_SHADING_MODEL) == int(aiShadingMode_Unlit))
        set(target, "lighting", Material::Lighting::NoLighting);

    // KHR_materials_clearcoat
    if (const auto factor = materialValue<ai_real>(source, AI_MATKEY_CLEARCOAT_FACTOR))
        set(target, "clearcoatAmount", float(*factor));
    if (const auto roughness = materialValue<ai_real>(source, AI_MATKEY_CLEARCOAT_ROUGHNESS_FACTOR))
        set(target, "clearcoatRoughnessAmount", float(*roughness));
    if (Resource *texture = ensureTexture(source, AI_MATKEY_CLEARCOAT_TEXTURE))
        setReference(target, "clearcoatMap", texture);
    if (Resource *texture = ensureTexture(source, AI_MATKEY_CLEARCOAT_ROUGHNESS_TEXTURE))
        setReference(target, "clearcoatRoughnessMap", texture);
    if (Resource *texture = ensureTexture(source, AI_MATKEY_CLEARCOAT_NORMAL_TEXTURE))
        setReference(target, "clearcoatNormalMap", texture);

    // KHR_materials_transmission
    if (const auto factor = materialValue<ai_real>(source, AI_MATKEY_TRANSMISSION_FACTOR))
        set(target, "transmissionFactor", float(*factor));
    if (Resource *texture = ensureTexture(source, AI_MATKEY_TRANSMISSION_TEXTURE))
        setReference(target, "transmissionMap", texture);

    // KHR_materials_volume, only meaningful with transmission
    if (const auto factor = materialValue<ai_real>(source, AI_MATKEY_VOLUME_THICKNESS_FACTOR))
        set(target, "thicknessFactor", float(*factor));
    if (Resource *texture = ensureTexture(source, AI_MATKEY_VOLUME_THICKNESS_TEXTURE))
        setReference(target, "thicknessMap", texture);
    if (const auto distance = materialValue<ai_real>(source, AI_MATKEY_VOLUME_ATTENUATION_DISTANCE))
        set(target, "attenuationDistance", float(*distance));
    if (const auto color = materialValue<aiColor3D>(source, AI_MATKEY_VOLUME_ATTENUATION_COLOR))
        set(target, "attenuationColor", aiColorToQColor(*color));

    // KHR_materials_ior
    if (const auto ior = materialValue<ai_real>(source, AI_MATKEY_REFRACTI))
        set(target, "indexOfRefraction", float(*ior));

    if (const auto opacity = materialValue<ai_real>(source, AI_MATKEY_OPACITY))
        set(target, "opacity", float(*opacity));
    if (Resource *texture = ensureTexture(source, aiTextureType_OPACITY, 0))
        setReference(target, "opacityMap", texture);
}

void SceneConverter::setSpecularGlossyProperties(Resource &target, const aiMaterial &source)
{
    using Material = QQuick3DSpecularGlossyMaterial;

    if (const auto albedo = materialValue<aiColor4D>(source, AI_MATKEY_COLOR_DIFFUSE))
        set(target, "albedoColor", aiColorToQColor(*albedo));
    if (Resource *texture = ensureTexture(source, aiTextureType_DIFFUSE, 0)) {
        setReference(target, "albedoMap", texture);
        set(target, "opacityChannel", Material::TextureChannelMapping::A);
    }

    if (Resource *texture = ensureTexture(source, aiTextureType_SPECULAR, 0)) {
        setReference(target, "specularMap", texture);
        setReference(target, "glossinessMap", texture);
        set(target, "glossinessChannel", Material::TextureChannelMapping::A);
    }
    if (const auto specular = materialValue<aiColor4D>(source, AI_MATKEY_COLOR_SPECULAR))
        set(target, "specularColor", aiColorToQColor(*specular));
    if (const auto glossiness = materialValue<ai_real>(source, AI_MATKEY_GLOSSINESS_FACTOR))
        set(target, "glossiness", float(*glossiness));

    if (Resource *texture = ensureTexture(source, aiTextureType_NORMALS, 0)) {
        setReference(target, "normalMap", texture);
        if (const auto scale = materialValue<ai_real>(source, AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_NORMALS, 0)))
            set(target, "normalStrength", float(*scale));
    }

    if (Resource *texture = ensureTexture(source, aiTextureType_LIGHTMAP, 0)) {
        setReference(target, "occlusionMap", texture);
        set(target, "occlusionChannel", Material::TextureChannelMapping::R);
        if (const auto strength = materialValue<ai_real>(source,
                                                         AI_MATKEY_GLTF_TEXTURE_STRENGTH(aiTextureType_LIGHTMAP, 0)))
            set(target, "occlusionAmount", float(*strength));
    }

    if (Resource *texture = ensureTexture(source, aiTextureType_EMISSIVE, 0))
        setReference(target, "emissiveMap", texture);
    if (const auto emissive = materialValue<aiColor3D>(source, AI_MATKEY_COLOR_EMISSIVE))
        set(target, "emissiveFactor", QVector3D { emissive->r, emissive->g, emissive->b });

    if (materialValue<bool>(source, AI_MATKEY_TWOSIDED).value_or(false))
        set(target, "cullMode", Material::CullMode::NoCulling);

    if (const auto alphaMode = materialValue<aiString>(source, AI_MATKEY_GLTF_ALPHAMODE)) {
        const QByteArrayView mode(alphaMode->C_Str());
        if (mode == "OPAQUE") {
            set(target, "alphaMode", Material::AlphaMode::Opaque);
        } else if (mode == "MASK") {
            set(target, "alphaMode", Material::AlphaMode::Mask);
            set(target, "depthDrawMode", QQuick3DMaterial::OpaquePrePassDepthDraw);
        } else if (mode == "BLEND") {
            set(target, "alphaMode", Material::AlphaMode::Blend);
        }
    }
    if (const auto alphaCutoff = materialValue<ai_real>(source, AI_MATKEY_GLTF_ALPHACUTOFF))
        set(target, "alphaCutoff", float(*alphaCutoff));

    if (materialValue<int>(source, AI_MATKEY_SHADING_MODEL) == int(aiShadingMode_Unlit))
        set(target, "lighting", Material::Lighting::NoLighting);

    // KHR_materials_clearcoat
    if (const auto factor = materialValue<ai_real>(source, AI_MATKEY_CLEARCOAT_FACTOR))
        set(target, "clearcoatAmount", float(*factor));
    if (const auto roughness = materialValue<ai_real>(source, AI_MATKEY_CLEARCOAT_ROUGHNESS_FACTOR))
        set(target, "clearcoatRoughnessAmount", float(*roughness));
    if (Resource *texture = ensureTexture(source, AI_MATKEY_CLEARCOAT_TEXTURE))
        setReference(target, "clearcoatMap", texture);
    if (Resource *texture = ensureTexture(source, AI_MATKEY_CLEARCOAT_ROUGHNESS_TEXTURE))
        setReference(target, "clearcoatRoughnessMap", texture);
    if (Resource *texture = ensureTexture(source, AI_MATKEY_CLEARCOAT_NORMAL_TEXTURE)) {
        setReference(target, "clearcoatNormalMap", texture);
        if (const auto scale = materialValue<ai_real>(source,
                                                      AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_CLEARCOAT, 2)))
            set(target, "clearcoatNormalStrength", float(*scale));
    }

    // KHR_materials_transmission
    if (const auto factor = materialValue<ai_real>(source, AI_MATKEY_TRANSMISSION_FACTOR))
        set(target, "transmissionFactor", float(*factor));
    if (Resource *texture = ensureTexture(source, AI_MATKEY_TRANSMISSION_TEXTURE))
        setReference(target, "transmissionMap", texture);

    // KHR_materials_volume, only meaningful with transmission
    if (const auto factor = materialValue<ai_real>(source, AI_MATKEY_VOLUME_THICKNESS_FACTOR))
        set(target, "thicknessFactor", float(*factor));
    if (Resource *texture = ensureTexture(source, AI_MATKEY_VOLUME_THICKNESS_TEXTURE))
        setReference(target, "thicknessMap", texture);
    if (const auto distance = materialValue<ai_real>(source, AI_MATKEY_VOLUME_ATTENUATION_DISTANCE))
        set(target, "attenuationDistance", float(*distance));
    if (const auto color = materialValue<aiColor3D>(source, AI_MATKEY_VOLUME_ATTENUATION_COLOR))
        set(target, "attenuationColor", aiColorToQColor(*color));
}

SceneConverter::Resource *SceneConverter::ensureTexture(const aiMaterial &material, aiTextureType textureType,
                                                        unsigned int index)
{
    aiString texturePath;
    TextureInfo texInfo;
    if (material.GetTexture(textureType, index, &texturePath, &texInfo.mapping, &texInfo.uvIndex, nullptr, nullptr,
                            texInfo.modes) != aiReturn_SUCCESS
        || texturePath.length == 0) {
        return nullptr;
    }
    aiUVTransform transform;
    if (material.Get(AI_MATKEY_UVTRANSFORM(textureType, index), transform) == aiReturn_SUCCESS)
        texInfo.transform = transform;
    material.Get(AI_MATKEY_UVWSRC(textureType, index), texInfo.uvIndex);
    material.Get(AI_MATKEY_GLTF_MAPPINGFILTER_MIN(textureType, index), texInfo.minFilter);
    material.Get(AI_MATKEY_GLTF_MAPPINGFILTER_MAG(textureType, index), texInfo.magFilter);

    const TextureKey key { fromAiString(texturePath), texInfo };
    if (Resource *texture = m_textures.value(key))
        return texture;

    // Named after the file, which hopefully stays the same on a re-import
    Resource *texture = addResource(QByteArrayLiteral("Texture"));
    setName(*texture, QString::fromUtf8(key.name));
    m_textures.insert(key, texture);
    setTextureProperties(*texture, texInfo);

    QUrl source;
    const auto [embeddedTexture, embeddedIndex] = m_scene.GetEmbeddedTextureAndIndex(texturePath.C_Str());
    if (embeddedIndex >= 0) {
        if (const QString payload = embeddedTexturePayload(embeddedIndex, *embeddedTexture); !payload.isEmpty())
            source = QSSGSceneDescV2::Component::payloadUrl(payload);
    } else {
        QString relativePath = QString::fromUtf8(key.name);
        // Windows separators, so that such assets convert elsewhere too
        relativePath.replace(u'\\', u'/');
        const QString path = m_workingDir.absoluteFilePath(relativePath);
        if (m_options.referenceImageFiles)
            source = QSSGSceneDescV2::fileUrl(path);
        else if (const QString payload = filePayload(path); !payload.isEmpty())
            source = QSSGSceneDescV2::Component::payloadUrl(payload);
    }
    if (source.isValid())
        texture->setProperty("source", source, Property::IsUrl);
    return texture;
}

void SceneConverter::setTextureProperties(Resource &target, const TextureInfo &texInfo)
{
    // Quick3D has two UV sets; as glTF's reference implementation does,
    // the nearest one is used
    if (texInfo.uvIndex > 0)
        set(target, "indexUV", 1);

    if (texInfo.mapping == aiTextureMapping_UV)
        set(target, "mappingMode", QQuick3DTexture::MappingMode::UV);

    const auto asQtTilingMode = [](aiTextureMapMode mode) {
        switch (mode) {
        case aiTextureMapMode_Clamp:
            return QQuick3DTexture::TilingMode::ClampToEdge;
        case aiTextureMapMode_Mirror:
            return QQuick3DTexture::TilingMode::MirroredRepeat;
        case aiTextureMapMode_Wrap:
        default:
            return QQuick3DTexture::TilingMode::Repeat;
        }
    };
    set(target, "tilingModeHorizontal", asQtTilingMode(texInfo.modes[0]));
    set(target, "tilingModeVertical", asQtTilingMode(texInfo.modes[1]));

    if (!isEqual(texInfo.transform, aiUVTransform())) {
        // The UV origin is the top left in glTF, the center in Assimp and
        // the bottom left in Quick3D. Assimp's own correction is not right,
        // so the original values are restored and a pivot is used.
        const aiUVTransform &transform = texInfo.transform;
        const float rotation = -transform.mRotation;
        float posU = transform.mTranslation.x;
        float posV = transform.mTranslation.y;
        if (m_options.gltfMode) {
            const float rcos = std::cos(rotation);
            const float rsin = std::sin(rotation);
            posU -= 0.5f * transform.mScaling.x * (-rcos + rsin + 1.0f);
            posV -= (0.5f * transform.mScaling.y * (rcos + rsin - 1.0f) + 1.0f - transform.mScaling.y);
            set(target, "pivotV", 1.0f);
        } else {
            set(target, "pivotU", 0.5f);
            set(target, "pivotV", 0.5f);
        }
        set(target, "positionU", posU);
        set(target, "positionV", posV);
        set(target, "rotationUV", qRadiansToDegrees(rotation));
        set(target, "scaleU", transform.mScaling.x);
        set(target, "scaleV", transform.mScaling.y);
    }

    auto mipFilter = m_options.forceMipMapGeneration ? QQuick3DTexture::Filter::Linear : QQuick3DTexture::Filter::None;
    set(target, "magFilter", texInfo.magFilter == AI_GLTF_FILTER_NEAREST ? QQuick3DTexture::Filter::Nearest
                                                                         : QQuick3DTexture::Filter::Linear);
    auto minFilter = QQuick3DTexture::Filter::Linear;
    switch (texInfo.minFilter) {
    case AI_GLTF_FILTER_NEAREST:
        minFilter = QQuick3DTexture::Filter::Nearest;
        break;
    case AI_GLTF_FILTER_NEAREST_MIPMAP_NEAREST:
        minFilter = QQuick3DTexture::Filter::Nearest;
        mipFilter = QQuick3DTexture::Filter::Nearest;
        break;
    case AI_GLTF_FILTER_LINEAR_MIPMAP_NEAREST:
        mipFilter = QQuick3DTexture::Filter::Nearest;
        break;
    case AI_GLTF_FILTER_NEAREST_MIPMAP_LINEAR:
        minFilter = QQuick3DTexture::Filter::Nearest;
        mipFilter = QQuick3DTexture::Filter::Linear;
        break;
    case AI_GLTF_FILTER_LINEAR_MIPMAP_LINEAR:
        mipFilter = QQuick3DTexture::Filter::Linear;
        break;
    default:
        break;
    }
    set(target, "minFilter", minFilter);
    if (mipFilter != QQuick3DTexture::Filter::None) {
        set(target, "generateMipmaps", true);
        set(target, "mipFilter", mipFilter);
    }
}

QString SceneConverter::embeddedTexturePayload(int index, const aiTexture &texture)
{
    if (const auto it = m_embeddedPayloads.constFind(index); it != m_embeddedPayloads.cend())
        return it.value();
    QString payload;
    if (texture.mHeight == 0) {
        // An encoded image file of mWidth bytes; the format hint doubles as
        // the file suffix
        const QByteArray format(texture.achFormatHint);
        const QString extension = format.isEmpty() || format.size() > 4 ? QStringLiteral(".png")
                                                                        : u'.' + QString::fromLatin1(format);
        payload = m_importNames.payload(QStringLiteral("maps/"), QStringLiteral("texture"), extension);
        m_component->setPayload(payload, QByteArray(reinterpret_cast<const char *>(texture.pcData),
                                                    qsizetype(texture.mWidth)));
    } else {
        // Raw BGRA texels, kept as a PNG so that a texture can load it
        QImage image(int(texture.mWidth), int(texture.mHeight), QImage::Format_RGBA8888);
        for (unsigned int y = 0; y < texture.mHeight; ++y) {
            uchar *line = image.scanLine(int(y));
            for (unsigned int x = 0; x < texture.mWidth; ++x) {
                const aiTexel &texel = texture.pcData[y * texture.mWidth + x];
                line[x * 4] = texel.r;
                line[x * 4 + 1] = texel.g;
                line[x * 4 + 2] = texel.b;
                line[x * 4 + 3] = texel.a;
            }
        }
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        if (image.save(&buffer, "PNG")) {
            payload = m_importNames.payload(QStringLiteral("maps/"), QStringLiteral("texture"), QStringLiteral(".png"));
            m_component->setPayload(payload, data);
        } else {
            qCWarning(lcAssimpImport) << "Cannot store embedded texture" << index;
        }
    }
    m_embeddedPayloads.insert(index, payload);
    return payload;
}

// The image file, carried in the description
QString SceneConverter::filePayload(const QString &path)
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (const auto it = m_filePayloads.constFind(canonical); !canonical.isEmpty() && it != m_filePayloads.cend())
        return it.value();
    QFile file(canonical);
    if (canonical.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        qCWarning(lcAssimpImport) << "Cannot read image" << path;
        return QString();
    }
    const QFileInfo info(canonical);
    const QString payload = m_importNames.payload(QStringLiteral("maps/"), info.completeBaseName(),
                                                  info.suffix().isEmpty() ? QString() : u'.' + info.suffix());
    m_component->setPayload(payload, file.readAll());
    m_filePayloads.insert(canonical, payload);
    return payload;
}

// Joints are found by name, so only once every node exists. The vertices
// index the joints in bone order, so a skin missing one of them is dropped.
void SceneConverter::convertSkins()
{
    QSet<const Resource *> dropped;
    for (const auto &[skin, mesh] : std::as_const(m_skinMeshes)) {
        QList<Object *> joints;
        QList<QMatrix4x4> inverseBindPoses;
        for (unsigned int i = 0; i < mesh->mNumBones; ++i) {
            const aiBone &bone = *mesh->mBones[i];
            Object *joint = bone.mName.length > 0 ? m_namedNodes.value(fromAiString(bone.mName)) : nullptr;
            if (!joint) {
                qCWarning(lcAssimpImport, "Cannot find joint '%s' of mesh '%s'; the mesh is not skinned",
                          fromAiString(bone.mName).constData(), fromAiString(mesh->mName).constData());
                break;
            }
            joints.append(joint);
            const aiMatrix4x4 &offset = bone.mOffsetMatrix;
            inverseBindPoses.append(QMatrix4x4(offset[0][0], offset[0][1], offset[0][2], offset[0][3],
                                               offset[1][0], offset[1][1], offset[1][2], offset[1][3],
                                               offset[2][0], offset[2][1], offset[2][2], offset[2][3],
                                               offset[3][0], offset[3][1], offset[3][2], offset[3][3]));
        }
        if (joints.size() != qsizetype(mesh->mNumBones)) {
            dropped.insert(skin);
            m_component->removeResource(skin);
            continue;
        }
        setReferences(*skin, "joints", joints);
        if (!inverseBindPoses.isEmpty())
            set(*skin, "inverseBindPoses", inverseBindPoses);
    }
    for (const auto &[model, skin] : std::as_const(m_skinnedModels)) {
        if (!dropped.contains(skin))
            setReference(*model, "skin", skin);
    }
}

void SceneConverter::convertAnimation(const aiAnimation &animation)
{
    using QSSGSceneDescV2::Keyframe;

    struct Channel
    {
        Object *target;
        QByteArray property;
        QMetaType valueType;
        QList<Keyframe> keys;
    };
    const auto key = [](float frame, const QVariant &value) {
        Keyframe keyframe;
        keyframe.frame = frame;
        keyframe.value = value;
        return keyframe;
    };
    QList<Channel> channels;
    float length = 0.0f;
    // Key times in milliseconds
    const qreal freq = qFuzzyIsNull(animation.mTicksPerSecond) ? 1.0 : 1000.0 / animation.mTicksPerSecond;
    const auto addChannel = [&](Channel &&channel, double endTime) {
        if (channel.keys.isEmpty())
            return;
        channels.append(std::move(channel));
        length = qMax(length, float(endTime));
    };

    // A single key at the node's own value animates nothing
    const auto isUnchanged = [](const Channel &channel, const QVariant &current) {
        if (channel.keys.size() != 1)
            return false;
        const QVariant &key = channel.keys.constFirst().value;
        if (key.metaType() == QMetaType::fromType<QQuaternion>())
            return qFuzzyCompare(key.value<QQuaternion>(), current.value<QQuaternion>());
        return qFuzzyCompare(key.value<QVector3D>(), current.value<QVector3D>());
    };
    const auto currentValue = [](const Object &target, const char *name, const QVariant &defaultValue) {
        const Property *property = target.property(name);
        return property ? property->value() : defaultValue;
    };
    const auto sameVector = [](const aiVector3D &a, const aiVector3D &b) {
        return qFuzzyCompare(a.x, b.x) && qFuzzyCompare(a.y, b.y) && qFuzzyCompare(a.z, b.z);
    };
    const auto vectorKeys = [&](Object *target, const QByteArray &property, const aiVectorKey *keys,
                                unsigned int count, const QVariant &current) {
        Channel channel { target, property, QMetaType::fromType<QVector3D>(), {} };
        const aiVectorKey *previous = nullptr;
        for (unsigned int i = 0; i < count; ++i) {
            // Repeated values add nothing
            if (previous && sameVector(keys[i].mValue, previous->mValue))
                continue;
            const aiVector3D &value = keys[i].mValue;
            channel.keys.append(key(float(keys[i].mTime * freq), QVector3D(value.x, value.y, value.z)));
            previous = &keys[i];
        }
        if (!isUnchanged(channel, current))
            addChannel(std::move(channel), float(keys[count - 1].mTime) * freq);
    };

    for (unsigned int i = 0; i < animation.mNumChannels; ++i) {
        const aiNodeAnim &source = *animation.mChannels[i];
        if (source.mNodeName.length == 0)
            continue;
        Object *target = m_namedNodes.value(fromAiString(source.mNodeName));
        if (!target)
            continue;

        if (source.mNumPositionKeys > 0) {
            vectorKeys(target, QByteArrayLiteral("position"), source.mPositionKeys, source.mNumPositionKeys,
                       currentValue(*target, "position", QVector3D()));
        }

        if (source.mNumRotationKeys > 0) {
            Channel channel { target, QByteArrayLiteral("rotation"), QMetaType::fromType<QQuaternion>(), {} };
            const aiQuatKey *previous = nullptr;
            for (unsigned int k = 0; k < source.mNumRotationKeys; ++k) {
                const aiQuatKey &rotationKey = source.mRotationKeys[k];
                const aiQuaternion &value = rotationKey.mValue;
                if (previous && qFuzzyCompare(value.x, previous->mValue.x) && qFuzzyCompare(value.y, previous->mValue.y)
                    && qFuzzyCompare(value.z, previous->mValue.z) && qFuzzyCompare(value.w, previous->mValue.w)) {
                    continue;
                }
                channel.keys.append(key(float(rotationKey.mTime * freq),
                                        QQuaternion(QVector4D(value.x, value.y, value.z, value.w))));
                previous = &rotationKey;
            }
            if (!isUnchanged(channel, currentValue(*target, "rotation", QQuaternion())))
                addChannel(std::move(channel), float(source.mRotationKeys[source.mNumRotationKeys - 1].mTime) * freq);
        }

        if (source.mNumScalingKeys > 0) {
            vectorKeys(target, QByteArrayLiteral("scale"), source.mScalingKeys, source.mNumScalingKeys,
                       currentValue(*target, "scale", QVector3D(1.0f, 1.0f, 1.0f)));
        }
    }

    for (unsigned int i = 0; i < animation.mNumMorphMeshChannels; ++i) {
        const aiMeshMorphAnim &source = *animation.mMorphMeshChannels[i];
        if (source.mNumKeys == 0)
            continue;
        // Quick3D has at most eight morph targets
        const unsigned int targetCount = qMin(source.mKeys[0].mNumValuesAndWeights, 8U);
        for (unsigned int t = 0; t < targetCount; ++t) {
            Object *target = m_namedNodes.value(fromAiString(source.mName) + "_morph" + QByteArray::number(t));
            if (!target)
                continue;
            Channel channel { target, QByteArrayLiteral("weight"), QMetaType::fromType<float>(), {} };
            for (unsigned int k = 0; k < source.mNumKeys; ++k) {
                const aiMeshMorphKey &morphKey = source.mKeys[k];
                channel.keys.append(key(float(morphKey.mTime * freq), float(morphKey.mWeights[t])));
            }
            addChannel(std::move(channel), float(source.mKeys[source.mNumKeys - 1].mTime) * freq);
        }
    }

    if (channels.isEmpty())
        return;

    const QString name = animation.mName.length > 0 ? QString::fromUtf8(fromAiString(animation.mName))
                                                    : QStringLiteral("timeline");
    const int duration = qCeil(length);
    Resource *timeline = addResource(QByteArrayLiteral("Timeline"));
    timeline->setModule(QByteArrayLiteral("QtQuick.Timeline"));
    setName(*timeline, name);
    timeline->setProperty("startFrame", 0.0);
    timeline->setProperty("endFrame", double(duration));
    timeline->setProperty("currentFrame", 0.0);
    // Timelines animating the same nodes fight over them, so only the
    // first one is enabled, as in RuntimeLoader
    timeline->setProperty("enabled", m_firstTimeline);
    m_firstTimeline = false;
    if (const float fps = float(animation.mTicksPerSecond); fps > 0.0f)
        timeline->setMetadata({ { QStringLiteral("fps"), double(fps) } });

    auto clip = std::make_unique<Object>(QByteArrayLiteral("TimelineAnimation"));
    clip->setModule(QByteArrayLiteral("QtQuick.Timeline"));
    clip->setProperty("from", 0.0);
    clip->setProperty("to", double(duration));
    clip->setProperty("duration", duration);
    clip->setProperty("loops", -2); // Animation.Infinite
    clip->setProperty("running", true);
    timeline->addOwned(QByteArrayLiteral("animations"), std::move(clip));

    for (Channel &channel : channels) {
        auto group = std::make_unique<QSSGSceneDescV2::KeyframeGroup>();
        group->setTargetId(QByteArray()); // Set with the ids, in assignIds()
        group->setTargetProperty(channel.property);
        group->setValueType(channel.valueType);
        group->setKeys(channel.keys);
        m_groupTargets.append({ group.get(), channel.target });
        timeline->addOwned(QByteArrayLiteral("keyframeGroups"), std::move(group));
    }
}

} // namespace

static QString importScene(const QUrl &url, const QJsonObject &options,
                           QSSGSceneDescV2::Component &component)
{
    std::unique_ptr<Assimp::Importer> importer;
    QFileInfo sourceFile;
    QString errorString;
    const aiScene *sourceScene = readScene(url, options, importer, sourceFile, errorString);
    if (!sourceScene)
        return errorString;

    SceneOptions sceneOptions = processSceneOptions(options);
    const QString extension = sourceFile.suffix().toLower();
    sceneOptions.gltfMode = extension == QStringLiteral("gltf") || extension == QStringLiteral("glb");
    sceneOptions.fbxMode = extension == QStringLiteral("fbx");

    SceneConverter(*sourceScene, sceneOptions, sourceFile.dir()).convert(component);
    QSSGSceneDescV2::applyEdit(component, options, sourceFile.path());
    return QString();
}

////////////////////////

QString AssimpImporter::import(const QUrl &url, const QJsonObject &options, QSSGSceneDescV2::Component &component)
{
    return importScene(url, options, component);
}

QString AssimpImporter::import(const QString &sourceFile, const QDir &savePath, const QJsonObject &options,
                              QStringList *generatedFiles)
{
    QSSGSceneDescV2::Component component;
    const QString errorString = importScene(QUrl::fromLocalFile(sourceFile), options, component);
    if (!errorString.isEmpty())
        return errorString;
    return QSSGSceneDescV2::writeAssetQml(component, sourceFile, savePath, options, generatedFiles);
}

QT_END_NAMESPACE
