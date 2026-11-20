// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#ifndef BUFFERPROVIDEREXTENSION_H
#define BUFFERPROVIDEREXTENSION_H

#include <QQuick3DRenderExtension>
#include <QtQmlIntegration>

// A minimal QQuick3DRenderExtension whose backend QSSGRenderExtension
// creates its own QRhiBuffer and registers it via
// QSSGRenderExtensionHelpers::registerRenderResultBuffer(), to exercise
// ShaderStorageBuffer::bufferProvider. The only in-tree user of this
// mechanism (BufferOutputProvider in examples/quick3d/clusteredlighting)
// is never actually wired up to a bufferProvider property, so this is
// genuinely new, real coverage rather than a duplicate of an existing
// example.
class BufferProviderExtension : public QQuick3DRenderExtension
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool registerNull MEMBER m_registerNull)
    // Changing the generation makes the backend replace its buffer.
    Q_PROPERTY(int generation READ generation WRITE setGeneration NOTIFY generationChanged)
    // Whether the backend deletes the previous buffer before creating the new
    // one, so the new buffer can get the same address.
    Q_PROPERTY(bool deleteFirst MEMBER m_deleteFirst)

public:
    explicit BufferProviderExtension(QQuick3DObject *parent = nullptr);

    int generation() const { return m_generation; }
    void setGeneration(int generation);

Q_SIGNALS:
    void generationChanged();

protected:
    QSSGRenderGraphObject *updateSpatialNode(QSSGRenderGraphObject *node) override;

private:
    bool m_registerNull = false;
    int m_generation = 0;
    bool m_deleteFirst = false;
};

#endif // BUFFERPROVIDEREXTENSION_H
