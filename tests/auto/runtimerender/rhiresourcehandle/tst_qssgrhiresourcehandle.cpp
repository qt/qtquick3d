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
#include <QtQuick3DRuntimeRender/private/qssgrhicontext_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderhelpers_p.h>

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

using Ownership = QSSGRenderExtensionHelpers::ResultOwnership;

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
    void extensionBufferReplacedInFrame();
    void extensionBufferBorrowed();
    void extensionTexture();
    void extensionResultRegisteredAfterRelease();
    void extensionResultFromRenderer();
    void renderResultRebuilt();
    void managedTextureReleased();
    void renderBufferRetired();
    void contextTeardown();

private:
    QRhiBuffer *newProviderBuffer();
    QRhiTexture *newProviderTexture();

    QSSGBufferManager &bufferManager() { return *m_rci->bufferManager(); }
    QSSGRhiContextPrivate &rhiContext() { return *QSSGRhiContextPrivate::get(m_rci->rhiContext().get()); }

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
    QCOMPARE(handle.renderBuffer(), nullptr);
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

QRhiBuffer *tst_QSSGRhiResourceHandle::newProviderBuffer()
{
    QRhiBuffer *buffer = m_rhi->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, 64);
    if (!buffer->create()) {
        delete buffer;
        return nullptr;
    }
    return buffer;
}

QRhiTexture *tst_QSSGRhiResourceHandle::newProviderTexture()
{
    QRhiTexture *texture = m_rhi->newTexture(QRhiTexture::RGBA8, QSize(4, 4));
    if (!texture->create()) {
        delete texture;
        return nullptr;
    }
    return texture;
}

void tst_QSSGRhiResourceHandle::extensionBuffer()
{
    // The buffer manager owns the registered buffers and deletes them; the
    // tests rely on ASan to catch a double delete or a use after free.
    DummyExtension extension;
    QRhiBuffer *provided = newProviderBuffer();
    QVERIFY(provided);

    QSSGRenderBuffer buffer;
    buffer.m_size = 16;
    buffer.m_extensionsSource = &extension;

    bufferManager().registerExtensionResult(extension, provided, Ownership::Renderer);
    const QSSGRhiResourceHandle fromProvider = bufferManager().storageBufferRhiResource(buffer, true);
    QCOMPARE(fromProvider.buffer(), provided);

    // Registering the same buffer again keeps the handle valid.
    bufferManager().registerExtensionResult(extension, provided, Ownership::Renderer);
    QVERIFY(fromProvider.isValid());

    // Unregistering invalidates it, and the node falls back to its own buffer.
    bufferManager().registerExtensionResult(extension, static_cast<QRhiBuffer *>(nullptr));
    QVERIFY(!fromProvider.isValid());
    const QSSGRhiResourceHandle fallback = bufferManager().storageBufferRhiResource(buffer, true);
    QVERIFY(fallback.isValid());
    QCOMPARE(fallback.buffer()->size(), 16u);

    // Registering a new buffer, then releasing the extension, invalidates as well.
    QRhiBuffer *again = newProviderBuffer();
    QVERIFY(again);
    bufferManager().registerExtensionResult(extension, again, Ownership::Renderer);
    const QSSGRhiResourceHandle fromAgain = bufferManager().storageBufferRhiResource(buffer, true);
    QCOMPARE(fromAgain.buffer(), again);
    bufferManager().releaseExtensionResult(extension);
    QVERIFY(!fromAgain.isValid());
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

void tst_QSSGRhiResourceHandle::extensionBufferReplacedInFrame()
{
    DummyExtension extension;
    QSSGRenderBuffer buffer;
    buffer.m_size = 16;
    buffer.m_extensionsSource = &extension;

    QRhiCommandBuffer *cb = nullptr;
    QCOMPARE(m_rhi->beginOffscreenFrame(&cb), QRhi::FrameOpSuccess);

    QRhiBuffer *first = newProviderBuffer();
    QVERIFY(first);
    bufferManager().registerExtensionResult(extension, first, Ownership::Renderer);
    const QSSGRhiResourceHandle handle = bufferManager().storageBufferRhiResource(buffer, false);
    QCOMPARE(handle.buffer(), first);

    // Replacing the buffer invalidates the handle, but the old buffer is only
    // deleted at the end of the frame, so a pointer taken earlier still works.
    QRhiBuffer *second = newProviderBuffer();
    QVERIFY(second);
    bufferManager().registerExtensionResult(extension, second, Ownership::Renderer);
    QVERIFY(!handle.isValid());
    QCOMPARE(first->size(), 64u);
    QCOMPARE(bufferManager().storageBufferRhiResource(buffer, false).buffer(), second);

    // A buffer the renderer owns can only be registered by one extension.
    DummyExtension other;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("can only be registered by one extension"));
    bufferManager().registerExtensionResult(other, second);
    QSSGRenderBuffer otherBuffer;
    otherBuffer.m_size = 16;
    otherBuffer.m_extensionsSource = &other;
    QVERIFY(bufferManager().storageBufferRhiResource(otherBuffer, false).buffer() != second);

    QCOMPARE(m_rhi->endOffscreenFrame(), QRhi::FrameOpSuccess);
    QCOMPARE(bufferManager().storageBufferRhiResource(buffer, false).buffer(), second);
}

void tst_QSSGRhiResourceHandle::extensionBufferBorrowed()
{
    // The extension owns the buffer, so the buffer manager must never delete
    // it; ASan reports a double delete if it does.
    std::unique_ptr<QRhiBuffer> provided(newProviderBuffer());
    QVERIFY(provided);
    DummyExtension extension;
    QSSGRenderBuffer buffer;
    buffer.m_size = 16;
    buffer.m_extensionsSource = &extension;

    bufferManager().registerExtensionResult(extension, provided.get());
    const QSSGRhiResourceHandle handle = bufferManager().storageBufferRhiResource(buffer, false);
    QCOMPARE(handle.buffer(), provided.get());

    // Unregistering still invalidates the handle.
    bufferManager().registerExtensionResult(extension, static_cast<QRhiBuffer *>(nullptr));
    QVERIFY(!handle.isValid());

    // The buffer can be registered again, and by more than one extension.
    bufferManager().registerExtensionResult(extension, provided.get());
    DummyExtension other;
    QSSGRenderBuffer otherBuffer;
    otherBuffer.m_size = 16;
    otherBuffer.m_extensionsSource = &other;
    bufferManager().registerExtensionResult(other, provided.get());
    QCOMPARE(bufferManager().storageBufferRhiResource(otherBuffer, false).buffer(), provided.get());

    // But it cannot be handed over to the renderer while it is shared.
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("can only be registered by one extension"));
    bufferManager().registerExtensionResult(other, provided.get(), Ownership::Renderer);

    bufferManager().releaseExtensionResult(extension);
    bufferManager().releaseExtensionResult(other);
    QCOMPARE(provided->size(), 64u);
}

void tst_QSSGRhiResourceHandle::extensionTexture()
{
    DummyExtension extension;

    // A texture the renderer owns is deleted when it is replaced.
    QRhiTexture *owned = newProviderTexture();
    QVERIFY(owned);
    bufferManager().registerExtensionResult(extension, owned, Ownership::Renderer);
    QRhiTexture *replacement = newProviderTexture();
    QVERIFY(replacement);
    bufferManager().registerExtensionResult(extension, replacement, Ownership::Renderer);

    // A texture the extension owns is not deleted when it is replaced or
    // released.
    std::unique_ptr<QRhiTexture> borrowed(newProviderTexture());
    QVERIFY(borrowed);
    bufferManager().registerExtensionResult(extension, borrowed.get());
    bufferManager().releaseExtensionResult(extension);
    QCOMPARE(borrowed->pixelSize(), QSize(4, 4));

    // Registering the same texture again changes its ownership.
    bufferManager().registerExtensionResult(extension, borrowed.get());
    bufferManager().registerExtensionResult(extension, borrowed.get(), Ownership::Renderer);
    bufferManager().releaseExtensionResult(extension);
    borrowed.release();

    // The texture provider API never required unregistering a texture the
    // extension owns before deleting it, so unregistering a deleted texture
    // must not touch it.
    std::unique_ptr<QRhiTexture> deleted(newProviderTexture());
    QVERIFY(deleted);
    bufferManager().registerExtensionResult(extension, deleted.get());
    deleted.reset();
    bufferManager().registerExtensionResult(extension, static_cast<QRhiTexture *>(nullptr));
}

void tst_QSSGRhiResourceHandle::extensionResultRegisteredAfterRelease()
{
    DummyExtension extension;
    QSSGRenderBuffer buffer;
    buffer.m_size = 16;
    buffer.m_extensionsSource = &extension;
    const QRegularExpression registeredAgain("cannot be registered again once it has been unregistered");

    QRhiCommandBuffer *cb = nullptr;
    QCOMPARE(m_rhi->beginOffscreenFrame(&cb), QRhi::FrameOpSuccess);

    // Unregistering a buffer the renderer owns deletes it at the end of the
    // frame, so it cannot be registered again, whoever would own it.
    QRhiBuffer *owned = newProviderBuffer();
    QVERIFY(owned);
    bufferManager().registerExtensionResult(extension, owned, Ownership::Renderer);
    bufferManager().registerExtensionResult(extension, static_cast<QRhiBuffer *>(nullptr));
    QTest::ignoreMessage(QtWarningMsg, registeredAgain);
    bufferManager().registerExtensionResult(extension, owned, Ownership::Renderer);
    QVERIFY(bufferManager().storageBufferRhiResource(buffer, false).buffer() != owned);
    QTest::ignoreMessage(QtWarningMsg, registeredAgain);
    bufferManager().registerExtensionResult(extension, owned);
    QVERIFY(bufferManager().storageBufferRhiResource(buffer, false).buffer() != owned);

    // The same goes for a texture.
    QRhiTexture *ownedTexture = newProviderTexture();
    QVERIFY(ownedTexture);
    bufferManager().registerExtensionResult(extension, ownedTexture, Ownership::Renderer);
    bufferManager().registerExtensionResult(extension, static_cast<QRhiTexture *>(nullptr));
    QTest::ignoreMessage(QtWarningMsg, registeredAgain);
    bufferManager().registerExtensionResult(extension, ownedTexture, Ownership::Renderer);

    QCOMPARE(m_rhi->endOffscreenFrame(), QRhi::FrameOpSuccess);

    // Once the frame has ended the released resources are gone, and a new
    // resource can be registered, also one allocated at the same address.
    QTest::failOnWarning(registeredAgain);
    QCOMPARE(m_rhi->beginOffscreenFrame(&cb), QRhi::FrameOpSuccess);
    QRhiBuffer *next = newProviderBuffer();
    QVERIFY(next);
    bufferManager().registerExtensionResult(extension, next, Ownership::Renderer);
    QCOMPARE(bufferManager().storageBufferRhiResource(buffer, false).buffer(), next);
    QCOMPARE(m_rhi->endOffscreenFrame(), QRhi::FrameOpSuccess);
}

void tst_QSSGRhiResourceHandle::extensionResultFromRenderer()
{
    DummyExtension extension;
    QSSGRenderBuffer provided;
    provided.m_size = 16;
    provided.m_extensionsSource = &extension;
    const QRegularExpression handedOver("cannot be handed over to the renderer");

    // A buffer the renderer created for a node can be registered, but the
    // renderer would delete it twice if it took ownership of it.
    QSSGRenderBuffer nodeBuffer;
    nodeBuffer.m_size = 16;
    QRhiBuffer *rendererBuffer = bufferManager().storageBufferRhiResource(nodeBuffer, true).buffer();
    QVERIFY(rendererBuffer);
    QTest::ignoreMessage(QtWarningMsg, handedOver);
    bufferManager().registerExtensionResult(extension, rendererBuffer, Ownership::Renderer);
    QVERIFY(bufferManager().storageBufferRhiResource(provided, false).buffer() != rendererBuffer);
    bufferManager().registerExtensionResult(extension, rendererBuffer);
    QCOMPARE(bufferManager().storageBufferRhiResource(provided, false).buffer(), rendererBuffer);
    // Also not once it is registered.
    QTest::ignoreMessage(QtWarningMsg, handedOver);
    bufferManager().registerExtensionResult(extension, rendererBuffer, Ownership::Renderer);
    bufferManager().registerExtensionResult(extension, static_cast<QRhiBuffer *>(nullptr));
    QVERIFY(bufferManager().storageBufferRhiResource(nodeBuffer, false).isValid());

    // The same goes for the texture of a shader image.
    QSSGRenderImage image;
    setupShaderImage(image, 4);
    QRhiTexture *rendererTexture = bufferManager().shaderImageRhiResource(image, true).texture();
    QVERIFY(rendererTexture);
    QTest::ignoreMessage(QtWarningMsg, handedOver);
    bufferManager().registerExtensionResult(extension, rendererTexture, Ownership::Renderer);

    // And for a resource of a different QRhi.
    QRhiNullInitParams params;
    std::unique_ptr<QRhi> otherRhi(QRhi::create(QRhi::Null, &params));
    QVERIFY(otherRhi);
    std::unique_ptr<QRhiBuffer> otherBuffer(otherRhi->newBuffer(QRhiBuffer::Static, QRhiBuffer::StorageBuffer, 64));
    QVERIFY(otherBuffer->create());
    QTest::ignoreMessage(QtWarningMsg, handedOver);
    bufferManager().registerExtensionResult(extension, otherBuffer.get(), Ownership::Renderer);

    // The result of the extension can be handed over, even when a handle has
    // been given out for it, and registered again every frame.
    QTest::failOnWarning(handedOver);
    QRhiBuffer *own = newProviderBuffer();
    QVERIFY(own);
    bufferManager().registerExtensionResult(extension, own);
    QCOMPARE(bufferManager().storageBufferRhiResource(provided, false).buffer(), own);
    bufferManager().registerExtensionResult(extension, own, Ownership::Renderer);
    bufferManager().registerExtensionResult(extension, own, Ownership::Renderer);
    QCOMPARE(bufferManager().storageBufferRhiResource(provided, false).buffer(), own);
}

void tst_QSSGRhiResourceHandle::renderResultRebuilt()
{
#ifdef QT_BUILD_INTERNAL
    QSSGRhiResourceRegistry &registry = rhiContext().resourceRegistry();
    QSSGRhiContext *rhiCtx = m_rci->rhiContext().get();

    QSSGRhiRenderableTexture result;
    QVERIFY(RenderHelpers::rhiPrepareAoTexture(rhiCtx, QSize(4, 4), &result, 1));
    QRhiTexture *texture = result.texture;
    const QSSGRhiResourceHandle before = registry.handle(texture);
    QVERIFY(before.isValid());

    // The same size keeps the texture and the handle.
    QVERIFY(RenderHelpers::rhiPrepareAoTexture(rhiCtx, QSize(4, 4), &result, 1));
    QVERIFY(before.isValid());
    QVERIFY(registry.handle(texture) == before);

    // A new size rebuilds the texture in place: the object and its id stay
    // the same, but the handle is retired and a new one compares unequal.
    QVERIFY(RenderHelpers::rhiPrepareAoTexture(rhiCtx, QSize(8, 8), &result, 1));
    QCOMPARE(result.texture, texture);
    QVERIFY(!before.isValid());
    const QSSGRhiResourceHandle after = registry.handle(texture);
    QVERIFY(after.isValid());
    QCOMPARE(after.globalResourceId(), before.globalResourceId());
    QVERIFY(after != before);
    QCOMPARE(after.texture()->pixelSize(), QSize(8, 8));

    // Resetting the result retires the handle.
    result.reset(&registry);
    QVERIFY(!after.isValid());
    QCOMPARE(result.texture, nullptr);
#else
    QSKIP("Requires a developer build");
#endif
}

void tst_QSSGRhiResourceHandle::managedTextureReleased()
{
    QSSGRhiResourceRegistry &registry = rhiContext().resourceRegistry();
    QRhiTexture *texture = newProviderTexture();
    QVERIFY(texture);

    // The context deletes a managed texture when the last reference to it is
    // dropped, which retires the handle.
    auto first = std::make_unique<QSSGManagedRhiTexture>(rhiContext().create(texture));
    auto second = std::make_unique<QSSGManagedRhiTexture>(*first);
    const QSSGRhiResourceHandle handle = registry.handle(texture);
    QVERIFY(handle.isValid());

    first.reset();
    QVERIFY(handle.isValid());
    second.reset();
    QVERIFY(!handle.isValid());
}

void tst_QSSGRhiResourceHandle::renderBufferRetired()
{
    QSSGRhiResourceRegistry &registry = rhiContext().resourceRegistry();
    std::unique_ptr<QRhiRenderBuffer> renderBuffer(m_rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, QSize(4, 4)));
    QVERIFY(renderBuffer->create());

    const QSSGRhiResourceHandle handle = registry.handle(renderBuffer.get());
    QVERIFY(handle.isValid());
    QCOMPARE(handle.renderBuffer(), renderBuffer.get());
    QCOMPARE(handle.texture(), nullptr);
    QCOMPARE(handle.buffer(), nullptr);
    QCOMPARE(handle.globalResourceId(), renderBuffer->globalResourceId());
    QVERIFY(registry.handle(renderBuffer.get()) == handle);

    registry.retire(renderBuffer.get());
    QVERIFY(!handle.isValid());
    QCOMPARE(handle.renderBuffer(), nullptr);
    QVERIFY(registry.handle(renderBuffer.get()) != handle);
    registry.retire(renderBuffer.get());
}

void tst_QSSGRhiResourceHandle::contextTeardown()
{
    QSSGRenderImage image;
    setupShaderImage(image, 4);
    QSSGRenderBuffer buffer;
    buffer.m_size = 16;
    DummyExtension extension;
    QSSGRenderBuffer provided;
    provided.m_size = 16;
    provided.m_extensionsSource = &extension;
    bufferManager().registerExtensionResult(extension, newProviderBuffer(), Ownership::Renderer);

    const QSSGRhiResourceHandle texture = bufferManager().shaderImageRhiResource(image, true);
    const QSSGRhiResourceHandle storage = bufferManager().storageBufferRhiResource(buffer, true);
    const QSSGRhiResourceHandle fromProvider = bufferManager().storageBufferRhiResource(provided, false);
    QVERIFY(texture.isValid());
    QVERIFY(storage.isValid());
    QVERIFY(fromProvider.isValid());
    const quint64 textureId = texture.globalResourceId();

    // Releasing cached resources keeps the provider's buffer.
    bufferManager().releaseCachedResources();
    QVERIFY(!texture.isValid());
    QVERIFY(!storage.isValid());
    QVERIFY(fromProvider.isValid());

    // The handles outlive the context and the QRhi without touching either.
    // The context deletes the provider's buffer.
    m_rci.reset();
    QVERIFY(!fromProvider.isValid());
    QCOMPARE(texture.globalResourceId(), textureId);
    m_rhi.reset();
    QVERIFY(!texture.isValid());
}

QTEST_MAIN(tst_QSSGRhiResourceHandle)
#include "tst_qssgrhiresourcehandle.moc"
