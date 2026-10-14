// Copyright (C) 2021 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only WITH Qt-GPL-exception-1.0

#include "custommaterial.h"

#include <QtCore/qbuffer.h>
#include <QtCore/qfileinfo.h>

#include <QtQuick3DAssetUtils/private/qssgscenedescv2qml_p.h>

QT_BEGIN_NAMESPACE

using namespace QSSGSceneDescV2;

using TextureStore = QHash<QString, QImage *>;
Q_GLOBAL_STATIC(TextureStore, s_textureStore);

void CustomMaterial::setUniform(Resource &material, const Uniform &uniform, ImportNames &names)
{
    if (uniform.name.isEmpty()) {
        qWarning() << "Uniform without name! Skipping";
        return;
    }

    // Uniforms are properties the material declares
    switch (uniform.type) {
    case Uniform::Type::Bool:
        material.setProperty(uniform.name, uniform.b, Property::IsDeclared);
        break;
    case Uniform::Type::Int:
        material.setProperty(uniform.name, uniform.i, Property::IsDeclared);
        break;
    case Uniform::Type::Float:
        material.setProperty(uniform.name, uniform.f, Property::IsDeclared);
        break;
    case Uniform::Type::Vec2:
        material.setProperty(uniform.name, uniform.vec2, Property::IsDeclared);
        break;
    case Uniform::Type::Vec3:
        material.setProperty(uniform.name, uniform.vec3, Property::IsDeclared);
        break;
    case Uniform::Type::Vec4:
        material.setProperty(uniform.name, uniform.vec4, Property::IsDeclared);
        break;
    case Uniform::Type::Mat44:
        material.setProperty(uniform.name, uniform.m44, Property::IsDeclared);
        break;
    case Uniform::Type::Sampler:
    {
        QFileInfo fi(uniform.imagePath);
        const auto &path = fi.canonicalFilePath();
        if (!path.isEmpty()) {
            auto it = s_textureStore->constFind(path);
            const auto end = s_textureStore->constEnd();
            if (it == end) {
                QImage image;
                if (image.load(path))
                    it = s_textureStore->insert(path, new QImage(image));
                else
                    qWarning("Failed to load image %s", qPrintable(path));
            }

            if (it != end) {
                // The image is carried in the description, as the editor
                // keeps it when the file is gone
                QByteArray data;
                QBuffer buffer(&data);
                buffer.open(QIODevice::WriteOnly);
                if (!(*it)->save(&buffer, "PNG")) {
                    qWarning("Failed to store image %s", qPrintable(path));
                    break;
                }
                const QString payload = names.payload(QStringLiteral("maps/"), fi.completeBaseName(),
                                                      QStringLiteral(".png"));
                m_component->setPayload(payload, data);

                const QByteArray baseId = QByteArray(uniform.name) + "Texture";
                auto *texture = m_component->addResource(std::make_unique<Resource>(QByteArrayLiteral("Texture")));
                texture->setId(baseId);
                texture->setProperty("source", Component::payloadUrl(payload), Property::IsUrl);
                // A TextureInput finds its material through its parent
                auto input = std::make_unique<Object>(QByteArrayLiteral("TextureInput"));
                input->setId(baseId + "Input");
                input->setProperty("texture", texture->id(), Property::IsObjectRef);
                material.setProperty(uniform.name, input->id(), Property::IsObjectRef | Property::IsDeclared);
                material.addOwned(QByteArrayLiteral("data"), std::move(input));
            }
        }
        break;
    }
    case Uniform::Type::Last:
        Q_UNREACHABLE();
        break;
    }
}

QPointer<QQuick3DCustomMaterial> CustomMaterial::create(QQuick3DNode &parent, const UniformTable &uniforms, const Properties &properties, const Shaders &shaders)
{
    m_component = std::make_unique<Component>();
    Resource *material = m_component->addResource(std::make_unique<Resource>(QByteArrayLiteral("CustomMaterial")));
    material->setId(QByteArrayLiteral("customMaterial"));

    ImportNames names;
    for (const auto &uniform : uniforms)
        setUniform(*material, uniform, names);

    // Set common properties
    const Properties def;
    if (def.cullMode != properties.cullMode)
        material->setProperty("cullMode", int(properties.cullMode), Property::IsEnumFlag);
    if (def.depthDrawMode != properties.depthDrawMode)
        material->setProperty("depthDrawMode", int(properties.depthDrawMode), Property::IsEnumFlag);
    if (def.shadingMode != properties.shadingMode)
        material->setProperty("shadingMode", int(properties.shadingMode), Property::IsEnumFlag);
    if (def.sourceBlend != properties.sourceBlend)
        material->setProperty("sourceBlend", int(properties.sourceBlend), Property::IsEnumFlag);
    if (def.destinationBlend != properties.destinationBlend)
        material->setProperty("destinationBlend", int(properties.destinationBlend), Property::IsEnumFlag);

    if (!shaders.vert.isEmpty())
        material->setProperty("vertexShader", shaders.vert, Property::IsUrl);
    if (!shaders.frag.isEmpty())
        material->setProperty("fragmentShader", shaders.frag, Property::IsUrl);

    m_component->createLiveTree(&parent);
    return qobject_cast<QQuick3DCustomMaterial *>(material->liveObject());
}

bool CustomMaterial::isValid() const
{
    return m_component && !m_component->resources().empty()
            && m_component->resources().front()->typeName() == "CustomMaterial";
}

bool CustomMaterial::writeQml(QTextStream &stream, const QUrl &baseUrl) const
{
    if (!isValid())
        return false;
    QmlExportOptions options;
    options.baseUrl = baseUrl;
    return QSSGSceneDescV2::writeQml(*m_component, stream, options);
}

QDataStream &CustomMaterial::readFromDataStream(QDataStream &stream, Uniform &uniform)
{
    int type;
    stream >> type >> uniform.name;
    uniform.type = Uniform::Type(type);
    switch (uniform.type) {
    case Uniform::Type::Bool:
        stream >> uniform.b;
        break;
    case Uniform::Type::Int:
        stream >> uniform.i;
        break;
    case Uniform::Type::Float:
        stream >> uniform.f;
        break;
    case Uniform::Type::Vec2:
        stream >> uniform.vec2;
        break;
    case Uniform::Type::Vec3:
        stream >> uniform.vec3;
        break;
    case Uniform::Type::Vec4:
        stream >> uniform.vec4;
        break;
    case Uniform::Type::Mat44:
        stream >> uniform.m44;
        break;
    case Uniform::Type::Sampler:
    {
        QImage image;
        stream >> uniform.imagePath >> image;
        s_textureStore->insert(uniform.imagePath, new QImage(image));
    }
        break;
    case Uniform::Type::Last:
        Q_UNREACHABLE();
        break;
    }
    return stream;
}

QDataStream &CustomMaterial::writeToDataStream(QDataStream &stream, const Uniform &uniform)
{
    stream << int(uniform.type) << uniform.name;
    switch (uniform.type) {
    case Uniform::Type::Bool:
        stream << uniform.b;
        break;
    case Uniform::Type::Int:
        stream << uniform.i;
        break;
    case Uniform::Type::Float:
        stream << uniform.f;
        break;
    case Uniform::Type::Vec2:
        stream << uniform.vec2;
        break;
    case Uniform::Type::Vec3:
        stream << uniform.vec3;
        break;
    case Uniform::Type::Vec4:
        stream << uniform.vec4;
        break;
    case Uniform::Type::Mat44:
        stream << uniform.m44;
        break;
    case Uniform::Type::Sampler:
    {
        const auto &path = uniform.imagePath;
        auto it = s_textureStore->constFind(path);
        const auto end = s_textureStore->cend();
        if (it != end)
            stream << path << *(*it);
    }
        break;
    case Uniform::Type::Last:
        Q_UNREACHABLE();
        break;
    }
    return stream;
}

QT_END_NAMESPACE
