// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickView>
#include <QtQuick3D/qquick3dgeometry.h>

#include "../shared/util.h"

class tst_ShaderGeometry : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void vertexCount_data();
    void vertexCount();
    void liveVertexCount();
    void primitiveType_data();
    void primitiveType();
    void instanced_data();
    void instanced();
    void shadowNeedsBounds_data();
    void shadowNeedsBounds();
};

void tst_ShaderGeometry::initTestCase()
{
    QQuick3DDataTest::initTestCase();
    if (!initialized())
        return;
}

static const int FUZZ = 5;

// Normalized position of the three triangles in shadergeometry.qml. They are
// drawn white on black, one per VERTEX_INDEX triple, so which of these is lit
// says exactly how many vertices were drawn.
static const qreal LeftPos = 0.395;
static const qreal MidPos = 0.499;
static const qreal RightPos = 0.603;
// Inside the triangles rather than at their centroid: they taper upwards, so
// this is the widest part that all rows share.
static const qreal RowY = 0.615;

void tst_ShaderGeometry::vertexCount_data()
{
    QTest::addColumn<int>("vertexCount");
    QTest::addColumn<bool>("leftVisible");
    QTest::addColumn<bool>("midVisible");
    QTest::addColumn<bool>("rightVisible");

    // Three vertices per triangle. Zero is the interesting one: a draw with no
    // vertices has to be skipped rather than issued.
    QTest::newRow("none") << 0 << false << false << false;
    QTest::newRow("one-triangle") << 3 << true << false << false;
    QTest::newRow("two-triangles") << 6 << true << true << false;
    QTest::newRow("three-triangles") << 9 << true << true << true;
}

// Verifies that a Model with no vertex buffer draws exactly vertexCount
// vertices, with each position derived from VERTEX_INDEX.
void tst_ShaderGeometry::vertexCount()
{
    QFETCH(int, vertexCount);
    QFETCH(bool, leftVisible);
    QFETCH(bool, midVisible);
    QFETCH(bool, rightVisible);

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("vertexCount"), vertexCount } });
    view.setSource(testFileUrl(QLatin1String("shadergeometry.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const QImage result = grab(&view);
    if (result.isNull())
        return; // was QFAIL'ed already

    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, leftVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, midVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, rightVisible ? Qt::white : Qt::black, FUZZ));
}

// The vertex count lives in the mesh subset, so changing it is a subset-only
// change. Verifies that it still invalidates the cached mesh rather than
// serving the previous resolution.
void tst_ShaderGeometry::liveVertexCount()
{
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("vertexCount"), 3 } });
    view.setSource(testFileUrl(QLatin1String("shadergeometry.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    QImage result = grab(&view);
    if (result.isNull())
        return;
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::black, FUZZ));

    QVERIFY(view.rootObject());
    view.rootObject()->setProperty("vertexCount", 9);

    result = grab(&view);
    if (result.isNull())
        return;
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::white, FUZZ));
}

void tst_ShaderGeometry::primitiveType_data()
{
    QTest::addColumn<QQuick3DGeometry::PrimitiveType>("primitiveType");
    QTest::addColumn<bool>("filled");

    QTest::newRow("triangles") << QQuick3DGeometry::PrimitiveType::Triangles << true;
    // The same nine vertices as lines: thin edges that miss every probe.
    QTest::newRow("lines") << QQuick3DGeometry::PrimitiveType::Lines << false;
}

// Verifies that primitiveType reaches the draw call.
void tst_ShaderGeometry::primitiveType()
{
    QFETCH(QQuick3DGeometry::PrimitiveType, primitiveType);
    QFETCH(bool, filled);

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("primitiveType"), int(primitiveType) } });
    view.setSource(testFileUrl(QLatin1String("shadergeometry.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const QImage result = grab(&view);
    if (result.isNull())
        return; // was QFAIL'ed already

    const QColor expected = filled ? Qt::white : Qt::black;
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, expected, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, expected, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, expected, FUZZ));
}

// ShaderGeometry composed with ShaderInstancing: no vertex buffer and no
// instance table, so both VERTEX_INDEX and INSTANCE_INDEX have to work at
// once. Worth its own case because the instance buffer binding lands at index
// 0 when the geometry contributes no bindings of its own.
//
// The motion-vectors row adds the motion vector pass, which must not treat
// the instance table as having CPU-side data to track.
void tst_ShaderGeometry::instanced_data()
{
    QTest::addColumn<bool>("motionVectors");

    QTest::newRow("plain") << false;
    QTest::newRow("motion-vectors") << true;
}

void tst_ShaderGeometry::instanced()
{
    QFETCH(bool, motionVectors);

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("vertexCount"), 9 },
                                { QLatin1String("instanced"), true },
                                { QLatin1String("motionVectors"), motionVectors } });
    view.setSource(testFileUrl(QLatin1String("shadergeometry.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const QImage result = grab(&view);
    if (result.isNull())
        return;

    // Three instances, each shifted vertically, times three triangles: every
    // cell of the 3x3 grid must be lit.
    const qreal rows[] = { 0.407, 0.512, 0.615 };
    const qreal cols[] = { LeftPos, MidPos, RightPos };
    for (qreal y : rows) {
        for (qreal x : cols)
            QVERIFY(comparePixelNormPos(result, x, y, Qt::white, FUZZ));
    }
}

void tst_ShaderGeometry::shadowNeedsBounds_data()
{
    QTest::addColumn<bool>("declareBounds");
    QTest::addColumn<bool>("shadowExpected");

    QTest::newRow("bounds-declared") << true << true;
    QTest::newRow("bounds-unset") << false << false;
}

// A ShaderGeometry caster only casts a shadow if its geometry declares bounds.
// The shadow camera is fitted to the union of the casters' bounds, and the
// renderer cannot derive bounds for vertices a shader places, so unset bounds
// contribute nothing to that fit and no shadow map is produced.
//
// The bounds-unset row pins down current behaviour rather than desirable
// behaviour: if bounds ever become unnecessary here, this row should fail and
// be updated deliberately.
void tst_ShaderGeometry::shadowNeedsBounds()
{
    QFETCH(bool, declareBounds);
    QFETCH(bool, shadowExpected);

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("declareBounds"), declareBounds } });
    view.setSource(testFileUrl(QLatin1String("shadow.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const QImage result = grab(&view);
    if (result.isNull())
        return;

    // On the ground, beside the caster's own silhouette, where the shadow
    // falls when there is one.
    const QColor lit(125, 125, 125);
    const QColor shadowed(22, 22, 22);
    QVERIFY(comparePixelNormPos(result, 0.30, 0.45, shadowExpected ? shadowed : lit, FUZZ));

    // Ground well away from the caster, lit either way, so that a uniformly
    // dark frame cannot pass the check above.
    QVERIFY(comparePixelNormPos(result, 0.78, 0.60, lit, FUZZ));
}

QTEST_MAIN(tst_ShaderGeometry)
#include "tst_shadergeometry.moc"
