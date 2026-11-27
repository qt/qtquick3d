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

private:
    bool showScene(QQuickView &view, const char *fileName);

private slots:
    void initTestCase() override;
    void lod_data();
    void lod();
    void lodMovedModel();
    void lodTableSwitch();
    void lodRelease();
    void lodRangeUnset_data();
    void lodRangeUnset();
    void lodRangeChanged();
    void depthSortingTransformed();
    void depthSortingTurnedModel();
    void depthSortingTableSwitch();
    void depthSortingRelease();
    void instanceIndex_data();
    void instanceIndex();
    void instanceIndexNotInstanced();
    void instanceIndexChanged_data();
    void instanceIndexChanged();
    void instanceIndexShadowPass();
    void instanceIndexDepthPass();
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

// Where the instanced model of lodinstancing.qml is.
enum class Placement {
    Untransformed,
    MovedParent, // in a parent moved 300 units away from the camera
    InstanceRoot, // its own instance root, moved 600 units, which the instance scale of 0.5 halves
};

static void setPlacement(QQuickItem *root, Placement placement)
{
    const bool moved = placement == Placement::MovedParent;
    const bool instanceRoot = placement == Placement::InstanceRoot;
    QVERIFY(root->setProperty("modelOffset", moved ? QVector3D(0, 0, -300) : QVector3D()));
    QVERIFY(root->setProperty("modelPosition", instanceRoot ? QVector3D(0, 0, -600) : QVector3D()));
    QVERIFY(root->setProperty("modelIsInstanceRoot", instanceRoot));
}

void tst_Instancing::lod_data()
{
    QTest::addColumn<bool>("depthSorting");
    QTest::addColumn<qreal>("lodMin");
    QTest::addColumn<qreal>("lodMax");
    QTest::addColumn<bool>("nearVisible");
    QTest::addColumn<bool>("midVisible");
    QTest::addColumn<bool>("farVisible");
    QTest::addColumn<Placement>("placement");

    // The instances are 612, 900 and 1206 units away from the camera. Keep the
    // tags free of whitespace: re-running a single row means passing
    // "lod:<tag>" on the command line, and on Android that argument is split on
    // whitespace again on the way to the device.
    const Placement untransformed = Placement::Untransformed;
    for (bool depthSorting : { false, true }) {
        const QByteArray tag = depthSorting ? QByteArrayLiteral("depth-sorted-") : QByteArrayLiteral("unsorted-");
        QTest::newRow(tag + "no-culling") << depthSorting << qreal(0) << qreal(-1) << true << true << true << untransformed;
        QTest::newRow(tag + "nearest-only") << depthSorting << qreal(0) << qreal(750) << true << false << false << untransformed;
        QTest::newRow(tag + "middle-only") << depthSorting << qreal(750) << qreal(1050) << false << true << false << untransformed;
        QTest::newRow(tag + "farthest-only") << depthSorting << qreal(1050) << qreal(-1) << false << false << true << untransformed;
        QTest::newRow(tag + "everything-culled") << depthSorting << qreal(2000) << qreal(-1) << false << false << false << untransformed;

        // Placed 300 units farther from the camera, the instances are 908, 1200
        // and 1505 units away. The distances are measured where the instances are
        // drawn, not in the instance table.
        for (Placement placement : { Placement::MovedParent, Placement::InstanceRoot }) {
            const QByteArray prefix = tag + (placement == Placement::MovedParent ? "moved-" : "instance-root-");
            QTest::newRow(prefix + "nearest-only") << depthSorting << qreal(0) << qreal(1050) << true << false << false << placement;
            QTest::newRow(prefix + "middle-only") << depthSorting << qreal(1050) << qreal(1400) << false << true << false << placement;
            QTest::newRow(prefix + "farthest-only") << depthSorting << qreal(1400) << qreal(-1) << false << false << true << placement;
        }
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
    QFETCH(Placement, placement);

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("depthSorting"), depthSorting },
                                { QLatin1String("lodMin"), lodMin },
                                { QLatin1String("lodMax"), lodMax } });
    view.setSource(testFileUrl(QLatin1String("lodinstancing.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    setPlacement(view.rootObject(), placement);
    if (QTest::currentTestFailed())
        return;
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    const QImage result = grab(&view);
    if (result.isNull())
        return; // was QFAIL'ed already

    QVERIFY(comparePixelNormPos(result, NearPos, 0.5, nearVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, 0.5, midVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, FarPos, 0.5, farVisible ? Qt::white : Qt::black, FUZZ));
}

// The instances are culled again when the model moves while the camera stands still,
// also when only the position within each instance changes, as with an instance root.
void tst_Instancing::lodMovedModel()
{
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("lodMin"), 0.0 }, { QLatin1String("lodMax"), 1050.0 } });
    view.setSource(testFileUrl(QLatin1String("lodinstancing.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    // Untransformed, 612 and 900 are in the range, 1206 is not. Placed 300 units
    // farther, only the nearest instance, at 908, is.
    const Placement placements[] = { Placement::Untransformed, Placement::MovedParent,
                                     Placement::Untransformed, Placement::InstanceRoot,
                                     Placement::Untransformed };
    for (Placement placement : placements) {
        setPlacement(view.rootObject(), placement);
        if (QTest::currentTestFailed())
            return;
        const bool moved = placement != Placement::Untransformed;
        const QImage result = grab(&view);
        if (result.isNull())
            return; // was QFAIL'ed already
        QVERIFY(comparePixelNormPos(result, NearPos, 0.5, Qt::white, FUZZ));
        QVERIFY(comparePixelNormPos(result, MidPos, 0.5, moved ? Qt::black : Qt::white, FUZZ));
        QVERIFY(comparePixelNormPos(result, FarPos, 0.5, Qt::black, FUZZ));
    }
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
    QVERIFY(rhiCtx->m_instanceBuffersPerModel.contains(renderModel));

    // Deleted rather than hidden, as a hidden model keeps its render node and its data. The
    // render node is released on the render thread, in a later frame.
    delete model;
    for (int frame = 0; frame < 10 && rhiCtx->m_instanceBuffersPerModel.contains(renderModel); ++frame)
        QVERIFY(waitForFrames(&view, 1));
    QVERIFY(!rhiCtx->m_instanceBuffersPerModel.contains(renderModel));
}

// A model that stops using instancingLodMin/Max draws the whole table again, and only the
// instances in the range when the same range is set again while nothing moved. Also with a
// depth sorted table, where the model keeps a copy of its own.
void tst_Instancing::lodRangeUnset_data()
{
    QTest::addColumn<bool>("depthSorting");
    QTest::newRow("table") << false;
    QTest::newRow("depth-sorted") << true;
}

void tst_Instancing::lodRangeUnset()
{
    QFETCH(bool, depthSorting);

    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties({ { QLatin1String("lodMin"), 0.0 }, { QLatin1String("lodMax"), 750.0 },
                                { QLatin1String("depthSorting"), depthSorting } });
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

// A range that changes while the camera and the model stand still is applied again.
void tst_Instancing::lodRangeChanged()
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

    QVERIFY(view.rootObject()->setProperty("lodMax", 100000.0));
    result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(comparePixelNormPos(result, NearPos, 0.5, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, 0.5, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, FarPos, 0.5, Qt::white, FUZZ));

    QVERIFY(view.rootObject()->setProperty("lodMin", 1000.0));
    result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(comparePixelNormPos(result, NearPos, 0.5, Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, 0.5, Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, FarPos, 0.5, Qt::white, FUZZ));
}

// Loads fileName into view and shows it.
bool tst_Instancing::showScene(QQuickView &view, const char *fileName)
{
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setSource(testFileUrl(QLatin1String(fileName)));
    if (view.status() != QQuickView::Ready)
        return false;
    view.show();
    return QTest::qWaitForWindowExposed(&view);
}

// Which slab is in front, red or blue, of the left and right model in a grab of depthsorting.qml.
// Drawn last, the near slab contributes twice as much as the far one.
static bool redInFront(const QImage &image, bool left)
{
    const QColor color = image.pixelColor(image.width() * (left ? 1 : 3) / 4, image.height() / 2);
    return color.red() > color.blue();
}

// The instances are sorted by where they are drawn, per model: the same table needs
// opposite orders for a model and a turned around one, and moving them must not matter.
void tst_Instancing::depthSortingTransformed()
{
    QQuickView view;
    QVERIFY(showScene(view, "depthsorting.qml"));

    const QImage result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(redInFront(result, true));
    QVERIFY(!redInFront(result, false));
}

// The order is rebuilt when a model turns while the camera stands still.
void tst_Instancing::depthSortingTurnedModel()
{
    QQuickView view;
    QVERIFY(showScene(view, "depthsorting.qml"));

    QImage result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(redInFront(result, true));
    QVERIFY(!redInFront(result, false));

    view.rootObject()->setProperty("turned", true);
    result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(!redInFront(result, true));
    QVERIFY(redInFront(result, false));
}

// A model that switches to another sorted table draws that one in its own order, even when
// the two tables have the same update count.
void tst_Instancing::depthSortingTableSwitch()
{
    QQuickView view;
    QVERIFY(showScene(view, "depthsorting.qml"));
    QImage result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(redInFront(result, true));
    QVERIFY(!redInFront(result, false));

    // The other table has the colors the other way around.
    view.rootObject()->setProperty("swappedColors", true);
    result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(!redInFront(result, true));
    QVERIFY(redInFront(result, false));
}

// A model keeps its own sorted copy of the table only while the table is sorted, and the
// copy is released with the model.
void tst_Instancing::depthSortingRelease()
{
    QQuickView view;
    QVERIFY(showScene(view, "depthsorting.qml"));
    QVERIFY(!grab(&view).isNull());

    QQuick3DWindowAttachment *wa = QQuick3DSceneManager::getOrSetWindowAttachment(view);
    QVERIFY(wa && wa->rci());
    QSSGRhiContextPrivate *rhiCtx = QSSGRhiContextPrivate::get(wa->rci()->rhiContext().get());
    QVERIFY(rhiCtx);
    const auto renderModel = [&view](const char *name) {
        auto *model = view.rootObject()->property(name).value<QQuick3DModel *>();
        return model ? static_cast<const QSSGRenderModel *>(QQuick3DObjectPrivate::get(model)->spatialNode) : nullptr;
    };
    const QSSGRenderModel *left = renderModel("leftModel");
    const QSSGRenderModel *right = renderModel("rightModel");
    QVERIFY(left && right);
    const auto hasCopy = [rhiCtx](const QSSGRenderModel *model) {
        const auto it = rhiCtx->m_instanceBuffersPerModel.constFind(model);
        return it != rhiCtx->m_instanceBuffersPerModel.cend() && it->buffer;
    };
    QVERIFY(hasCopy(left));
    QVERIFY(hasCopy(right));

    // Without sorting, both models draw the data of the table.
    view.rootObject()->setProperty("sorting", false);
    QVERIFY(!grab(&view).isNull());
    QVERIFY(!hasCopy(left));
    QVERIFY(!hasCopy(right));

    // Sorted again, each model gets its order back.
    view.rootObject()->setProperty("sorting", true);
    const QImage result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(hasCopy(left));
    QVERIFY(hasCopy(right));
    QVERIFY(redInFront(result, true));
    QVERIFY(!redInFront(result, false));

    // A model that goes away releases its data, the other one keeps its own. Deleted rather
    // than hidden, as a hidden model keeps its render node and its data. The render node is
    // released on the render thread, in a later frame.
    delete view.rootObject()->property("rightModel").value<QQuick3DModel *>();
    for (int frame = 0; frame < 10 && rhiCtx->m_instanceBuffersPerModel.contains(right); ++frame)
        QVERIFY(waitForFrames(&view, 1));
    QVERIFY(!rhiCtx->m_instanceBuffersPerModel.contains(right));
    QVERIFY(hasCopy(left));
}

// The pixel of image at (x, y) of the 400x400 scene that the INSTANCE_INDEX tests lay out. The
// scene is stretched to the window, which has another size on Android, 320x616 on the emulator
// in CI, and the orthographic camera keeps the instances at the same distance from its center.
static QColor scenePixel(const QImage &image, const QQuickView &view, qreal x, qreal y)
{
    const qreal ratio = image.width() / qreal(view.width());
    return image.pixelColor(qRound((view.width() / 2.0 + x - 200) * ratio),
                            qRound((view.height() / 2.0 + y - 200) * ratio));
}

void tst_Instancing::instanceIndex_data()
{
    QTest::addColumn<bool>("sorting");
    QTest::addColumn<bool>("ranged");
    QTest::newRow("table") << false << false;
    QTest::newRow("depth-sorted") << true << false;
    QTest::newRow("ranged") << false << true;
    QTest::newRow("depth-sorted-ranged") << true << true;
}

// INSTANCE_INDEX is the row of the instance in the table, also when the instances are drawn in
// another order, from a depth sorted copy, or only some of them, in the range of
// instancingLodMin.
void tst_Instancing::instanceIndex()
{
    QFETCH(bool, sorting);
    QFETCH(bool, ranged);

    QQuickView view;
    QVERIFY(showScene(view, "instanceindex.qml"));
    view.rootObject()->setProperty("sorting", sorting);
    view.rootObject()->setProperty("ranged", ranged);

    const QImage result = grab(&view);
    QVERIFY(!result.isNull());

    // The color of each row of the table, from left to right: red, green, blue and white.
    const QColor expected[] = { Qt::red, Qt::green, Qt::blue, Qt::white };
    for (int row = 0; row < 4; ++row) {
        const QColor color = scenePixel(result, view, 50 + 100 * row, 200);
        // instancingLodMin leaves out the nearest instance, row 0.
        const QColor want = (ranged && row == 0) ? QColor(Qt::black) : expected[row];
        QVERIFY2(qAbs(color.red() - want.red()) <= FUZZ
                         && qAbs(color.green() - want.green()) <= FUZZ
                         && qAbs(color.blue() - want.blue()) <= FUZZ,
                 qPrintable(QStringLiteral("row %1: got %2, expected %3")
                                    .arg(row).arg(color.name(), want.name())));
    }
}

// A model that is not instanced is the only instance, so INSTANCE_INDEX is 0.
void tst_Instancing::instanceIndexNotInstanced()
{
    QQuickView view;
    QVERIFY(showScene(view, "instanceindex.qml"));
    view.rootObject()->setProperty("instanced", false);

    const QImage result = grab(&view);
    QVERIFY(!result.isNull());

    const QColor color = result.pixelColor(result.width() / 2, result.height() / 2);
    const QColor want(Qt::red);
    QVERIFY2(qAbs(color.red() - want.red()) <= FUZZ
                     && qAbs(color.green() - want.green()) <= FUZZ
                     && qAbs(color.blue() - want.blue()) <= FUZZ,
             qPrintable(QStringLiteral("got %1, expected %2").arg(color.name(), want.name())));
}

void tst_Instancing::instanceIndexChanged_data()
{
    QTest::addColumn<QVariantMap>("initial");
    QTest::addColumn<QVariantMap>("changed");
    QTest::addColumn<QList<QColor>>("expected");
    QTest::addColumn<QList<QColor>>("expectedShared");

    const QList<QColor> rows = { Qt::red, Qt::green, Qt::blue, Qt::white };
    const QList<QColor> swappedRows = { Qt::white, Qt::green, Qt::blue, Qt::red };
    const QList<QColor> rangedRows = { Qt::black, Qt::green, Qt::blue, Qt::white };
    const QVariantMap sorted = { { QStringLiteral("sorting"), true } };
    const QVariantMap swapped = { { QStringLiteral("swapped"), true } };

    QTest::newRow("sorting-turned-off") << sorted << QVariantMap { { QStringLiteral("sorting"), false } }
                                        << rows << QList<QColor>();
    QTest::newRow("range-removed-sorted") << QVariantMap { { QStringLiteral("sorting"), true }, { QStringLiteral("ranged"), true } }
                                          << QVariantMap { { QStringLiteral("ranged"), false } }
                                          << rows << QList<QColor>();
    QTest::newRow("table-changed") << QVariantMap() << swapped << swappedRows << QList<QColor>();
    QTest::newRow("table-changed-sorted") << sorted << swapped << swappedRows << QList<QColor>();
    QTest::newRow("shared-table") << QVariantMap { { QStringLiteral("shared"), true } } << QVariantMap()
                                  << rows << rangedRows;
}

// INSTANCE_INDEX follows the table, its sorting and the range after the first frame, also for
// two models that share a table, one with a range and one without, the one below.
void tst_Instancing::instanceIndexChanged()
{
    QFETCH(QVariantMap, initial);
    QFETCH(QVariantMap, changed);
    QFETCH(QList<QColor>, expected);
    QFETCH(QList<QColor>, expectedShared);

    QQuickView view;
    QVERIFY(showScene(view, "instanceindex.qml"));
    for (auto it = initial.cbegin(); it != initial.cend(); ++it)
        QVERIFY(view.rootObject()->setProperty(it.key().toUtf8().constData(), it.value()));
    QVERIFY(!grab(&view).isNull());
    for (auto it = changed.cbegin(); it != changed.cend(); ++it)
        QVERIFY(view.rootObject()->setProperty(it.key().toUtf8().constData(), it.value()));

    const QImage result = grab(&view);
    QVERIFY(!result.isNull());
    const auto compareRow = [&](const QList<QColor> &colors, int y) {
        for (int row = 0; row < colors.size(); ++row) {
            const QColor color = scenePixel(result, view, 50 + 100 * row, y);
            const QColor &want = colors.at(row);
            if (qAbs(color.red() - want.red()) > FUZZ || qAbs(color.green() - want.green()) > FUZZ
                || qAbs(color.blue() - want.blue()) > FUZZ) {
                qWarning("row %d at %d: got %s, expected %s", row, y, qPrintable(color.name()),
                         qPrintable(want.name()));
                return false;
            }
        }
        return true;
    };
    QVERIFY(compareRow(expected, 200));
    QVERIFY(compareRow(expectedShared, 300));
}

// The shadow map pass draws the instances with the same INSTANCE_INDEX as the main pass: the
// shadows are those of the rows 1 to 3, below them on the floor.
void tst_Instancing::instanceIndexShadowPass()
{
    QQuickView view;
    QVERIFY(showScene(view, "instanceindexpasses.qml"));
    QVERIFY(view.rootObject()->setProperty("shadows", true));
    const QImage result = grab(&view);
    QVERIFY(!result.isNull());

    for (int row = 0; row < 4; ++row) {
        // The light is tilted by 30 degrees and the floor 200 behind: the shadows are 115 below.
        const QColor color = scenePixel(result, view, 50 + 100 * row, 215);
        const bool shadowed = color.red() < 160;
        QVERIFY2(shadowed == (row > 0),
                 qPrintable(QStringLiteral("row %1: got %2").arg(row).arg(color.name())));
    }
}

// The depth texture pass draws the instances with the same INSTANCE_INDEX as the main pass: the
// depth texture has the rows 1 to 3.
void tst_Instancing::instanceIndexDepthPass()
{
    QQuickView view;
    QVERIFY(showScene(view, "instanceindexpasses.qml"));
    QVERIFY(view.rootObject()->setProperty("depthTexture", true));
    const QImage result = grab(&view);
    QVERIFY(!result.isNull());

    for (int row = 0; row < 4; ++row) {
        const QColor color = scenePixel(result, view, 50 + 100 * row, 200);
        const QColor want = row > 0 ? QColor(Qt::red) : QColor(Qt::black);
        QVERIFY2(qAbs(color.red() - want.red()) <= FUZZ && qAbs(color.green() - want.green()) <= FUZZ
                         && qAbs(color.blue() - want.blue()) <= FUZZ,
                 qPrintable(QStringLiteral("row %1: got %2, expected %3")
                                    .arg(row).arg(color.name(), want.name())));
    }
}

QTEST_MAIN(tst_Instancing)
#include "tst_instancing.moc"
