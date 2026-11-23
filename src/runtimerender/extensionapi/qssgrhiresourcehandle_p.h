// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGRHIRESOURCEHANDLE_P_H
#define QSSGRHIRESOURCEHANDLE_P_H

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

#include <ssg/qssgrenderextensions.h>

#include <QtCore/qhash.h>

QT_BEGIN_NAMESPACE

class QRhiResource;

// The engine side record a QSSGRhiResourceHandle observes. There is one record
// per RHI resource, owned by a QSSGRhiResourceRegistry, and the registry
// invalidates it when the resource is retired. The record keeps the id of the
// resource after that, so a stale handle can still be compared with a fresh
// one. Render thread only.
class Q_QUICK3DRUNTIMERENDER_EXPORT QSSGRhiResourceHandlePrivate : public QSharedData
{
public:
    explicit QSSGRhiResourceHandlePrivate(QRhiTexture *texture);
    explicit QSSGRhiResourceHandlePrivate(QRhiBuffer *buffer);
    explicit QSSGRhiResourceHandlePrivate(QRhiRenderBuffer *renderBuffer);

    [[nodiscard]] QSSGRhiResourceHandle handle() { return QSSGRhiResourceHandle(this); }

    void invalidate() noexcept
    {
        texture = nullptr;
        buffer = nullptr;
        renderBuffer = nullptr;
    }

    QRhiTexture *texture = nullptr;
    QRhiBuffer *buffer = nullptr;
    QRhiRenderBuffer *renderBuffer = nullptr;
    quint64 id = 0;
};

// Maps live RHI resources to the records handed out for them. Records are only
// created when a handle is requested, so retiring a resource nobody asked for
// is a hash lookup.
class Q_QUICK3DRUNTIMERENDER_EXPORT QSSGRhiResourceRegistry
{
public:
    // The registry checks that it is used on the thread of the rhi.
    explicit QSSGRhiResourceRegistry(QRhi *rhi) : m_rhi(rhi) {}
    ~QSSGRhiResourceRegistry();
    Q_DISABLE_COPY_MOVE(QSSGRhiResourceRegistry)

    [[nodiscard]] QSSGRhiResourceHandle handle(QRhiTexture *texture);
    [[nodiscard]] QSSGRhiResourceHandle handle(QRhiBuffer *buffer);
    [[nodiscard]] QSSGRhiResourceHandle handle(QRhiRenderBuffer *renderBuffer);

    // Must be called before the resource is released or replaced. Does not
    // dereference the resource, so it may already have been deleted.
    void retire(const QRhiResource *resource);
    // Retires the record at the address of the resource if it belongs to a
    // resource that was destroyed without being retired, and whose address
    // the given resource now reuses. The resource must be alive.
    void retireIfReplaced(const QRhiResource *resource);
    void retireAll();

    // Whether a handle has been given out for the resource and the resource
    // has not been retired since.
    [[nodiscard]] bool contains(const QRhiResource *resource) const { return m_records.contains(resource); }

private:
    template<typename T>
    QSSGRhiResourceHandle handleImpl(T *resource);

    QHash<const QRhiResource *, QExplicitlySharedDataPointer<QSSGRhiResourceHandlePrivate>> m_records;
    QRhi *m_rhi = nullptr;
};

QT_END_NAMESPACE

#endif // QSSGRHIRESOURCEHANDLE_P_H
