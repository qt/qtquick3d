// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickItem>
#include <QQuickView>

#include <QtQuick3D/private/qquick3dmodel_p.h>
#include <QtQuick3D/private/qquick3dobject_p.h>
#include <QtQuick3D/private/qquick3dscenemanager_p.h>
#include <ssg/qssgrendercontextcore.h>
#include <QtQuick3DRuntimeRender/private/qssgrendermodel_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrhicontext_p.h>

#include "../shared/util.h"

class tst_Instancing : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void lod_data();
    void lod();
    void lodTableSwitch();
    void lodRelease();
    void lodRangeUnset();
};

void tst_Instancing::initTestCase()
{
    QQuick3DDataTest::initTestCase();
    if (!initialized())
        return;
}

static const int FUZZ = 5;

// Normalized horizontal position of the three instances in lodinstancing.qml.
static const qreal NearPos = 0.2;
static const qreal MidPos = 0.5;
static const qreal FarPos = 0.8;

void tst_Instancing::lod_data()
{
    QTest::addColumn<bool>("depthSorting");
    QTest::addColumn<qreal>("lodMin");
    QTest::addColumn<qreal>("lodMax");
    QTest::addColumn<bool>("nearVisible");
    QTest::addColumn<bool>("midVisible");
    QTest::addColumn<bool>("farVisible");

    // The instances are 612, 900 and 1206 units away from the camera. Keep the
    // tags free of whitespace: re-running a single row means passing
    // "lod:<tag>" on the command line, and on Android that argument is split on
    // whitespace again on the way to the device.
    for (bool depthSorting : { false, true }) {
        const QByteArray tag = depthSorting ? QByteArrayLiteral("depth-sorted-") : QByteArrayLiteral("unsorted-");
        QTest::newRow(tag + "no-culling") << depthSorting << qreal(0) << qreal(-1) << true << true << true;
        QTest::newRow(tag + "nearest-only") << depthSorting << qreal(0) << qreal(750) << true << false << false;
        QTest::newRow(tag + "middle-only") << depthSorting << qreal(750) << qreal(1050) << false << true << false;
        QTest::newRow(tag + "farthest-only") << depthSorting << qreal(1050) << qreal(-1) << false << false << true;
        QTest::newRow(tag + "everything-culled") << depthSorting << qreal(2000) << qreal(-1) << false << false << false;
    }
}

// Verifies that exactly the instances within the LOD thresholds are drawn. The
// depth sorted rows used to overrun the instance buffers, see QTBUG-148789.
void tst_Instancing::lod()
{
    QFETCH(bool, depthSorting);
    QFETCH(qreal, lodMin);
    QFETCH(qreal, lodMax);
    QFETCH(bool, nearVisible);
    QFETCH(bool, midVisible);
    QFETCH(bool, farVisible);

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("depthSorting"), depthSorting },
                                { QLatin1String("lodMin"), lodMin },
                                { QLatin1String("lodMax"), lodMax } });
    view.setSource(testFileUrl(QLatin1String("lodinstancing.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const QImage result = grab(&view);
    if (result.isNull())
        return; // was QFAIL'ed already

    QVERIFY(comparePixelNormPos(result, NearPos, 0.5, nearVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, 0.5, midVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, FarPos, 0.5, farVisible ? Qt::white : Qt::black, FUZZ));
}

// A model that switches to another table draws that one, even when the two tables have the
// same update count.
void tst_Instancing::lodTableSwitch()
{
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setSource(testFileUrl(QLatin1String("tableswitch.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    QImage result = grab(&view);
    QVERIFY(!result.isNull());
    QColor color = result.pixelColor(result.width() / 2, result.height() / 2);
    QVERIFY2(color.red() > 128 && color.blue() < 64, qPrintable(color.name()));

    view.rootObject()->setProperty("useBlue", true);
    result = grab(&view);
    QVERIFY(!result.isNull());
    color = result.pixelColor(result.width() / 2, result.height() / 2);
    QVERIFY2(color.blue() > 128 && color.red() < 64, qPrintable(color.name()));
}

// The copy of the instances that a model with instancingLodMin/Max keeps is released with
// the model.
void tst_Instancing::lodRelease()
{
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setSource(testFileUrl(QLatin1String("tableswitch.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QVERIFY(!grab(&view).isNull());

    QQuick3DWindowAttachment *wa = QQuick3DSceneManager::getOrSetWindowAttachment(view);
    QVERIFY(wa && wa->rci());
    QSSGRhiContextPrivate *rhiCtx = QSSGRhiContextPrivate::get(wa->rci()->rhiContext().get());
    QVERIFY(rhiCtx);
    auto *model = view.rootObject()->property("model").value<QQuick3DModel *>();
    QVERIFY(model);
    const auto *renderModel = static_cast<const QSSGRenderModel *>(QQuick3DObjectPrivate::get(model)->spatialNode);
    QVERIFY(renderModel);
    QVERIFY(rhiCtx->m_instanceBuffersLod.contains(renderModel));

    // Deleted rather than hidden, as a hidden model keeps its render node and its data. The
    // render node is released on the render thread, in a later frame.
    delete model;
    for (int frame = 0; frame < 10 && rhiCtx->m_instanceBuffersLod.contains(renderModel); ++frame)
        QVERIFY(waitForFrames(&view, 1));
    QVERIFY(!rhiCtx->m_instanceBuffersLod.contains(renderModel));
}

// A model that stops using instancingLodMin/Max draws the whole table again, and only the
// instances in the range when the same range is set again while nothing moved.
void tst_Instancing::lodRangeUnset()
{
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("lodMin"), 0.0 }, { QLatin1String("lodMax"), 750.0 } });
    view.setSource(testFileUrl(QLatin1String("lodinstancing.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    QImage result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(comparePixelNormPos(result, NearPos, 0.5, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, 0.5, Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, FarPos, 0.5, Qt::black, FUZZ));

    QVERIFY(view.rootObject()->setProperty("lodMin", -1.0));
    QVERIFY(view.rootObject()->setProperty("lodMax", -1.0));
    result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(comparePixelNormPos(result, NearPos, 0.5, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, 0.5, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, FarPos, 0.5, Qt::white, FUZZ));

    // The count is checked rather than the picture: the instances drawn past the culled ones
    // would be read from the unwritten part of the buffer.
    auto *model = view.rootObject()->property("model").value<QQuick3DModel *>();
    QVERIFY(model);
    const auto *renderModel = static_cast<const QSSGRenderModel *>(QQuick3DObjectPrivate::get(model)->spatialNode);
    QVERIFY(renderModel);
    QCOMPARE(renderModel->instanceCount(), 3);

    QVERIFY(view.rootObject()->setProperty("lodMin", 0.0));
    QVERIFY(view.rootObject()->setProperty("lodMax", 750.0));
    result = grab(&view);
    QVERIFY(!result.isNull());
    QCOMPARE(renderModel->instanceCount(), 1);
    QVERIFY(comparePixelNormPos(result, NearPos, 0.5, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, 0.5, Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, FarPos, 0.5, Qt::black, FUZZ));
}

QTEST_MAIN(tst_Instancing)
#include "tst_instancing.moc"
