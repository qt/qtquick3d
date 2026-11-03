// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickView>

#include <QtQuick3D/private/qquick3dnode_p.h>
#include <QtQuick3D/private/qquick3dobject_p.h>

#include <QtQuick3DRuntimeRender/private/qssgrendernode_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderparticles_p.h>

#include "../shared/util.h"

// Regression test for the line particle buffer being too small. The buffer
// stores points (lines * (segmentCount + 1)), but the resize check compared
// that against the number of lines, so when the line count grew to exactly the
// old point count the buffer was not resized and updateLineBuffer wrote past
// its end.
class tst_LineParticleBuffer : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void bufferFollowsLineCount();
    void bufferFollowsSegmentCount();

private:
    QQuickView *load();
    static QSSGRenderParticles *findParticles(const QSSGRenderNode *node);
    static QSSGRenderParticles *particlesNode(QObject *root);
    static void burst(QObject *root, int count);
    static void verifyBuffer(const QSSGParticleBuffer &buffer, int lines, int pointsPerLine);
};

QQuickView *tst_LineParticleBuffer::load()
{
    QQuickView *view = createView(QStringLiteral("lineparticlebuffer.qml"), QSize(200, 200));
    if (!view)
        return nullptr;
    if (!QTest::qWaitForWindowExposed(view)) {
        delete view;
        return nullptr;
    }
    waitForFrames(view, 2);
    return view;
}

QSSGRenderParticles *tst_LineParticleBuffer::findParticles(const QSSGRenderNode *node)
{
    if (!node)
        return nullptr;
    if (node->type == QSSGRenderGraphObject::Type::Particles)
        return static_cast<QSSGRenderParticles *>(const_cast<QSSGRenderNode *>(node));
    for (const auto &child : node->children) {
        if (auto *found = findParticles(&child))
            return found;
    }
    return nullptr;
}

// The render node is created by an internal update node parented to the
// system, so look it up from the system's render node.
QSSGRenderParticles *tst_LineParticleBuffer::particlesNode(QObject *root)
{
    auto *system = root->findChild<QQuick3DNode *>(QStringLiteral("psystem"));
    if (!system)
        return nullptr;
    return findParticles(static_cast<QSSGRenderNode *>(QQuick3DObjectPrivate::get(system)->spatialNode));
}

void tst_LineParticleBuffer::burst(QObject *root, int count)
{
    QObject *emitter = root->findChild<QObject *>(QStringLiteral("emitter"));
    QVERIFY(emitter);
    QVERIFY(QMetaObject::invokeMethod(emitter, "burst", Q_ARG(int, count)));
}

void tst_LineParticleBuffer::verifyBuffer(const QSSGParticleBuffer &buffer, int lines, int pointsPerLine)
{
    QCOMPARE(buffer.segments(), pointsPerLine);
    QCOMPARE(buffer.particleCount(), lines * pointsPerLine);
    const int perSlice = buffer.particlesPerSlice();
    QVERIFY(perSlice > 0);
    const int points = lines * pointsPerLine;
    const int slices = (points + perSlice - 1) / perSlice;
    QVERIFY2(buffer.bufferSize() >= slices * buffer.sliceStride(),
             qPrintable(QStringLiteral("buffer of %1 bytes too small for %2 points")
                                .arg(buffer.bufferSize())
                                .arg(points)));
}

// Doubling the line count makes the new line count equal the previous point
// count (segmentCount 1, two points per line) on every step.
void tst_LineParticleBuffer::bufferFollowsLineCount()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();

    int lines = 0;
    for (int step = 0; step < 5; ++step) {
        const int count = lines ? lines : 8;
        burst(root, count);
        if (QTest::currentTestFailed())
            return;
        lines += count;

        QSSGRenderParticles *particles = nullptr;
        QTRY_VERIFY((particles = particlesNode(root)) != nullptr);
        QTRY_COMPARE(particles->m_particleBuffer.particleCount(), lines * 2);
        verifyBuffer(particles->m_particleBuffer, lines, 2);
        if (QTest::currentTestFailed())
            return;
    }
}

void tst_LineParticleBuffer::bufferFollowsSegmentCount()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QObject *lineParticle = root->findChild<QObject *>(QStringLiteral("lineParticle"));
    QVERIFY(lineParticle);

    const int lines = 16;
    burst(root, lines);
    if (QTest::currentTestFailed())
        return;

    QSSGRenderParticles *particles = nullptr;
    QTRY_VERIFY((particles = particlesNode(root)) != nullptr);
    QTRY_COMPARE(particles->m_particleBuffer.particleCount(), lines * 2);
    verifyBuffer(particles->m_particleBuffer, lines, 2);
    if (QTest::currentTestFailed())
        return;

    QVERIFY(lineParticle->setProperty("segmentCount", 3));
    QTRY_COMPARE(particles->m_particleBuffer.segments(), 4);
    QTRY_COMPARE(particles->m_particleBuffer.particleCount(), lines * 4);
    verifyBuffer(particles->m_particleBuffer, lines, 4);
}

QTEST_MAIN(tst_LineParticleBuffer)
#include "tst_lineparticlebuffer.moc"
