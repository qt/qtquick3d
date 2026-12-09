// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "gltfsceneconverter.h"
#include "gltfmeshbuilder.h"

#include <QtQuick3DAssetUtils/private/qssgscenedescv2edit_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedescv2keyframes_p.h>
#include <QtQuick3DGltf/private/qssggltfparser_p.h>

#include <QtQuick3D/private/qquick3dinstancing_p.h>
#include <QtQuick3D/private/qquick3dmodel_p.h>
#include <QtQuick3D/private/qquick3dmorphtarget_p.h>
#include <QtQuick3D/private/qquick3dnode_p.h>
#include <QtQuick3D/private/qquick3dorthographiccamera_p.h>
#include <QtQuick3D/private/qquick3dperspectivecamera_p.h>
#include <QtQuick3D/private/qquick3dprincipledmaterial_p.h>
#include <QtQuick3D/private/qquick3dskin_p.h>
#include <QtQuick3D/private/qquick3dspecularglossymaterial_p.h>
#include <QtQuick3D/private/qquick3dtexture_p.h>

#include <QtQuick3DGltf/private/qssggltfaccessorreader_p.h>
#include <QtQuick3DGltf/private/qssggltfresourceresolver_p.h>
#include <QtQuick3DUtils/private/qssgutils_p.h>

#if QT_CONFIG(concurrent)
#include <QtConcurrent/qtconcurrentmap.h>
#endif
#include <QtCore/qbuffer.h>
#include <QtCore/qdir.h>
#include <QtCore/qfile.h>
#include <QtCore/qmath.h>
#include <QtGui/qimagereader.h>

QT_BEGIN_NAMESPACE

using namespace QSSGGltf;
using namespace Qt::StringLiterals;

namespace {

bool checkBooleanOption(QLatin1StringView optionName, const QJsonObject &options, bool defaultValue = false)
{
    const auto opt = options.constFind(optionName);
    if (opt == options.constEnd())
        return defaultValue;
    const auto value = opt->toObject().value(QLatin1String("value"));
    return value.toBool(defaultValue);
}

float getRealOption(QLatin1StringView optionName, const QJsonObject &options, float defaultValue)
{
    const auto opt = options.constFind(optionName);
    if (opt == options.constEnd())
        return defaultValue;
    const auto value = opt->toObject().value(QLatin1String("value"));
    return float(value.toDouble(defaultValue));
}

QString getStringOption(QLatin1StringView optionName, const QJsonObject &options)
{
    const auto opt = options.constFind(optionName);
    if (opt == options.constEnd())
        return {};
    return opt->toObject().value(QLatin1String("value")).toString();
}

void decomposeMatrix(const QMatrix4x4 &matrix, QVector3D &translation, QQuaternion &rotation, QVector3D &scale)
{
    translation = matrix.column(3).toVector3D();

    QVector3D columns[3] = { matrix.column(0).toVector3D(),
                             matrix.column(1).toVector3D(),
                             matrix.column(2).toVector3D() };
    scale = QVector3D(columns[0].length(), columns[1].length(), columns[2].length());

    // Fold a mirroring into one scale axis
    if (matrix.determinant() < 0.0f)
        scale.setX(-scale.x());

    for (int i = 0; i < 3; ++i) {
        const float axisScale = i == 0 ? scale.x() : (i == 1 ? scale.y() : scale.z());
        if (!qFuzzyIsNull(axisScale))
            columns[i] /= axisScale;
    }

    const float rotationValues[9] = {
        columns[0].x(), columns[1].x(), columns[2].x(),
        columns[0].y(), columns[1].y(), columns[2].y(),
        columns[0].z(), columns[1].z(), columns[2].z()
    };
    rotation = QQuaternion::fromRotationMatrix(QMatrix3x3(rotationValues)).normalized();
}

// The WebP plugin is in qtimageformats, which is not necessarily deployed
bool isWebpSupported()
{
    static const bool supported = QImageReader::supportedImageFormats().contains(QByteArrayLiteral("webp"));
    return supported;
}

} // namespace

GltfSceneConverter::Options GltfSceneConverter::parseOptions(const QJsonObject &optionsObject)
{
    // Options may arrive wrapped in an "options" object (balsam) or flat
    QJsonObject options = optionsObject;
    if (auto it = options.constFind(QLatin1String("options")); it != options.constEnd())
        options = it->toObject();

    Options result;
    result.referenceImageFiles = QSSGSceneDescV2::referencesImageFiles(optionsObject);
    result.designStudioWorkarounds = checkBooleanOption(QLatin1StringView("designStudioWorkarounds"), options);
    result.joinIdenticalVertices = checkBooleanOption(QLatin1StringView("joinIdenticalVertices"), options, true);
    result.useFloatJointIndices = checkBooleanOption(QLatin1StringView("useFloatJointIndices"), options);
    result.generateSmoothNormals = checkBooleanOption(QLatin1StringView("generateSmoothNormals"), options);
    result.forceTangentGeneration = checkBooleanOption(QLatin1StringView("calculateTangentSpace"), options);
    result.generateMipMaps = checkBooleanOption(QLatin1StringView("generateMipMaps"), options);
    result.animationSampleRate = getRealOption(QLatin1StringView("animationSampleRate"), options, 30.0f);
    result.materialVariant = getStringOption(QLatin1StringView("materialVariant"), options);

    result.generateMeshLODs = checkBooleanOption(QLatin1StringView("generateMeshLevelsOfDetail"), options);
    if (result.generateMeshLODs) {
        if (checkBooleanOption(QLatin1StringView("recalculateLodNormals"), options)) {
            const float mergeAngle =
                    getRealOption(QLatin1StringView("recalculateLodNormalsMergeAngle"), options, 60.0f);
            result.lodNormalMergeAngle = qBound(0.0f, mergeAngle, 270.0f);
            const float splitAngle =
                    getRealOption(QLatin1StringView("recalculateLodNormalsSplitAngle"), options, 25.0f);
            result.lodNormalSplitAngle = qBound(0.0f, splitAngle, 270.0f);
        } else {
            result.lodNormalMergeAngle = 0.0f;
            result.lodNormalSplitAngle = 0.0f;
        }
    }

    if (checkBooleanOption(QLatin1StringView("globalScale"), options))
        result.globalScaleValue = getRealOption(QLatin1StringView("globalScaleValue"), options, 1.0f);

    return result;
}


GltfSceneConverter::Node *GltfSceneConverter::addNode(Node &parent, const QByteArray &typeName)
{
    return parent.addChild(std::make_unique<Node>(typeName));
}

GltfSceneConverter::Resource *GltfSceneConverter::addResource(const QByteArray &typeName)
{
    return m_component->addResource(std::make_unique<Resource>(typeName));
}

void GltfSceneConverter::setName(Object &object, const QString &name)
{
    m_names.insert(&object, name);
}

void GltfSceneConverter::setReference(Object &object, const QByteArray &property, Object *target)
{
    object.setProperty(property, QByteArray(), QSSGSceneDescV2::Property::IsObjectRef);
    m_references.append({ &object, property, { target }, false });
}

void GltfSceneConverter::setReferences(Object &object, const QByteArray &property, const QList<Object *> &targets)
{
    // An empty list is left out, as nothing is lost by it
    if (targets.isEmpty())
        return;
    object.setProperty(property, QVariant::fromValue(QByteArrayList()), QSSGSceneDescV2::Property::IsObjectRefList);
    m_references.append({ &object, property, targets, true });
}

// Ids are made from the names in tree order first, then for the resources,
// so that the names a reader recognizes get the plain id, and then the
// references are written with them.
void GltfSceneConverter::assignIds()
{
    const auto assign = [this](Object &object) {
        // A name starting with '*' is kept as the name, but makes a poor id.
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
                clip->setId(m_importNames.id(m_names.value(resource) + "Animation"_L1));
        }
    }

    for (const Reference &reference : std::as_const(m_references)) {
        QByteArrayList ids;
        for (const Object *target : reference.targets)
            ids.append(target->id());
        if (reference.list)
            reference.object->setProperty(reference.property, QVariant::fromValue(ids),
                                          QSSGSceneDescV2::Property::IsObjectRefList);
        else
            reference.object->setProperty(reference.property, ids.value(0), QSSGSceneDescV2::Property::IsObjectRef);
    }

    for (const auto &[group, target] : std::as_const(m_groupTargets))
        group->setTargetId(target->id());

    for (auto it = m_variantMaterials.cbegin(); it != m_variantMaterials.cend(); ++it) {
        QVariantMap variants;
        for (qsizetype i = 0; i < it.value().size(); ++i) {
            QStringList ids;
            for (const Object *material : it.value().at(i))
                ids.append(QString::fromUtf8(material->id()));
            variants.insert(m_materialVariants.at(i), ids);
        }
        it.key()->setMetadata({ { u"variantMaterials"_s, variants } });
    }

    // Named after the instancing they belong to
    for (const auto &[instancing, table] : std::as_const(m_instanceTables)) {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        const int count = int(table.size() / qsizetype(sizeof(QQuick3DInstancing::InstanceTableEntry)));
        if (!QQuick3DFileInstancing::writeInstanceTable(&buffer, table, count)) {
            qCWarning(lcQuick3DGltf) << "Cannot write the instance table of" << instancing->id();
            continue;
        }
        const QString name = m_importNames.payload(u"instances/"_s, QString::fromUtf8(instancing->id()), u".bin"_s);
        m_component->setPayload(name, data);
        instancing->setProperty("source", QSSGSceneDescV2::Component::payloadUrl(name),
                                QSSGSceneDescV2::Property::IsUrl);
    }
}

QString GltfSceneConverter::convert(const QSSGGltfDocument &document, const QJsonObject &optionsObject,
                                    QSSGSceneDescV2::Component &target)
{
    m_document = &document;
    m_component = &target;
    m_options = parseOptions(optionsObject);
    if (!m_options.materialVariant.isEmpty()) {
        m_options.materialVariantIndex = int(document.materialVariants.indexOf(m_options.materialVariant));
        if (m_options.materialVariantIndex < 0) {
            // Not an error, since one option may be applied to a batch of assets
            qCWarning(lcQuick3DGltf) << "Asset has no material variant" << m_options.materialVariant
                                     << "- available variants:" << document.materialVariants;
        }
    }
    // Baking one variant leaves nothing to switch between
    m_materialVariants = m_options.materialVariant.isEmpty() ? document.materialVariants : QStringList();

    m_root = target.addRoot(std::make_unique<Node>(QByteArrayLiteral("Node")));
    setName(*m_root, u"Root"_s);

    if (!qFuzzyCompare(m_options.globalScaleValue, 1.0f) && !qFuzzyIsNull(m_options.globalScaleValue)) {
        const float gscale = m_options.globalScaleValue;
        set(*m_root, "scale", QVector3D { gscale, gscale, gscale });
    }

    int sceneIndex = document.scene;
    if (sceneIndex < 0 && !document.scenes.isEmpty()) {
        qCWarning(lcQuick3DGltf) << "Document has no default scene, using scene 0";
        sceneIndex = 0;
    }
    if (sceneIndex < 0)
        return QStringLiteral("Document contains no scene");

    if (document.extensionsRequired.contains(QLatin1String("EXT_texture_webp")) && !isWebpSupported())
        return QStringLiteral("Asset requires EXT_texture_webp, but no WebP image plugin is available");

    // Mesh building only reads the document, so it runs in parallel
    {
        QList<int> meshIndexes(document.meshes.size());
        std::iota(meshIndexes.begin(), meshIndexes.end(), 0);
        const auto buildOneMesh = [&](int meshIndex) {
            BuiltMesh result;
            result.mesh = GltfMeshBuilder::buildMesh(document, document.meshes.at(meshIndex), m_options,
                                                     &result.usedPrimitives, &result.morphInfo);
            return result;
        };
#if QT_CONFIG(concurrent)
        QList<BuiltMesh> built = QtConcurrent::blockingMapped(meshIndexes, buildOneMesh);
#else
        QList<BuiltMesh> built;
        built.reserve(meshIndexes.size());
        for (const int meshIndex : meshIndexes)
            built.append(buildOneMesh(meshIndex));
#endif
        for (qsizetype meshIndex = 0; meshIndex < built.size(); ++meshIndex)
            m_builtMeshes.insert(int(meshIndex), std::move(built[meshIndex]));
    }

    for (const int nodeIndex : document.scenes.at(sceneIndex).nodes)
        processNode(nodeIndex, *m_root);

    // Skins can only be resolved once all joint nodes exist
    convertSkins();
    convertAnimations();

    if (!m_materialVariants.isEmpty())
        m_root->setMetadata({ { u"materialVariants"_s, QVariant(m_materialVariants) } });

    assignIds();
    target.rebuildIndex();
    return QString();
}

void GltfSceneConverter::convertSkins()
{
    // A skin missing a joint would have its joints, inverse bind poses and
    // the vertex joint indices out of step, so it is dropped and its models
    // are not skinned, as the Assimp importer does.
    QSet<const Resource *> dropped;
    for (auto it = m_skinMap.constBegin(); it != m_skinMap.constEnd(); ++it) {
        const Skin &source = m_document->skins.at(it.key());
        Resource *skinNode = it.value();

        QList<Object *> joints;
        QList<QMatrix4x4> inverseBindPoses;
        joints.reserve(source.joints.size());

        const QList<float> ibmData = QSSGGltfAccessorReader::readAsFloats(*m_document, source.inverseBindMatrices);
        const bool hasBindMatrices = ibmData.size() >= source.joints.size() * 16;

        for (qsizetype jointIndex = 0; jointIndex < source.joints.size(); ++jointIndex) {
            Node *jointNode = m_nodeMap.value(source.joints.at(jointIndex), nullptr);
            if (!jointNode) {
                qCWarning(lcQuick3DGltf) << "Skin" << it.key() << "joint" << jointIndex
                                         << "references a node outside the scene; the skin is dropped";
                break;
            }
            joints.push_back(jointNode);
            if (hasBindMatrices) {
                // glTF matrices are column-major; QMatrix4x4(float*) is row-major
                inverseBindPoses.append(QMatrix4x4(ibmData.constData() + jointIndex * 16).transposed());
            } else {
                inverseBindPoses.append(QMatrix4x4());
            }
        }

        if (joints.size() != source.joints.size()) {
            dropped.insert(skinNode);
            m_component->removeResource(skinNode);
            continue;
        }
        setReferences(*skinNode, "joints", joints);
        if (!inverseBindPoses.isEmpty())
            set(*skinNode, "inverseBindPoses", inverseBindPoses);
    }
    for (const auto &[model, skin] : std::as_const(m_skinnedModels)) {
        if (!dropped.contains(skin))
            setReference(*model, "skin", skin);
    }
}

void GltfSceneConverter::convertAnimations()
{
    using QSSGSceneDescV2::Keyframe;
    using QSSGSceneDescV2::KeyframeGroup;

    enum class ValueType { Number, Vec3, Quaternion };
    const auto makeKey = [](float timeMs, const QVector4D &value, ValueType valueType) {
        Keyframe key;
        key.frame = timeMs;
        switch (valueType) {
        case ValueType::Number:
            key.value = value.x();
            break;
        case ValueType::Vec3:
            key.value = value.toVector3D();
            break;
        case ValueType::Quaternion:
            key.value = QQuaternion(value);
            break;
        }
        return key;
    };
    struct Channel
    {
        Object *target = nullptr;
        QByteArray property;
        QMetaType valueType;
        QList<Keyframe> keys;
    };
    // Timelines animating the same nodes fight over them, so only the first
    // one is enabled, as in RuntimeLoader
    bool firstTimeline = true;

    for (qsizetype animationIndex = 0; animationIndex < m_document->animations.size(); ++animationIndex) {
        const Animation &sourceAnimation = m_document->animations.at(animationIndex);

        const QString animationName = sourceAnimation.name.isEmpty()
                ? u"animation"_s + QString::number(animationIndex)
                : sourceAnimation.name;
        float length = 0.0f;
        QList<Channel> channels;

        for (const AnimationChannel &channel : sourceAnimation.channels) {
            Node *targetNode = m_nodeMap.value(channel.targetNode, nullptr);
            if (!targetNode)
                continue;

            if (channel.path == AnimationChannel::Path::Weights) {
                // Weights are interleaved per key across all targets
                const QList<Resource *> morphTargets = m_morphTargetMap.value(channel.targetNode);
                if (morphTargets.isEmpty())
                    continue;
                const QSSGGltf::Node &sourceNode = m_document->nodes.at(channel.targetNode);
                int sourceTargetCount = 0;
                for (const MeshPrimitive &primitive : m_document->meshes.at(sourceNode.mesh).primitives)
                    sourceTargetCount = qMax(sourceTargetCount, int(primitive.targets.size()));
                if (sourceTargetCount == 0)
                    continue;

                const AnimationSampler &weightSampler = sourceAnimation.samplers.at(channel.sampler);
                // CUBICSPLINE stores in-tangent, value, out-tangent per key
                const bool isCubic = weightSampler.interpolation == AnimationSampler::Interpolation::CubicSpline;
                if (isCubic)
                    qCWarning(lcQuick3DGltf) << "Cubic spline morph weight animation is not supported, using linear";
                const bool isStep = weightSampler.interpolation == AnimationSampler::Interpolation::Step;
                const int valuesPerKey = isCubic ? 3 : 1;
                const QList<float> times = QSSGGltfAccessorReader::readAsFloats(*m_document, weightSampler.input);
                const QList<float> values = QSSGGltfAccessorReader::readAsFloats(*m_document, weightSampler.output);
                const qsizetype keyCount =
                        qMin(qsizetype(times.size()), values.size() / (sourceTargetCount * valuesPerKey));

                for (qsizetype targetIndex = 0; targetIndex < morphTargets.size(); ++targetIndex) {
                    Channel weightChannel;
                    weightChannel.target = morphTargets.at(targetIndex);
                    weightChannel.property = QByteArrayLiteral("weight");
                    weightChannel.valueType = QMetaType::fromType<float>();
                    for (qsizetype key = 0; key < keyCount; ++key) {
                        const qsizetype block = key * valuesPerKey + (isCubic ? 1 : 0);
                        const QVector4D weight(values.value(block * sourceTargetCount + targetIndex), 0.0f, 0.0f, 0.0f);
                        weightChannel.keys.push_back(makeKey(times.at(key) * 1000.0f, weight, ValueType::Number));
                        if (isStep && key + 1 < keyCount) {
                            const float holdTime = times.at(key + 1) * 1000.0f - 1.0f;
                            if (holdTime > times.at(key) * 1000.0f) {
                                weightChannel.keys.push_back(makeKey(holdTime, weight, ValueType::Number));
                            }
                        }
                    }
                    if (weightChannel.keys.isEmpty())
                        continue;
                    length = qMax(length, float(weightChannel.keys.last().frame));
                    channels.push_back(weightChannel);
                }
                continue;
            }

            const AnimationSampler &sampler = sourceAnimation.samplers.at(channel.sampler);
            const QList<float> times = QSSGGltfAccessorReader::readAsFloats(*m_document, sampler.input);
            const QList<float> values = QSSGGltfAccessorReader::readAsFloats(*m_document, sampler.output);
            if (times.isEmpty())
                continue;

            const bool isRotation = channel.path == AnimationChannel::Path::Rotation;
            const int components = isRotation ? 4 : 3;
            const auto valueType = isRotation ? ValueType::Quaternion : ValueType::Vec3;

            // CUBICSPLINE stores in-tangent, value, out-tangent per key
            const int valuesPerKey = sampler.interpolation == AnimationSampler::Interpolation::CubicSpline ? 3 : 1;
            const qsizetype keyCount = qMin(qsizetype(times.size()), values.size() / (components * valuesPerKey));
            if (keyCount == 0)
                continue;

            const auto valueAt = [&](qsizetype key, int part = 0) {
                // part: 0 in-tangent, 1 value, 2 out-tangent
                const qsizetype base = (key * valuesPerKey + (valuesPerKey == 3 ? part : 0)) * components;
                return QVector4D(values.value(base), values.value(base + 1), values.value(base + 2),
                                 components == 4 ? values.value(base + 3) : 0.0f);
            };
            // Keep consecutive keys in one hemisphere for shortest-path interpolation
            QVector4D previousValue;
            const auto fixQuaternionContinuity = [&](QVector4D value) {
                if (isRotation && QVector4D::dotProduct(value, previousValue) < 0.0f)
                    value = -value;
                previousValue = value;
                return value;
            };

            Channel targetChannel;
            targetChannel.target = targetNode;
            targetChannel.property = channel.path == AnimationChannel::Path::Translation
                    ? QByteArrayLiteral("position")
                    : (isRotation ? QByteArrayLiteral("rotation") : QByteArrayLiteral("scale"));
            targetChannel.valueType = isRotation ? QMetaType::fromType<QQuaternion>() : QMetaType::fromType<QVector3D>();

            switch (sampler.interpolation) {
            case AnimationSampler::Interpolation::Linear:
                for (qsizetype key = 0; key < keyCount; ++key)
                    targetChannel.keys.push_back(makeKey(times.at(key) * 1000.0f,
                                                          fixQuaternionContinuity(valueAt(key, 1)), valueType));
                break;
            case AnimationSampler::Interpolation::Step:
                // Hold each value until just before the next key
                for (qsizetype key = 0; key < keyCount; ++key) {
                    const QVector4D value = fixQuaternionContinuity(valueAt(key, 1));
                    targetChannel.keys.push_back(makeKey(times.at(key) * 1000.0f, value, valueType));
                    if (key + 1 < keyCount) {
                        const float holdTime = times.at(key + 1) * 1000.0f - 1.0f;
                        if (holdTime > times.at(key) * 1000.0f)
                            targetChannel.keys.push_back(makeKey(holdTime, value, valueType));
                    }
                }
                break;
            case AnimationSampler::Interpolation::CubicSpline: {
                // Baked at a fixed rate, with a cap against hostile key times
                constexpr qsizetype maxBakedKeys = 100000;
                const float sampleRate = qMax(1.0f, m_options.animationSampleRate);
                const float startTime = times.first();
                const float endTime = times.last();
                if (!qIsFinite(startTime) || !qIsFinite(endTime) || endTime < startTime) {
                    qCWarning(lcQuick3DGltf) << "Ignoring cubic spline animation channel with invalid key times";
                    continue;
                }
                const double idealSamples = std::ceil(double(endTime - startTime) * double(sampleRate));
                const qsizetype sampleCount =
                        qMax(qsizetype(1), qsizetype(qMin(idealSamples, double(maxBakedKeys)))) + 1;
                if (idealSamples > double(maxBakedKeys)) {
                    qCWarning(lcQuick3DGltf) << "Cubic spline animation channel is" << (endTime - startTime)
                                             << "seconds long; baking only" << maxBakedKeys << "keys";
                }
                qsizetype segment = 0;
                for (qsizetype sample = 0; sample < sampleCount; ++sample) {
                    const float t = qMin(startTime + sample / sampleRate, endTime);
                    while (segment + 2 < keyCount && t >= times.at(segment + 1))
                        ++segment;
                    const float t0 = times.at(segment);
                    const float t1 = times.at(qMin(segment + 1, keyCount - 1));
                    const float dt = t1 - t0;
                    QVector4D value;
                    if (dt <= 0.0f || segment + 1 >= keyCount) {
                        value = valueAt(segment, 1);
                    } else {
                        // Cubic Hermite spline as the specification defines it
                        const float u = (t - t0) / dt;
                        const float u2 = u * u, u3 = u2 * u;
                        const QVector4D p0 = valueAt(segment, 1);
                        const QVector4D m0 = valueAt(segment, 2) * dt;
                        const QVector4D p1 = valueAt(segment + 1, 1);
                        const QVector4D m1 = valueAt(segment + 1, 0) * dt;
                        value = (2 * u3 - 3 * u2 + 1) * p0 + (u3 - 2 * u2 + u) * m0
                                + (-2 * u3 + 3 * u2) * p1 + (u3 - u2) * m1;
                    }
                    if (isRotation)
                        value.normalize();
                    targetChannel.keys.push_back(makeKey(t * 1000.0f, fixQuaternionContinuity(value), valueType));
                }
                break;
            }
            }

            if (targetChannel.keys.isEmpty())
                continue;

            length = qMax(length, float(targetChannel.keys.last().frame));
            channels.push_back(targetChannel);
        }

        if (channels.isEmpty())
            continue;

        // Key times are in milliseconds
        const int duration = qCeil(length);
        Resource *timeline = addResource(QByteArrayLiteral("Timeline"));
        timeline->setModule(QByteArrayLiteral("QtQuick.Timeline"));
        setName(*timeline, animationName);
        timeline->setProperty("startFrame", 0.0);
        timeline->setProperty("endFrame", double(duration));
        timeline->setProperty("currentFrame", 0.0);
        timeline->setProperty("enabled", firstTimeline);
        timeline->setMetadata({ { u"fps"_s, 1000.0 } });
        firstTimeline = false;

        auto clip = std::make_unique<Object>(QByteArrayLiteral("TimelineAnimation"));
        clip->setModule(QByteArrayLiteral("QtQuick.Timeline"));
        clip->setProperty("from", 0.0);
        clip->setProperty("to", double(duration));
        clip->setProperty("duration", duration);
        clip->setProperty("loops", -2); // Animation.Infinite
        clip->setProperty("running", true);
        timeline->addOwned(QByteArrayLiteral("animations"), std::move(clip));

        for (const Channel &channel : std::as_const(channels)) {
            auto group = std::make_unique<KeyframeGroup>();
            group->setTargetId(QByteArray()); // Set with the ids, in assignIds()
            group->setTargetProperty(channel.property);
            group->setValueType(channel.valueType);
            group->setKeys(channel.keys);
            m_groupTargets.append({ group.get(), channel.target });
            timeline->addOwned(QByteArrayLiteral("keyframeGroups"), std::move(group));
        }
    }
}

// Only exposes the protected calculateTableEntryFromQuaternion()
struct InstanceTableEntryBuilder : QQuick3DInstancing
{
    using QQuick3DInstancing::calculateTableEntryFromQuaternion;
};

// Returns null when there are no usable transform attributes
GltfSceneConverter::Resource *GltfSceneConverter::convertInstancing(const QSSGGltf::Node &source)
{
    const QList<float> translations = QSSGGltfAccessorReader::readAsFloats(*m_document, source.instanceTranslation);
    const QList<float> rotations = QSSGGltfAccessorReader::readAsFloats(*m_document, source.instanceRotation);
    const QList<float> scales = QSSGGltfAccessorReader::readAsFloats(*m_document, source.instanceScale);

    const auto typeMatches = [this](int accessor, QSSGGltf::Accessor::Type expected, const char *what) {
        if (accessor < 0)
            return true;
        const QSSGGltf::Accessor::Type actual = m_document->accessors.at(accessor).type;
        if (actual == expected)
            return true;
        qCWarning(lcQuick3DGltf) << "Ignoring instancing attribute" << what << "with unexpected accessor type";
        return false;
    };
    const bool haveTranslation = typeMatches(source.instanceTranslation, QSSGGltf::Accessor::Type::Vec3,
                                             "TRANSLATION");
    const bool haveRotation = typeMatches(source.instanceRotation, QSSGGltf::Accessor::Type::Vec4, "ROTATION");
    const bool haveScale = typeMatches(source.instanceScale, QSSGGltf::Accessor::Type::Vec3, "SCALE");

    // Counts must match; use the smallest
    qsizetype count = -1;
    const auto considerCount = [&count](qsizetype attributeCount) {
        if (attributeCount >= 0)
            count = count < 0 ? attributeCount : qMin(count, attributeCount);
    };
    if (source.instanceTranslation >= 0 && haveTranslation)
        considerCount(translations.size() / 3);
    if (source.instanceRotation >= 0 && haveRotation)
        considerCount(rotations.size() / 4);
    if (source.instanceScale >= 0 && haveScale)
        considerCount(scales.size() / 3);
    if (count < 0)
        return nullptr;

    QByteArray table;
    table.reserve(count * qsizetype(sizeof(QQuick3DInstancing::InstanceTableEntry)));
    for (qsizetype i = 0; i < count; ++i) {
        QVector3D position;
        QVector3D scale { 1.0f, 1.0f, 1.0f };
        QQuaternion rotation;
        if (source.instanceTranslation >= 0 && haveTranslation)
            position = QVector3D(translations.at(i * 3), translations.at(i * 3 + 1), translations.at(i * 3 + 2));
        if (source.instanceRotation >= 0 && haveRotation) {
            // glTF quaternions are (x, y, z, w)
            rotation = QQuaternion(rotations.at(i * 4 + 3), rotations.at(i * 4), rotations.at(i * 4 + 1),
                                   rotations.at(i * 4 + 2));
        }
        if (source.instanceScale >= 0 && haveScale)
            scale = QVector3D(scales.at(i * 3), scales.at(i * 3 + 1), scales.at(i * 3 + 2));
        const auto entry = InstanceTableEntryBuilder::calculateTableEntryFromQuaternion(position, scale, rotation,
                                                                                        QColor(Qt::white), {});
        table.append(reinterpret_cast<const char *>(&entry), sizeof(entry));
    }

    Resource *instancing = addResource(QByteArrayLiteral("FileInstancing"));
    if (!source.name.isEmpty())
        setName(*instancing, source.name);
    m_instanceTables.append({ instancing, table });
    return instancing;
}

void GltfSceneConverter::processNode(int nodeIndex, Node &parent)
{
    const QSSGGltf::Node &source = m_document->nodes.at(nodeIndex);

    if (int(source.camera >= 0) + int(source.mesh >= 0) + int(source.light >= 0) > 1) {
        qCWarning(lcQuick3DGltf) << "Node" << nodeIndex << "has more than one of a camera, mesh and light;"
                                 << "only its" << (source.camera >= 0 ? "camera" : "mesh") << "is imported";
    }

    // The node's transform goes on a parent, so that the model as its own
    // instance root applies the instance transforms before it
    const bool instanced = source.hasInstancing && source.camera < 0 && source.mesh >= 0;
    if (source.hasInstancing && !instanced)
        qCWarning(lcQuick3DGltf) << "Ignoring instancing on node" << nodeIndex << "without a mesh";

    if (instanced) {
        Node *target = addNode(parent, QByteArrayLiteral("Node"));
        m_nodeMap.insert(nodeIndex, target);
        Node *instancedModel = addNode(*target, QByteArrayLiteral("Model"));
        setModelProperties(*instancedModel, source, nodeIndex);
        if (Resource *instancing = convertInstancing(source)) {
            setReference(*instancedModel, "instancing", instancing);
            setReference(*instancedModel, "instanceRoot", instancedModel);
        }
        // The name goes on the parent, which the node's children attach to
        setNodeProperties(*target, source);
        for (const int child : source.children)
            processNode(child, *target);
        return;
    }

    Node *target = createSceneNode(source, parent);
    m_nodeMap.insert(nodeIndex, target);

    if (source.camera >= 0)
        setCameraProperties(*target, m_document->cameras.at(source.camera));
    else if (source.mesh >= 0)
        setModelProperties(*target, source, nodeIndex);
    else if (source.light >= 0)
        setLightProperties(*target, m_document->lights.at(source.light));

    setNodeProperties(*target, source);

    for (const int child : source.children)
        processNode(child, *target);
}

GltfSceneConverter::Node *GltfSceneConverter::createSceneNode(const QSSGGltf::Node &node, Node &parent)
{
    if (node.camera >= 0) {
        const Camera &camera = m_document->cameras.at(node.camera);
        return addNode(parent, camera.type == Camera::Type::Orthographic ? QByteArrayLiteral("OrthographicCamera")
                                                                         : QByteArrayLiteral("PerspectiveCamera"));
    }

    if (node.mesh >= 0)
        return addNode(parent, QByteArrayLiteral("Model"));

    if (node.light >= 0) {
        const Light &light = m_document->lights.at(node.light);
        if (light.type == Light::Type::Point)
            return addNode(parent, QByteArrayLiteral("PointLight"));
        if (light.type == Light::Type::Spot)
            return addNode(parent, QByteArrayLiteral("SpotLight"));
        return addNode(parent, QByteArrayLiteral("DirectionalLight"));
    }

    return addNode(parent, QByteArrayLiteral("Node"));
}

void GltfSceneConverter::setNodeProperties(Node &target, const QSSGGltf::Node &source)
{
    if (!hasName(target))
        setName(target, source.name.isEmpty() ? QString::fromUtf8(target.typeName()) : source.name);

    QVector3D translation = source.translation;
    QQuaternion rotation = source.rotation;
    QVector3D scale = source.scale;
    if (source.hasMatrix)
        decomposeMatrix(source.matrix, translation, rotation, scale);

    if (!m_options.designStudioWorkarounds) {
        set(target, "position", translation);
    } else {
        set(target, "x", translation.x());
        set(target, "y", translation.y());
        set(target, "z", translation.z());
    }

    set(target, "rotation", rotation);
    set(target, "scale", scale);

    // KHR_node_visibility
    if (!source.visible)
        set(target, "visible", false);
}

void GltfSceneConverter::setModelProperties(Node &target, const QSSGGltf::Node &source, int nodeIndex)
{
    const Mesh &mesh = m_document->meshes.at(source.mesh);

    // glTF meshes referenced from several nodes share one mesh payload
    QString meshPayload = m_meshMap.value(source.mesh);
    QList<int> usedPrimitives;
    if (meshPayload.isEmpty()) {
        BuiltMesh &builtMesh = m_builtMeshes[source.mesh];
        usedPrimitives = builtMesh.usedPrimitives;
        if (!builtMesh.mesh.isValid()) {
            qCWarning(lcQuick3DGltf) << "No usable geometry in mesh" << source.mesh;
            return;
        }
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        if (builtMesh.mesh.save(&buffer) == 0) {
            qCWarning(lcQuick3DGltf) << "Cannot store the data of mesh" << source.mesh;
            return;
        }
        builtMesh.mesh = QSSGMesh::Mesh();
        const QString meshName = mesh.name.isEmpty() ? u"mesh"_s + QString::number(source.mesh) : mesh.name;
        meshPayload = m_importNames.payload(u"meshes/"_s, meshName, u".mesh"_s);
        m_component->setPayload(meshPayload, data);
        m_meshMap.insert(source.mesh, meshPayload);
        m_meshUsedPrimitives.insert(source.mesh, usedPrimitives);
        m_meshMorphInfo.insert(source.mesh, builtMesh.morphInfo);
    } else {
        usedPrimitives = m_meshUsedPrimitives.value(source.mesh);
    }

    target.setProperty("source", QSSGSceneDescV2::Component::payloadUrl(meshPayload),
                       QSSGSceneDescV2::Property::IsUrl);

    if (source.skin >= 0) {
        // Joints are filled in, and the skin referenced, by convertSkins()
        Resource *skinNode = m_skinMap.value(source.skin, nullptr);
        if (!skinNode) {
            skinNode = addResource(QByteArrayLiteral("Skin"));
            m_skinMap.insert(source.skin, skinNode);
        }
        m_skinnedModels.append({ &target, skinNode });
    }

    // Node weights override the mesh defaults
    const GltfMorphTargetInfo morphInfo = m_meshMorphInfo.value(source.mesh);
    if (morphInfo.count > 0) {
        QQuick3DMorphTarget::MorphTargetAttributes attributes;
        if (morphInfo.hasPositions)
            attributes |= QQuick3DMorphTarget::MorphTargetAttribute::Position;
        if (morphInfo.hasNormals)
            attributes |= QQuick3DMorphTarget::MorphTargetAttribute::Normal;
        if (morphInfo.hasTangents)
            attributes |= QQuick3DMorphTarget::MorphTargetAttribute::Tangent;

        const QList<float> &weights = source.weights.isEmpty() ? mesh.weights : source.weights;
        QList<Object *> morphTargets;
        QList<Resource *> morphTargetList;
        morphTargets.reserve(morphInfo.count);
        for (int targetIndex = 0; targetIndex < morphInfo.count; ++targetIndex) {
            Resource *morphNode = addResource(QByteArrayLiteral("MorphTarget"));
            set(*morphNode, "weight", weights.value(targetIndex, 0.0f));
            set(*morphNode, "attributes", attributes);
            morphTargets.push_back(morphNode);
            morphTargetList.append(morphNode);
        }
        setReferences(target, "morphTargets", morphTargets);
        m_morphTargetMap.insert(nodeIndex, morphTargetList);
    }

    // One material per subset, in subset order
    QList<Object *> materials;
    materials.reserve(usedPrimitives.size());
    for (const int primitiveIndex : std::as_const(usedPrimitives)) {
        const auto &primitive = mesh.primitives.at(primitiveIndex);
        materials.push_back(ensureMaterial(primitive.effectiveMaterial(m_options.materialVariantIndex)));
    }

    // Record every variant's materials for models that vary, unless one
    // variant is baked; the model's own materials are the defaults
    const bool modelVaries = std::any_of(usedPrimitives.cbegin(), usedPrimitives.cend(),
                                         [&mesh](int primitiveIndex) {
                                             return !mesh.primitives.at(primitiveIndex).variantMappings.isEmpty();
                                         });
    if (modelVaries && !m_materialVariants.isEmpty()) {
        for (int variant = 0; variant < m_materialVariants.size(); ++variant) {
            QList<Object *> variantList;
            variantList.reserve(usedPrimitives.size());
            for (const int primitiveIndex : std::as_const(usedPrimitives))
                variantList.append(ensureMaterial(mesh.primitives.at(primitiveIndex).effectiveMaterial(variant)));
            m_variantMaterials[&target].append(variantList);
        }
    }

    setReferences(target, "materials", materials);
}

GltfSceneConverter::Resource *GltfSceneConverter::ensureMaterial(int materialIndex)
{
    if (Resource *material = m_materialMap.value(materialIndex, nullptr))
        return material;

    // KHR_materials_pbrSpecularGlossiness
    const bool specularGlossy = materialIndex >= 0 && m_document->materials.at(materialIndex).specularGlossiness;
    Resource *material = addResource(specularGlossy ? QByteArrayLiteral("SpecularGlossyMaterial")
                                                    : QByteArrayLiteral("PrincipledMaterial"));

    if (materialIndex >= 0) {
        setMaterialProperties(*material, m_document->materials.at(materialIndex));
    } else {
        // The specification's default material: white, fully metallic, fully rough
        setName(*material, u"defaultMaterial"_s);
        set(*material, "metalness", 1.0f);
        set(*material, "roughness", 1.0f);
    }

    m_materialMap.insert(materialIndex, material);
    return material;
}

void GltfSceneConverter::setMaterialProperties(Resource &target, const QSSGGltf::Material &source)
{
    if (!hasName(target))
        setName(target, source.name.isEmpty() ? QString::fromUtf8(target.typeName()) : source.name);

    if (target.typeName() == "SpecularGlossyMaterial") {
        setSpecularGlossyProperties(target, source);
        return;
    }

    // glTF factors are linear, Qt Quick colors are sRGB
    const QColor baseColor = QSSGUtils::color::linearTosRGB(source.baseColorFactor);
    set(target, "baseColor", baseColor);

    if (auto *baseColorTexture = ensureTexture(source.baseColorTexture)) {
        setReference(target, "baseColorMap", baseColorTexture);
        set(target, "opacityChannel", QQuick3DPrincipledMaterial::TextureChannelMapping::A);
    }

    set(target, "metalness", source.metallicFactor);
    set(target, "roughness", source.roughnessFactor);

    if (auto *metallicRoughnessTexture = ensureTexture(source.metallicRoughnessTexture)) {
        setReference(target, "metalnessMap", metallicRoughnessTexture);
        set(target, "metalnessChannel", QQuick3DPrincipledMaterial::TextureChannelMapping::B);
        setReference(target, "roughnessMap", metallicRoughnessTexture);
        set(target, "roughnessChannel", QQuick3DPrincipledMaterial::TextureChannelMapping::G);
    }

    if (auto *normalTexture = ensureTexture(source.normalTexture)) {
        setReference(target, "normalMap", normalTexture);
        set(target, "normalStrength", source.normalTexture.scaleOrStrength);
    }

    if (auto *occlusionTexture = ensureTexture(source.occlusionTexture)) {
        setReference(target, "occlusionMap", occlusionTexture);
        set(target, "occlusionChannel", QQuick3DPrincipledMaterial::TextureChannelMapping::R);
        set(target, "occlusionAmount", source.occlusionTexture.scaleOrStrength);
    }

    if (auto *emissiveTexture = ensureTexture(source.emissiveTexture))
        setReference(target, "emissiveMap", emissiveTexture);
    // KHR_materials_emissive_strength
    const QVector3D emissiveFactor = source.emissiveFactor * source.emissiveStrength.value_or(1.0f);
    if (!emissiveFactor.isNull())
        set(target, "emissiveFactor", emissiveFactor);

    if (source.doubleSided) {
        set(target, "cullMode", QQuick3DPrincipledMaterial::CullMode::NoCulling);
    }

    if (source.alphaMode == QSSGGltf::Material::AlphaMode::Mask) {
        set(target, "alphaMode", QQuick3DPrincipledMaterial::AlphaMode::Mask);
        set(target, "alphaCutoff", source.alphaCutoff);
        // Masked materials need the opaque prepass depth draw mode to render correctly
        set(target, "depthDrawMode", QQuick3DMaterial::OpaquePrePassDepthDraw);
    } else if (source.alphaMode == QSSGGltf::Material::AlphaMode::Blend) {
        set(target, "alphaMode", QQuick3DPrincipledMaterial::AlphaMode::Blend);
    } else {
        set(target, "alphaMode", QQuick3DPrincipledMaterial::AlphaMode::Opaque);
    }

    // KHR_materials_unlit
    if (source.unlit) {
        set(target, "lighting", QQuick3DPrincipledMaterial::Lighting::NoLighting);
    }

    // KHR_materials_clearcoat
    if (source.clearcoat) {
        const QSSGGltf::Material::Clearcoat &clearcoat = *source.clearcoat;
        set(target, "clearcoatAmount", clearcoat.clearcoatFactor);
        set(target, "clearcoatRoughnessAmount", clearcoat.clearcoatRoughnessFactor);
        if (auto *clearcoatTexture = ensureTexture(clearcoat.clearcoatTexture))
            setReference(target, "clearcoatMap", clearcoatTexture);
        if (auto *clearcoatRoughnessTexture = ensureTexture(clearcoat.clearcoatRoughnessTexture)) {
            setReference(target, "clearcoatRoughnessMap", clearcoatRoughnessTexture);
        }
        if (auto *clearcoatNormalTexture = ensureTexture(clearcoat.clearcoatNormalTexture)) {
            setReference(target, "clearcoatNormalMap", clearcoatNormalTexture);
            set(target, "clearcoatNormalStrength", clearcoat.clearcoatNormalTexture.scaleOrStrength);
        }
    }

    // KHR_materials_transmission
    if (source.transmission) {
        set(target, "transmissionFactor", source.transmission->transmissionFactor);
        if (auto *transmissionTexture = ensureTexture(source.transmission->transmissionTexture))
            setReference(target, "transmissionMap", transmissionTexture);
    }

    // KHR_materials_volume (only meaningful together with transmission)
    if (source.volume) {
        const QSSGGltf::Material::Volume &volume = *source.volume;
        set(target, "thicknessFactor", volume.thicknessFactor);
        if (auto *thicknessTexture = ensureTexture(volume.thicknessTexture))
            setReference(target, "thicknessMap", thicknessTexture);
        if (volume.attenuationDistance > 0.0f) {
            set(target, "attenuationDistance", volume.attenuationDistance);
        }
        set(target, "attenuationColor",
            QSSGUtils::color::linearTosRGB(QVector4D(volume.attenuationColor, 1.0f)));
    }

    // KHR_materials_ior
    if (source.ior)
        set(target, "indexOfRefraction", *source.ior);

    // KHR_materials_specular; the color factor and strength alpha are not representable
    if (source.specular) {
        const QSSGGltf::Material::Specular &specular = *source.specular;
        set(target, "specularAmount", specular.specularFactor);
        if (auto *specularColorTexture = ensureTexture(specular.specularColorTexture))
            setReference(target, "specularMap", specularColorTexture);
        if (specular.specularColorFactor != QVector3D(1.0f, 1.0f, 1.0f))
            qCWarning(lcQuick3DGltf) << "KHR_materials_specular specularColorFactor is not supported";
        if (specular.specularTexture.isSet())
            qCWarning(lcQuick3DGltf) << "KHR_materials_specular specularTexture is not supported";
    }

    // KHR_materials_sheen
    if (source.sheen) {
        const QSSGGltf::Material::Sheen &sheen = *source.sheen;
        set(target, "sheenColor", QSSGUtils::color::linearTosRGB(QVector4D(sheen.sheenColorFactor, 1.0f)));
        set(target, "sheenRoughness", sheen.sheenRoughnessFactor);
        if (auto *sheenColorTexture = ensureTexture(sheen.sheenColorTexture))
            setReference(target, "sheenColorMap", sheenColorTexture);
        // Alpha, the default channel
        if (auto *sheenRoughnessTexture = ensureTexture(sheen.sheenRoughnessTexture)) {
            setReference(target, "sheenRoughnessMap", sheenRoughnessTexture);
        }
    }

    // KHR_materials_anisotropy
    if (source.anisotropy) {
        const QSSGGltf::Material::Anisotropy &anisotropy = *source.anisotropy;
        set(target, "anisotropyStrength", anisotropy.anisotropyStrength);
        // Radians in glTF, degrees in Qt Quick 3D
        set(target, "anisotropyRotation", qRadiansToDegrees(anisotropy.anisotropyRotation));
        if (auto *anisotropyTexture = ensureTexture(anisotropy.anisotropyTexture))
            setReference(target, "anisotropyMap", anisotropyTexture);
    }

    // KHR_materials_iridescence
    if (source.iridescence) {
        const QSSGGltf::Material::Iridescence &iridescence = *source.iridescence;
        set(target, "iridescenceFactor", iridescence.iridescenceFactor);
        set(target, "iridescenceIndexOfRefraction", iridescence.iridescenceIor);
        set(target, "iridescenceThicknessMinimum", iridescence.iridescenceThicknessMinimum);
        set(target, "iridescenceThicknessMaximum", iridescence.iridescenceThicknessMaximum);
        // Red and green, the default channels
        if (auto *iridescenceTexture = ensureTexture(iridescence.iridescenceTexture))
            setReference(target, "iridescenceMap", iridescenceTexture);
        if (auto *thicknessTexture = ensureTexture(iridescence.iridescenceThicknessTexture)) {
            setReference(target, "iridescenceThicknessMap", thicknessTexture);
        }
    }

    // KHR_materials_dispersion, which requires KHR_materials_volume
    if (source.dispersion)
        set(target, "dispersion", *source.dispersion);
}

void GltfSceneConverter::setSpecularGlossyProperties(Resource &target, const QSSGGltf::Material &source)
{
    const QSSGGltf::Material::SpecularGlossiness &specularGlossiness = *source.specularGlossiness;

    const QColor albedo = QSSGUtils::color::linearTosRGB(specularGlossiness.diffuseFactor);
    set(target, "albedoColor", albedo);

    if (auto *albedoTexture = ensureTexture(specularGlossiness.diffuseTexture)) {
        setReference(target, "albedoMap", albedoTexture);
        set(target, "opacityChannel", QQuick3DSpecularGlossyMaterial::TextureChannelMapping::A);
    }

    const QColor specularColor = QSSGUtils::color::linearTosRGB(
            QVector4D(specularGlossiness.specularFactor, 1.0f));
    set(target, "specularColor", specularColor);
    set(target, "glossiness", specularGlossiness.glossinessFactor);

    if (auto *specularGlossinessTexture = ensureTexture(specularGlossiness.specularGlossinessTexture)) {
        setReference(target, "specularMap", specularGlossinessTexture);
        setReference(target, "glossinessMap", specularGlossinessTexture);
        set(target, "glossinessChannel", QQuick3DSpecularGlossyMaterial::TextureChannelMapping::A);
    }

    if (auto *normalTexture = ensureTexture(source.normalTexture)) {
        setReference(target, "normalMap", normalTexture);
        set(target, "normalStrength", source.normalTexture.scaleOrStrength);
    }

    if (auto *occlusionTexture = ensureTexture(source.occlusionTexture)) {
        setReference(target, "occlusionMap", occlusionTexture);
        set(target, "occlusionChannel", QQuick3DSpecularGlossyMaterial::TextureChannelMapping::R);
        set(target, "occlusionAmount", source.occlusionTexture.scaleOrStrength);
    }

    if (auto *emissiveTexture = ensureTexture(source.emissiveTexture))
        setReference(target, "emissiveMap", emissiveTexture);
    const QVector3D emissiveFactor = source.emissiveFactor * source.emissiveStrength.value_or(1.0f);
    if (!emissiveFactor.isNull())
        set(target, "emissiveFactor", emissiveFactor);

    if (source.doubleSided) {
        set(target, "cullMode", QQuick3DSpecularGlossyMaterial::CullMode::NoCulling);
    }

    if (source.alphaMode == QSSGGltf::Material::AlphaMode::Mask) {
        set(target, "alphaMode", QQuick3DSpecularGlossyMaterial::AlphaMode::Mask);
        set(target, "alphaCutoff", source.alphaCutoff);
        set(target, "depthDrawMode", QQuick3DMaterial::OpaquePrePassDepthDraw);
    } else if (source.alphaMode == QSSGGltf::Material::AlphaMode::Blend) {
        set(target, "alphaMode", QQuick3DSpecularGlossyMaterial::AlphaMode::Blend);
    } else {
        set(target, "alphaMode", QQuick3DSpecularGlossyMaterial::AlphaMode::Opaque);
    }

    if (source.unlit) {
        set(target, "lighting", QQuick3DSpecularGlossyMaterial::Lighting::NoLighting);
    }
}

GltfSceneConverter::Resource *GltfSceneConverter::ensureTexture(const QSSGGltf::TextureInfo &textureInfo)
{
    if (!textureInfo.isSet() || textureInfo.index >= m_document->textures.size())
        return nullptr;

    const QSSGGltf::Texture &texture = m_document->textures.at(textureInfo.index);
    // EXT_texture_webp, keeping the regular source as the fallback
    const bool webpSupported = isWebpSupported();
    const int sourceImage = (texture.webpSource >= 0 && (webpSupported || texture.source < 0))
            ? texture.webpSource
            : texture.source;
    if (sourceImage >= 0 && sourceImage == texture.webpSource && !webpSupported) {
        qCWarning(lcQuick3DGltf) << "Texture" << textureInfo.index
                                 << "has only a WebP image, but no WebP image plugin is available";
    }
    if (sourceImage < 0 || sourceImage >= m_document->images.size()) {
        qCWarning(lcQuick3DGltf) << "Texture" << textureInfo.index << "has no image source";
        return nullptr;
    }

    const int texCoord = textureInfo.transform && textureInfo.transform->texCoord >= 0
            ? textureInfo.transform->texCoord
            : textureInfo.texCoord;

    // Textures differing in texCoord or transform cannot be shared
    QByteArray key;
    key += QByteArray::number(textureInfo.index);
    key += ':' + QByteArray::number(texCoord);
    if (textureInfo.transform) {
        const QSSGGltf::TextureTransform &transform = *textureInfo.transform;
        key += ':' + QByteArray::number(transform.offset.x()) + ',' + QByteArray::number(transform.offset.y());
        key += ':' + QByteArray::number(transform.scale.x()) + ',' + QByteArray::number(transform.scale.y());
        key += ':' + QByteArray::number(transform.rotation);
    }
    if (auto *cached = m_textureMap.value(key, nullptr))
        return cached;

    const QSSGGltf::Image &image = m_document->images.at(sourceImage);

    // A data: URI would put the whole payload into the name
    QString textureName;
    if (!QSSGGltfResourceResolver::isDataUri(image.uri))
        textureName = image.uri;
    if (textureName.isEmpty())
        textureName = texture.name.isEmpty() ? image.name : texture.name;

    Resource *sceneTexture = addResource(QByteArrayLiteral("Texture"));
    if (!textureName.isEmpty())
        setName(*sceneTexture, textureName);
    m_textureMap.insert(key, sceneTexture);

    set(*sceneTexture, "mappingMode", QQuick3DTexture::MappingMode::UV);
    if (texCoord > 0) {
        // Quick3D supports two texture coordinate sets
        set(*sceneTexture, "indexUV", qMin(texCoord, 1));
    }

    QSSGGltf::Sampler sampler;
    if (texture.sampler >= 0 && texture.sampler < m_document->samplers.size())
        sampler = m_document->samplers.at(texture.sampler);

    static const auto asQtTilingMode = [](int mode) {
        switch (mode) {
        case QSSGGltf::Sampler::ClampToEdge:
            return QQuick3DTexture::TilingMode::ClampToEdge;
        case QSSGGltf::Sampler::MirroredRepeat:
            return QQuick3DTexture::TilingMode::MirroredRepeat;
        case QSSGGltf::Sampler::Repeat:
        default:
            return QQuick3DTexture::TilingMode::Repeat;
        }
    };
    set(*sceneTexture, "tilingModeHorizontal", asQtTilingMode(sampler.wrapS));
    set(*sceneTexture, "tilingModeVertical", asQtTilingMode(sampler.wrapT));

    set(*sceneTexture, "magFilter", sampler.magFilter == QSSGGltf::Sampler::Nearest ? QQuick3DTexture::Filter::Nearest
                                                      : QQuick3DTexture::Filter::Linear);

    auto minFilter = QQuick3DTexture::Filter::Linear;
    auto mipFilter = m_options.generateMipMaps ? QQuick3DTexture::Filter::Linear : QQuick3DTexture::Filter::None;
    switch (sampler.minFilter) {
    case QSSGGltf::Sampler::Nearest:
        minFilter = QQuick3DTexture::Filter::Nearest;
        break;
    case QSSGGltf::Sampler::NearestMipMapNearest:
        minFilter = QQuick3DTexture::Filter::Nearest;
        mipFilter = QQuick3DTexture::Filter::Nearest;
        break;
    case QSSGGltf::Sampler::LinearMipMapNearest:
        mipFilter = QQuick3DTexture::Filter::Nearest;
        break;
    case QSSGGltf::Sampler::NearestMipMapLinear:
        minFilter = QQuick3DTexture::Filter::Nearest;
        mipFilter = QQuick3DTexture::Filter::Linear;
        break;
    case QSSGGltf::Sampler::LinearMipMapLinear:
        mipFilter = QQuick3DTexture::Filter::Linear;
        break;
    case QSSGGltf::Sampler::Linear:
    default:
        break;
    }
    set(*sceneTexture, "minFilter", minFilter);
    if (mipFilter != QQuick3DTexture::Filter::None) {
        set(*sceneTexture, "generateMipmaps", true);
        set(*sceneTexture, "mipFilter", mipFilter);
    }

    // KHR_texture_transform, applied around the flipped V origin
    if (textureInfo.transform) {
        const QSSGGltf::TextureTransform &transform = *textureInfo.transform;
        set(*sceneTexture, "pivotV", 1.0f);
        set(*sceneTexture, "positionU", transform.offset.x());
        set(*sceneTexture, "positionV", -transform.offset.y());
        set(*sceneTexture, "rotationUV", float(qRadiansToDegrees(transform.rotation)));
        set(*sceneTexture, "scaleU", transform.scale.x());
        set(*sceneTexture, "scaleV", transform.scale.y());
    }

    // Image data: external file, or embedded in a buffer view or data: URI
    QUrl source;
    const bool isEmbedded = image.bufferView >= 0 || QSSGGltfResourceResolver::isDataUri(image.uri);
    if (!isEmbedded) {
        QString relativePath = image.uri;
        relativePath.replace(QLatin1Char('\\'), QLatin1Char('/'));
        const QString resolved = QSSGGltfResourceResolver::resolveFilePath(relativePath, QString());
        if (resolved.isEmpty()) {
            qCWarning(lcQuick3DGltf) << "Ignoring image URI outside the asset directory:" << image.uri;
            return sceneTexture;
        }
        const QString path = QDir(m_document->baseDir).absoluteFilePath(resolved);
        if (m_options.referenceImageFiles)
            source = QSSGSceneDescV2::fileUrl(path);
        else if (const QString payload = filePayload(path); !payload.isEmpty())
            source = QSSGSceneDescV2::Component::payloadUrl(payload);
    } else if (const QString payload = imagePayload(sourceImage, image); !payload.isEmpty()) {
        source = QSSGSceneDescV2::Component::payloadUrl(payload);
    }
    if (source.isValid())
        sceneTexture->setProperty("source", source, QSSGSceneDescV2::Property::IsUrl);
    return sceneTexture;
}

// The image file, carried in the description
QString GltfSceneConverter::filePayload(const QString &path)
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (const auto it = m_filePayloads.constFind(canonical); !canonical.isEmpty() && it != m_filePayloads.cend())
        return it.value();
    QFile file(canonical);
    if (canonical.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        qCWarning(lcQuick3DGltf) << "Cannot read image" << path;
        return QString();
    }
    const QFileInfo info(canonical);
    const QString name = m_importNames.payload(u"maps/"_s, info.completeBaseName(),
                                               info.suffix().isEmpty() ? QString() : u'.' + info.suffix());
    m_component->setPayload(name, file.readAll());
    m_filePayloads.insert(canonical, name);
    return name;
}

// An image embedded in a buffer view or a data: URI
QString GltfSceneConverter::imagePayload(int imageIndex, const QSSGGltf::Image &image)
{
    if (const auto it = m_imagePayloads.constFind(imageIndex); it != m_imagePayloads.cend())
        return it.value();
    QByteArray imageData;
    QString mimeType = image.mimeType;
    if (image.bufferView >= 0) {
        const QSSGGltf::BufferView &view = m_document->bufferViews.at(image.bufferView);
        imageData = m_document->buffers.at(view.buffer).data.mid(view.byteOffset, view.byteLength);
    } else {
        QString error;
        imageData = QSSGGltfResourceResolver::decodeDataUri(image.uri, &error);
        if (mimeType.isEmpty()) {
            const qsizetype header = image.uri.indexOf(QLatin1Char(','));
            // data:<mediatype>[;base64], drop any parameters
            mimeType = image.uri.mid(5, header - 5).section(QLatin1Char(';'), 0, 0);
        }
    }
    if (imageData.isEmpty()) {
        qCWarning(lcQuick3DGltf) << "Failed to load embedded image" << imageIndex;
        return QString();
    }

    // The format hint doubles as the file suffix
    QString format = mimeType.section(QLatin1Char('/'), 1, 1).trimmed().toLower();
    if (format == u"jpeg")
        format = u"jpg"_s;
    else if (format.isEmpty() || format.size() > 4)
        format = u"png"_s;
    const QString name = m_importNames.payload(u"maps/"_s, u"texture"_s, u'.' + format);
    m_component->setPayload(name, imageData);
    m_imagePayloads.insert(imageIndex, name);
    return name;
}

void GltfSceneConverter::setLightProperties(Node &target, const QSSGGltf::Light &source)
{
    // Brightness is the largest component of color * intensity.
    // glTF colors are linear, Qt Quick colors are sRGB
    const QVector3D scaledColor = source.color * source.intensity;
    const float brightness = qMax(qMax(1.0f, scaledColor.x()), qMax(scaledColor.y(), scaledColor.z()));
    const QColor color = QSSGUtils::color::linearTosRGB(QVector4D(scaledColor / brightness, 1.0f));
    set(target, "color", color);
    set(target, "brightness", brightness);

    // Inverse square falloff, scaled for Quick3D units
    if (source.type == Light::Type::Point) {
        set(target, "linearFade", 0.0f);
        set(target, "quadraticFade", 10000.0f);
    } else if (source.type == Light::Type::Spot) {
        set(target, "linearFade", 0.0f);
        set(target, "quadraticFade", 10000.0f);
        // glTF cone angles are half angles from the center axis
        set(target, "coneAngle", float(qRadiansToDegrees(source.outerConeAngle) * 2.0));
        set(target, "innerConeAngle", float(qRadiansToDegrees(source.innerConeAngle) * 2.0));
    }
}

void GltfSceneConverter::setCameraProperties(Node &target, const QSSGGltf::Camera &source)
{
    if (target.typeName() == "PerspectiveCamera") {
        set(target, "clipNear", source.znear);
        // zfar 0 means infinite in glTF; pick a generous finite plane
        const float clipFar = source.zfar > 0.0f ? source.zfar : 10000.0f;
        set(target, "clipFar", clipFar);
        set(target, "fieldOfView", float(qRadiansToDegrees(source.yfov)));
    } else {
        set(target, "clipNear", source.znear);
        // Required by the specification, but not enforced by the parser
        const float clipFar = source.zfar > 0.0f ? source.zfar : 10000.0f;
        set(target, "clipFar", clipFar);
        // xmag/ymag are half the orthographic view size in scene units
        set(target, "horizontalMagnification", source.xmag * 2.0f);
        set(target, "verticalMagnification", source.ymag * 2.0f);
    }
}

QT_END_NAMESPACE
