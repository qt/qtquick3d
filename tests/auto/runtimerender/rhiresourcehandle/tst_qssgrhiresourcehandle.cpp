// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QtTest/QtTest>

#include <rhi/qrhi.h>

#include <QtQuick3DRuntimeRender/ssg/qssgrendercontextcore.h>
#include <QtQuick3DRuntimeRender/ssg/qssgrenderextensions.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderbuffermanager_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderimage_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderbuffer_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrhiresourcehandle_p.h>

class DummyExtension : public QSSGRenderExtension
{
public:
    bool prepareData(QSSGFrameData &) override { return false; }
    void prepareRender(QSSGFrameData &) override {}
    void render(QSSGFrameData &) override {}
    void resetForFrame() override {}
    RenderMode mode() const override { return RenderMode::Standalone; }
    RenderStage stage() const override { return RenderStage::PreColor; }
};

class tst_QSSGRhiResourceHandle : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void cleanup();

    void defaultHandle();
    void shaderImageRecreated();
    void shaderImageReleased();
    void storageBufferRecreated();
    void extensionBuffer();
    void extensionBufferAddressReused();
    void contextTeardown();

private:
    QSSGBufferManager &bufferManager() { return *m_rci->bufferManager(); }

    std::unique_ptr<QRhi> m_rhi;
    std::shared_ptr<QSSGRenderContextInterface> m_rci;
};

void tst_QSSGRhiResourceHandle::init()
{
    QRhiNullInitParams params;
    m_rhi.reset(QRhi::create(QRhi::Null, &params));
    QVERIFY(m_rhi);
    m_rci = std::make_shared<QSSGRenderContextInterface>(m_rhi.get());
}

void tst_QSSGRhiResourceHandle::cleanup()
{
    m_rci.reset();
    m_rhi.reset();
}

static void setupShaderImage(QSSGRenderImage &image, int size)
{
    image.m_shaderImage = true;
    image.m_shaderImageShape = QSSGRenderImage::ShaderImageShape::Image2D;
    image.m_shaderImageSize = { size, size, 1 };
    image.m_shaderFormat = QRhiTexture::RGBA8;
    image.m_flags.setFlag(QSSGRenderImage::Flag::ShaderImageDirty);
}

void tst_QSSGRhiResourceHandle::defaultHandle()
{
    const QSSGRhiResourceHandle handle;
    QVERIFY(!handle.isValid());
    QCOMPARE(handle.texture(), nullptr);
    QCOMPARE(handle.buffer(), nullptr);
    QCOMPARE(handle.globalResourceId(), 0u);
    QVERIFY(handle == QSSGRhiResourceHandle());
}

void tst_QSSGRhiResourceHandle::shaderImageRecreated()
{
    QSSGRenderImage image;
    setupShaderImage(image, 4);

    // Nothing has loaded the image yet, so a lookup finds nothing.
    QVERIFY(!bufferManager().shaderImageRhiResource(image, false).isValid());

    const QSSGRhiResourceHandle first = bufferManager().shaderImageRhiResource(image, true);
    QVERIFY(first.isValid());
    QVERIFY(first.texture());
    QCOMPARE(first.buffer(), nullptr);
    QCOMPARE(first.globalResourceId(), first.texture()->globalResourceId());
    QCOMPARE(first.texture()->pixelSize(), QSize(4, 4));

    // Asking again, with or without loading, gives the same resource.
    QCOMPARE(bufferManager().shaderImageRhiResource(image, false).globalResourceId(), first.globalResourceId());
    QCOMPARE(bufferManager().shaderImageRhiResource(image, true).globalResourceId(), first.globalResourceId());
    QVERIFY(first.isValid());

    // Resizing recreates the texture: the old handle is invalidated but keeps
    // its id, the new one has a different id.
    setupShaderImage(image, 8);
    const QSSGRhiResourceHandle second = bufferManager().shaderImageRhiResource(image, true);
    QVERIFY(second.isValid());
    QCOMPARE(second.texture()->pixelSize(), QSize(8, 8));
    QVERIFY(second.globalResourceId() != first.globalResourceId());

    QVERIFY(!first.isValid());
    QCOMPARE(first.texture(), nullptr);
    QVERIFY(first.globalResourceId() != 0);
    QVERIFY(first != second);
    QVERIFY(first != QSSGRhiResourceHandle());

    // A copy observes the same record.
    const QSSGRhiResourceHandle copy = second;
    QCOMPARE(copy.texture(), second.texture());
    QVERIFY(copy == second);
    QVERIFY(bufferManager().shaderImageRhiResource(image, false) == second);

    // A retired handle still compares equal to its copies.
    const QSSGRhiResourceHandle retiredCopy = first;
    QVERIFY(retiredCopy == first);

    // A plain texture is not a shader image.
    QSSGRenderImage plain;
    QVERIFY(!bufferManager().shaderImageRhiResource(plain, true).isValid());
}

void tst_QSSGRhiResourceHandle::shaderImageReleased()
{
    QSSGRenderImage image;
    setupShaderImage(image, 4);
    const QSSGRhiResourceHandle handle = bufferManager().shaderImageRhiResource(image, true);
    QVERIFY(handle.isValid());

    bufferManager().releaseRenderImage(image);
    QVERIFY(!handle.isValid());
    QVERIFY(!bufferManager().shaderImageRhiResource(image, false).isValid());
}

void tst_QSSGRhiResourceHandle::storageBufferRecreated()
{
    QSSGRenderBuffer buffer;
    buffer.m_size = 16;

    QVERIFY(!bufferManager().storageBufferRhiResource(buffer, false).isValid());

    const QSSGRhiResourceHandle first = bufferManager().storageBufferRhiResource(buffer, true);
    QVERIFY(first.isValid());
    QVERIFY(first.buffer());
    QCOMPARE(first.texture(), nullptr);
    QCOMPARE(first.buffer()->size(), 16u);

    // A dirty buffer of the same size is reused.
    buffer.m_flags.setFlag(QSSGRenderBuffer::Flag::Dirty);
    QCOMPARE(bufferManager().storageBufferRhiResource(buffer, true).globalResourceId(), first.globalResourceId());
    QVERIFY(first.isValid());

    // A new size recreates it.
    buffer.m_size = 32;
    buffer.m_flags.setFlag(QSSGRenderBuffer::Flag::Dirty);
    const QSSGRhiResourceHandle second = bufferManager().storageBufferRhiResource(buffer, true);
    QVERIFY(second.isValid());
    QCOMPARE(second.buffer()->size(), 32u);
    QVERIFY(second.globalResourceId() != first.globalResourceId());
    QVERIFY(!first.isValid());

    bufferManager().releaseBuffer(buffer);
    QVERIFY(!second.isValid());
}

void tst_QSSGRhiResourceHandle::extensionBuffer()
{
    DummyExtension extension;
    std::unique_ptr<QRhiBuffer> provided(m_rhi->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, 64));
    QVERIFY(provided->create());

    QSSGRenderBuffer buffer;
    buffer.m_size = 16;
    buffer.m_extensionsSource = &extension;

    bufferManager().registerExtensionResult(extension, provided.get());
    const QSSGRhiResourceHandle fromProvider = bufferManager().storageBufferRhiResource(buffer, true);
    QCOMPARE(fromProvider.buffer(), provided.get());

    // Registering the same buffer again keeps the handle valid.
    bufferManager().registerExtensionResult(extension, provided.get());
    QVERIFY(fromProvider.isValid());

    // Unregistering invalidates it, and the node falls back to its own buffer.
    bufferManager().registerExtensionResult(extension, static_cast<QRhiBuffer *>(nullptr));
    QVERIFY(!fromProvider.isValid());
    const QSSGRhiResourceHandle fallback = bufferManager().storageBufferRhiResource(buffer, true);
    QVERIFY(fallback.isValid());
    QVERIFY(fallback.buffer() != provided.get());
    QCOMPARE(fallback.buffer()->size(), 16u);

    // Registering again, then releasing the extension, invalidates as well.
    bufferManager().registerExtensionResult(extension, provided.get());
    const QSSGRhiResourceHandle again = bufferManager().storageBufferRhiResource(buffer, true);
    QCOMPARE(again.buffer(), provided.get());
    bufferManager().releaseExtensionResult(extension);
    QVERIFY(!again.isValid());
    QVERIFY(fallback.isValid());
}

void tst_QSSGRhiResourceHandle::extensionBufferAddressReused()
{
    // A provider can delete its buffer before creating the replacement, which
    // can then get the same address. The handle for the deleted buffer must
    // still become invalid when the replacement is registered.
    DummyExtension extension;
    QSSGRenderBuffer buffer;
    buffer.m_size = 16;
    buffer.m_extensionsSource = &extension;

    std::unique_ptr<QRhiBuffer> provided(m_rhi->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, 64));
    QVERIFY(provided->create());
    bufferManager().registerExtensionResult(extension, provided.get());
    const QSSGRhiResourceHandle first = bufferManager().storageBufferRhiResource(buffer, false);
    QCOMPARE(first.buffer(), provided.get());

    const QRhiBuffer *address = provided.get();
    provided.reset();
    // Buffers that do not get the address are kept, so the allocator does not
    // hand out the same memory on the next attempt.
    std::vector<std::unique_ptr<QRhiBuffer>> others;
    for (int i = 0; i < 16 && !provided; ++i) {
        std::unique_ptr<QRhiBuffer> next(m_rhi->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, 64));
        if (next.get() == address)
            provided = std::move(next);
        else
            others.push_back(std::move(next));
    }
    if (!provided)
        QSKIP("The allocator did not reuse the address of the deleted buffer");
    QVERIFY(provided->create());

    // Nothing must look the buffer up before the check, since handing out a
    // handle for the new buffer replaces the record as well.
    bufferManager().registerExtensionResult(extension, provided.get());
    QVERIFY(!first.isValid());

    const QSSGRhiResourceHandle second = bufferManager().storageBufferRhiResource(buffer, false);
    QVERIFY(second.isValid());
    QCOMPARE(second.buffer(), provided.get());
    QCOMPARE(second.globalResourceId(), provided->globalResourceId());
    QVERIFY(second != first);

    bufferManager().releaseExtensionResult(extension);
    QVERIFY(!second.isValid());
}

void tst_QSSGRhiResourceHandle::contextTeardown()
{
    QSSGRenderImage image;
    setupShaderImage(image, 4);
    QSSGRenderBuffer buffer;
    buffer.m_size = 16;

    const QSSGRhiResourceHandle texture = bufferManager().shaderImageRhiResource(image, true);
    const QSSGRhiResourceHandle storage = bufferManager().storageBufferRhiResource(buffer, true);
    QVERIFY(texture.isValid());
    QVERIFY(storage.isValid());
    const quint64 textureId = texture.globalResourceId();

    // The handles outlive the context and the QRhi without touching either.
    m_rci.reset();
    QVERIFY(!texture.isValid());
    QVERIFY(!storage.isValid());
    QCOMPARE(texture.globalResourceId(), textureId);
    m_rhi.reset();
    QVERIFY(!texture.isValid());
}

QTEST_MAIN(tst_QSSGRhiResourceHandle)
#include "tst_qssgrhiresourcehandle.moc"
