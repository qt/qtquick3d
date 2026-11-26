// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickItem>
#include <QQuickView>

#include <QtQuick3D/private/qquick3dmodel_p.h>
#include <QtQuick3D/private/qquick3dobject_p.h>
#include <QtQuick3D/private/qquick3dscenemanager_p.h>
#include <ssg/qssgrendercontextcore.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderinstancetable_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrendermodel_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrhicontext_p.h>

#include <numeric>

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
    void autoLod();
    void autoLodInstanceScale();
    void autoLodCulling();
    void autoLodRange();
    void autoLodTwoViews();
    void autoLodSorted();
    void autoLodTableSwitch();
    void autoLodDepthToBounds_data();
    void autoLodDepthToBounds();
    void autoLodOrthographicRange();
    void autoLodCameraMoved();
    void autoLodStill_data();
    void autoLodStill();
    void autoLodDepthAndNormalPasses();
    void autoLodRelease();
    void autoLodReleaseInlineViews();
    void instanceIndex_data();
    void instanceIndex();
    void instanceIndexNotInstanced();
    void instanceIndexChanged_data();
    void instanceIndexChanged();
    void instanceIndexShadowPass();
    void instanceIndexDepthPass();
    void autoLodInstanceIndex_data();
    void autoLodInstanceIndex();
};

void tst_Instancing::initTestCase()
{
    // The automatic LOD tests read the data the renderer keeps between frames, so render on
    // this thread. This applies to all the tests in this file, which do not depend on the
    // render loop otherwise.
    if (!qEnvironmentVariableIsSet("QSG_RENDER_LOOP"))
        qputenv("QSG_RENDER_LOOP", "basic");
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

// The scene in autolodinstancing.qml, and the renderer data for its instanced model.
class AutoLodScene
{
public:
    explicit AutoLodScene(QQuick3DDataTest *test, const QVariantMap &properties = {})
    {
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(QSize(800, 480));
        view.setInitialProperties(properties);
        view.setSource(test->testFileUrl(QLatin1String("autolodinstancing.qml")));
        if (view.status() != QQuickView::Ready)
            return;
        model = view.rootObject()->findChild<QQuick3DModel *>(QLatin1String("model"));
        camera = view.rootObject()->findChild<QQuick3DNode *>(QLatin1String("camera"));
        view.show();
    }

    bool isValid() const { return model && camera; }

    QSSGRhiContextPrivate *rhiContext()
    {
        QQuick3DWindowAttachment *wa = QQuick3DSceneManager::getOrSetWindowAttachment(view);
        return wa && wa->rci() ? QSSGRhiContextPrivate::get(wa->rci()->rhiContext().get()) : nullptr;
    }

    QSSGRenderModel *renderModel() const
    {
        return static_cast<QSSGRenderModel *>(QQuick3DObjectPrivate::get(model)->spatialNode);
    }

    // The automatic LOD data of the model, one entry per subset and layer.
    QList<QSSGRhiInstanceBufferData::SubsetLodData> autoLodData()
    {
        QSSGRhiContextPrivate *rhiCtx = rhiContext();
        if (!rhiCtx)
            return {};
        const auto it = rhiCtx->m_instanceBuffersPerModel.constFind(renderModel());
        return it != rhiCtx->m_instanceBuffersPerModel.cend() ? it->subsetLodData.values()
                                                              : QList<QSSGRhiInstanceBufferData::SubsetLodData>();
    }

    // The world space position of an instance. The Model has no rotation or scale that moves
    // the instances, only its position, and is in a Node without a transform.
    QVector3D instancePosition(const QSSGRenderInstanceTableEntry &instance) const
    {
        return QVector3D(instance.row0.w(), instance.row1.w(), instance.row2.w()) + model->position();
    }

    QQuickView view;
    QQuick3DModel *model = nullptr;
    QQuick3DNode *camera = nullptr;
};

// The instances the per-level data holds for level.
static QSpan<const QSSGRenderInstanceTableEntry> levelInstances(const QSSGRhiInstanceBufferData::SubsetLodData &data,
                                                                int level)
{
    const auto *instances = reinterpret_cast<const QSSGRenderInstanceTableEntry *>(data.data.constData());
    // The levels are one after the other.
    const int first = std::accumulate(data.counts.cbegin(), data.counts.cbegin() + level, 0);
    return QSpan(instances + first, data.counts[level]);
}

struct InstanceLevel
{
    float distance;
    int level;
};

// The level and the depth along the view direction of each instance in the per-level data,
// nearest first. The levels are selected by that depth, to the nearest point of the bounds, which
// is in the same order for instances of the same size and orientation.
static QList<InstanceLevel> instanceLevels(const AutoLodScene &scene,
                                           const QSSGRhiInstanceBufferData::SubsetLodData &data)
{
    QList<InstanceLevel> result;
    for (int level = 0; level < data.levelCount; ++level) {
        for (const QSSGRenderInstanceTableEntry &instance : levelInstances(data, level)) {
            const QVector3D toInstance = scene.instancePosition(instance) - scene.camera->scenePosition();
            result.append({ QVector3D::dotProduct(toInstance, scene.camera->forward()), level });
        }
    }
    std::sort(result.begin(), result.end(), [](const InstanceLevel &a, const InstanceLevel &b) {
        return a.distance < b.distance;
    });
    return result;
}

// Whether the level never gets finer with the distance.
static bool levelsFollowDistance(const QList<InstanceLevel> &levels)
{
    for (qsizetype i = 1; i < levels.size(); ++i) {
        if (levels[i].level < levels[i - 1].level)
            return false;
    }
    return true;
}

static int levelSum(const QList<InstanceLevel> &levels)
{
    int sum = 0;
    for (const InstanceLevel &level : levels)
        sum += level.level;
    return sum;
}

// The levels of the instances follow their depth along the view direction, and are selected
// again when the camera or the model moves.
void tst_Instancing::autoLod()
{
    AutoLodScene scene(this);
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());

    auto data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    auto levels = instanceLevels(scene, data.first());
    QCOMPARE(levels.size(), 10);
    QVERIFY(levelsFollowDistance(levels));
    QCOMPARE(levels.first().level, 0);
    QVERIFY(levels.last().level > 0);
    const int nearSum = levelSum(levels);

    // All the instances get farther away, and at least one gets a coarser level.
    scene.camera->setZ(20000);
    QVERIFY(!grab(&scene.view).isNull());
    data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    levels = instanceLevels(scene, data.first());
    QCOMPARE(levels.size(), 10);
    QVERIFY(levelsFollowDistance(levels));
    QVERIFY(levelSum(levels) > nearSum);

    scene.camera->setZ(0);
    QVERIFY(!grab(&scene.view).isNull());
    data = scene.autoLodData();
    QCOMPARE(levelSum(instanceLevels(scene, data.first())), nearSum);

    // The position of the model moves the instances.
    scene.model->setZ(-20000);
    QVERIFY(!grab(&scene.view).isNull());
    data = scene.autoLodData();
    levels = instanceLevels(scene, data.first());
    QCOMPARE(levels.size(), 10);
    QVERIFY(levelsFollowDistance(levels));
    QVERIFY(levelSum(levels) > nearSum);

    // The scale of the model does not move the instances, but makes the level switch
    // distances longer.
    scene.model->setZ(0);
    scene.model->setScale(QVector3D(3, 1, 1));
    QVERIFY(!grab(&scene.view).isNull());
    data = scene.autoLodData();
    levels = instanceLevels(scene, data.first());
    QCOMPARE(levels.size(), 10);
    QVERIFY(levelsFollowDistance(levels));
    QVERIFY(levelSum(levels) < nearSum);
}

// The levels are selected by the size on screen, so the scale of an instance makes its level
// switch distances longer, exactly like the same scale of the model does.
void tst_Instancing::autoLodInstanceScale()
{
    AutoLodScene scene(this);
    QVERIFY(scene.isValid());

    const auto levelsWith = [this, &scene](const QVector3D &modelScale, const QVector3D &instanceScale) {
        scene.model->setScale(modelScale);
        QList<int> result;
        if (!scene.view.rootObject()->setProperty("instanceScale", instanceScale) || grab(&scene.view).isNull())
            return result;
        const auto data = scene.autoLodData();
        if (data.size() != 1)
            return result;
        const auto levels = instanceLevels(scene, data.first());
        for (const InstanceLevel &level : levels)
            result.append(level.level);
        return result;
    };

    const QVector3D one(1, 1, 1);
    const QList<int> unscaled = levelsWith(one, one);
    QCOMPARE(unscaled.size(), 10);

    for (const QVector3D &scale : { QVector3D(3, 3, 3), QVector3D(3, 1, 1), QVector3D(1, 1, 3) }) {
        const QList<int> scaledModel = levelsWith(scale, one);
        QCOMPARE(scaledModel.size(), 10);
        QVERIFY(scaledModel != unscaled);
        QCOMPARE(levelsWith(one, scale), scaledModel);
    }

    // What counts is the largest scale the instance is drawn with, not the product of the
    // largest scales of the model and the instance, which can be along different axes.
    QCOMPARE(levelsWith(QVector3D(3, 1, 1), QVector3D(1, 3, 3)), levelsWith(QVector3D(3, 3, 3), one));
    QCOMPARE(levelsWith(QVector3D(3, 1, 1), QVector3D(1.0f / 3.0f, 1, 1)), unscaled);

    // Instances that are smaller than the mesh get coarser levels.
    const QList<int> smaller = levelsWith(one, QVector3D(0.25f, 0.25f, 0.25f));
    QCOMPARE(smaller.size(), 10);
    QVERIFY(std::accumulate(smaller.cbegin(), smaller.cend(), 0)
            > std::accumulate(unscaled.cbegin(), unscaled.cend(), 0));
}

// With frustumCullingEnabled, the instances outside of the view are not drawn.
void tst_Instancing::autoLodCulling()
{
    AutoLodScene scene(this, { { QLatin1String("culling"), true } });
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());

    auto data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    QCOMPARE(instanceLevels(scene, data.first()).size(), 10);

    // Looking to the left, the instances on the right are out of view.
    scene.camera->setEulerRotation(QVector3D(0, 60, 0));
    QVERIFY(!grab(&scene.view).isNull());
    data = scene.autoLodData();
    auto levels = instanceLevels(scene, data.first());
    QVERIFY(levels.size() > 0);
    QVERIFY(levels.size() < 10);
    QVERIFY(levelsFollowDistance(levels));

    // Looking back, all of them are.
    scene.camera->setEulerRotation(QVector3D(0, 180, 0));
    QVERIFY(!grab(&scene.view).isNull());
    data = scene.autoLodData();
    QCOMPARE(instanceLevels(scene, data.first()).size(), 0);

    scene.camera->setEulerRotation(QVector3D(0, 0, 0));
    QVERIFY(!grab(&scene.view).isNull());
    data = scene.autoLodData();
    QCOMPARE(instanceLevels(scene, data.first()).size(), 10);
}

// instancingLodMin/Max limit the instances to a range of distances from the camera, and the
// levels are selected among those. The instance buffer that the passes without per-level data
// draw holds the same instances.
void tst_Instancing::autoLodRange()
{
    AutoLodScene scene(this, { { QLatin1String("lodMax"), 1500.0 } });
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());

    auto data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    auto levels = instanceLevels(scene, data.first());
    QVERIFY(levels.size() > 0);
    QVERIFY(levels.size() < 10);
    QVERIFY(levelsFollowDistance(levels));
    QCOMPARE(levels.first().level, 0);
    QVERIFY(levels.last().level > 0);
    for (const InstanceLevel &level : std::as_const(levels))
        QVERIFY(level.distance < 3000.0f);
    QCOMPARE(scene.renderModel()->instanceCount(), int(levels.size()));

    // Without the range, all the instances are drawn again.
    QVERIFY(scene.view.rootObject()->setProperty("lodMax", -1.0));
    QVERIFY(!grab(&scene.view).isNull());
    data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    QCOMPARE(instanceLevels(scene, data.first()).size(), 10);
    QCOMPARE(scene.renderModel()->instanceCount(), 10);
}

// Each view that draws the model has its own levels, as the views draw in the same frame.
void tst_Instancing::autoLodTwoViews()
{
    AutoLodScene scene(this, { { QLatin1String("secondView"), true } });
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());

    const auto data = scene.autoLodData();
    QCOMPARE(data.size(), 2);
    // Both cameras are at the origin, the second one selects coarser levels.
    const auto levels0 = instanceLevels(scene, data[0]);
    const auto levels1 = instanceLevels(scene, data[1]);
    QCOMPARE(levels0.size(), 10);
    QCOMPARE(levels1.size(), 10);
    QVERIFY(levelsFollowDistance(levels0));
    QVERIFY(levelsFollowDistance(levels1));
    QVERIFY(levelSum(levels0) != levelSum(levels1));
}

// A depth sorted table does not get the automatic per-instance level, so that it is drawn in one
// draw call in the sorted order, and gets it again when it is no longer sorted.
void tst_Instancing::autoLodSorted()
{
    AutoLodScene scene(this, { { QLatin1String("depthSorting"), true } });
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());
    QVERIFY(scene.autoLodData().isEmpty());

    QVERIFY(scene.view.rootObject()->setProperty("depthSorting", false));
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 1);

    // The data is released at the end of the first frame that does not use it.
    QVERIFY(scene.view.rootObject()->setProperty("depthSorting", true));
    QVERIFY(!grab(&scene.view).isNull());
    QVERIFY(scene.autoLodData().isEmpty());
}

void tst_Instancing::autoLodDepthToBounds_data()
{
    QTest::addColumn<QVector3D>("instanceScale");
    QTest::newRow("unscaled") << QVector3D(1, 1, 1);
    QTest::newRow("scaled") << QVector3D(3, 3, 3);
}

// The level of each instance follows its depth along the view direction to the nearest point of
// its bounding sphere, as a single model is measured to its bounds, with the switch distances
// grown by the scale of the instance.
void tst_Instancing::autoLodDepthToBounds()
{
    QFETCH(QVector3D, instanceScale);
    AutoLodScene scene(this, { { QLatin1String("spreadTable"), true },
                               { QLatin1String("instanceScale"), instanceScale } });
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());
    const auto data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    const auto &subsetLod = data.first();
    QVERIFY(!subsetLod.lodDistancesSq.isEmpty());

    // The mesh has one subset, so its bounds are those of the model, unscaled and centred on
    // its origin as the model has no transform but its position.
    const QQuick3DBounds3 bounds = scene.model->bounds();
    const QVector3D boundsCenter = (bounds.minimum() + bounds.maximum()) / 2;
    const float boundsRadius = (bounds.maximum() - bounds.minimum()).length() / 2;
    const float scale = instanceScale.x();
    const QVector3D cameraPosition = scene.camera->scenePosition();
    const QVector3D viewDirection = scene.camera->forward();

    // The level the instance at position gets when it is measured by distance.
    const auto levelAt = [&subsetLod, scale](float distance) {
        int level = 0;
        for (float switchSq : subsetLod.lodDistancesSq) {
            if (distance < qSqrt(switchSq) * scale)
                break;
            ++level;
        }
        return level;
    };

    int instanceCount = 0;
    bool radialDiffers = false;
    bool radiusDiffers = false;
    for (int level = 0; level < subsetLod.levelCount; ++level) {
        for (const QSSGRenderInstanceTableEntry &instance : levelInstances(subsetLod, level)) {
            const QVector3D toCenter = scene.instancePosition(instance) + boundsCenter * scale - cameraPosition;
            const float depth = qAbs(QVector3D::dotProduct(toCenter, viewDirection));
            const float radius = boundsRadius * scale;
            QCOMPARE(level, levelAt(qMax(0.0f, depth - radius)));
            // The scene has to tell the right measure from these two.
            radialDiffers |= levelAt(qMax(0.0f, toCenter.length() - radius)) != level;
            radiusDiffers |= levelAt(depth) != level;
            ++instanceCount;
        }
    }
    QCOMPARE(instanceCount, 30);
    QVERIFY(radialDiffers);
    QVERIFY(radiusDiffers);
}

// With an orthographic camera the levels do not follow the camera, but the instances within
// instancingLodMax do, and the levels are rebuilt from them when the camera moves.
void tst_Instancing::autoLodOrthographicRange()
{
    constexpr float lodMax = 1000.0f;
    AutoLodScene scene(this, { { QLatin1String("orthographic"), true },
                               { QLatin1String("lodMax"), lodMax } });
    QVERIFY(scene.isValid());

    const auto instancesInRange = [&scene]() {
        const QSSGRenderInstanceTable *table = scene.renderModel()->instanceTable;
        const auto *entries = reinterpret_cast<const QSSGRenderInstanceTableEntry *>(table->constData());
        int count = 0;
        for (int i = 0; i < table->count(); ++i)
            count += (scene.instancePosition(entries[i]) - scene.camera->scenePosition()).length() < lodMax;
        return count;
    };
    const auto instancesInLevels = [&scene]() {
        const auto data = scene.autoLodData();
        int count = 0;
        for (const auto &subsetLod : data)
            count += std::accumulate(subsetLod.counts.cbegin(), subsetLod.counts.cend(), 0);
        return count;
    };

    QVERIFY(!grab(&scene.view).isNull());
    const int nearCount = instancesInRange();
    QVERIFY(nearCount > 0);
    QCOMPARE(instancesInLevels(), nearCount);

    scene.camera->setZ(-700);
    QVERIFY(!grab(&scene.view).isNull());
    QVERIFY(instancesInRange() != nearCount);
    QCOMPARE(instancesInLevels(), instancesInRange());
}

// The levels are selected again when the camera moves, also by a small amount.
void tst_Instancing::autoLodCameraMoved()
{
    AutoLodScene scene(this);
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());
    const QVector3D selectedAt = scene.autoLodData().first().cameraPosition;

    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().first().cameraPosition, selectedAt);

    scene.camera->setZ(scene.camera->z() + 0.5f);
    QVERIFY(!grab(&scene.view).isNull());
    QVERIFY(qFuzzyCompare(scene.autoLodData().first().cameraPosition, scene.camera->scenePosition()));
    QVERIFY(scene.autoLodData().first().cameraPosition != selectedAt);
}

void tst_Instancing::autoLodStill_data()
{
    QTest::addColumn<QVariantMap>("properties");

    QTest::newRow("table") << QVariantMap();
    QTest::newRow("culling") << QVariantMap { { QStringLiteral("culling"), true } };
    QTest::newRow("range") << QVariantMap { { QStringLiteral("lodMax"), 1500.0 } };
    QTest::newRow("orthographic") << QVariantMap { { QStringLiteral("orthographic"), true } };
    QTest::newRow("instance-index") << QVariantMap { { QStringLiteral("instanceIndexMaterial"), true } };
}

// The levels are selected again only when what they depend on changes, not in every frame
// while the camera, the model and the table stand still.
void tst_Instancing::autoLodStill()
{
    QFETCH(QVariantMap, properties);

    AutoLodScene scene(this, properties);
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());
    const auto selected = scene.autoLodData();
    QCOMPARE(selected.size(), 1);

    // A new clear color makes the view render a frame, with the same levels.
    for (int frame = 1; frame <= 3; ++frame) {
        QVERIFY(scene.view.rootObject()->setProperty("clearColor", QColor(frame, frame, frame)));
        QVERIFY(!grab(&scene.view).isNull());
    }
    const auto data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    QCOMPARE(data.first().generation, selected.first().generation);
}

// A model that switches to another table gets the levels of that one, even when the two tables
// have the same update count.
void tst_Instancing::autoLodTableSwitch()
{
    AutoLodScene scene(this);
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());
    QVERIFY(scene.view.rootObject()->setProperty("mirroredTable", true));
    QVERIFY(!grab(&scene.view).isNull());

    const auto data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    const QSSGRenderInstanceTable *table = scene.renderModel()->instanceTable;
    QVERIFY(table);
    const auto *entries = reinterpret_cast<const QSSGRenderInstanceTableEntry *>(table->constData());
    QList<QVector3D> expected;
    for (int i = 0; i < table->count(); ++i)
        expected.append(scene.instancePosition(entries[i]));

    QList<QVector3D> actual;
    for (int level = 0; level < data.first().levelCount; ++level) {
        for (const QSSGRenderInstanceTableEntry &instance : levelInstances(data.first(), level))
            actual.append(scene.instancePosition(instance));
    }
    QCOMPARE(actual.size(), expected.size());
    for (const QVector3D &position : std::as_const(actual))
        QVERIFY2(expected.contains(position), "a level holds an instance of the old table");
}

// The depth and the normal passes draw each instance at its own level, as the main pass does:
// their silhouettes are those of the digits the main pass draws, white on black.
void tst_Instancing::autoLodDepthAndNormalPasses()
{
    const auto grabWith = [this](const QVariantMap &properties) {
        AutoLodScene scene(this, properties);
        return scene.isValid() ? grab(&scene.view) : QImage();
    };
    const QImage scene = grabWith({});
    QVERIFY(!scene.isNull());

    for (const char *property : { "depthSilhouette", "normalSilhouette" }) {
        const QImage silhouette = grabWith({ { QLatin1String(property), true } });
        QVERIFY(!silhouette.isNull());
        QCOMPARE(silhouette.size(), scene.size());
        int differing = 0;
        int lit = 0;
        for (int y = 0; y < scene.height(); ++y) {
            for (int x = 0; x < scene.width(); ++x) {
                const bool inScene = qGray(scene.pixel(x, y)) > 128;
                lit += inScene;
                differing += inScene != (qGray(silhouette.pixel(x, y)) > 128);
            }
        }
        QVERIFY(lit > 0);
        // Leave room for the edges, which the passes may rasterize differently.
        QVERIFY2(differing < lit / 50, qPrintable(QStringLiteral("%1: %2 of %3 pixels differ")
                                                     .arg(QLatin1String(property)).arg(differing).arg(lit)));
    }
}

// The data of the automatic LOD is kept while the model is in the layer, also when it is out
// of view, and released at the end of a frame of the layer that does not use it, or with
// the View3D.
void tst_Instancing::autoLodRelease()
{
    AutoLodScene scene(this, { { QLatin1String("culling"), true }, { QLatin1String("secondView"), true } });
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 2);

    // A View3D that goes away releases its data, the other one keeps its own.
    QQuickItem *secondView = scene.view.rootObject()->findChild<QQuickItem *>(QLatin1String("secondView"));
    QVERIFY(secondView);
    delete secondView;
    // The renderer of the View3D is destroyed on the render thread, after the next frame.
    for (int frame = 0; frame < 10 && scene.autoLodData().size() != 1; ++frame)
        QVERIFY(waitForFrames(&scene.view, 1));
    QCOMPARE(scene.autoLodData().size(), 1);

    // Out of view, the model is culled, but its data is kept.
    scene.camera->setEulerRotation(QVector3D(0, 180, 0));
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 1);
    scene.camera->setEulerRotation(QVector3D(0, 0, 0));

    // A hidden model is not in the layer.
    QVERIFY(scene.view.rootObject()->setProperty("modelVisible", false));
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 0);
    QVERIFY(scene.view.rootObject()->setProperty("modelVisible", true));
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 1);

    // A mesh without levels of detail does not use the automatic LOD.
    scene.model->setSource(QUrl(QLatin1String("#Cube")));
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 0);
}

// Inline View3Ds in one window prepare their frames before any of them renders, so their frames
// overlap. The data of each of them is still released at the end of its frame when it does not
// use it.
void tst_Instancing::autoLodReleaseInlineViews()
{
    AutoLodScene scene(this, { { QLatin1String("secondView"), true }, { QLatin1String("inlineViews"), true } });
    QVERIFY(scene.isValid());
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 2);

    QVERIFY(scene.view.rootObject()->setProperty("modelVisible", false));
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 0);

    QVERIFY(scene.view.rootObject()->setProperty("modelVisible", true));
    QVERIFY(!grab(&scene.view).isNull());
    QCOMPARE(scene.autoLodData().size(), 2);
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

void tst_Instancing::autoLodInstanceIndex_data()
{
    QTest::addColumn<qreal>("lodMax");
    QTest::newRow("table") << qreal(-1);
    QTest::newRow("ranged") << qreal(1000);
}

// A CustomMaterial that reads INSTANCE_INDEX does not turn the automatic per-instance LOD off,
// and gets the row of each instance in the table, although the instances are drawn level by
// level, and with instancingLodMax only those in the range.
void tst_Instancing::autoLodInstanceIndex()
{
    QFETCH(qreal, lodMax);

    AutoLodScene scene(this, { { QStringLiteral("instanceIndexMaterial"), true },
                               { QStringLiteral("lodMax"), lodMax } });
    QVERIFY(scene.isValid());
    const QImage image = grab(&scene.view);
    QVERIFY(!image.isNull());

    const auto data = scene.autoLodData();
    QCOMPARE(data.size(), 1);
    const QSSGRhiInstanceBufferData::SubsetLodData &subsetLod = data.first();
    QVERIFY(std::count_if(subsetLod.counts.cbegin(), subsetLod.counts.cend(), [](int c) { return c > 0; }) > 1);

    // The row of each instance of the levels has the same data in the table.
    const QSSGRenderInstanceTable *table = scene.renderModel()->instanceTable;
    QVERIFY(table);
    const auto *tableEntries = reinterpret_cast<const QSSGRenderInstanceTableEntry *>(table->constData());
    const auto *entries = reinterpret_cast<const QSSGRenderInstanceTableEntry *>(subsetLod.data.constData());
    const qsizetype count = subsetLod.data.size() / qsizetype(sizeof(QSSGRenderInstanceTableEntry));
    QCOMPARE(subsetLod.instanceIndices.size(), count);
    if (lodMax < 0)
        QCOMPARE(count, qsizetype(table->count()));
    else
        QVERIFY(count > 0 && count < table->count());
    QSet<qint32> rows;
    for (qsizetype i = 0; i < count; ++i) {
        const qint32 row = subsetLod.instanceIndices[i];
        QVERIFY(row >= 0 && row < table->count());
        QVERIFY(std::memcmp(&entries[i], &tableEntries[row], sizeof(QSSGRenderInstanceTableEntry)) == 0);
        rows.insert(row);
    }
    QCOMPARE(rows.size(), count);

    // The instances are drawn with the colors of their rows, see autolodindex.vert, and with
    // no others. The instances overlap, but each one shows some pixels.
    QSet<int> expectedReds;
    for (const qint32 row : std::as_const(rows))
        expectedReds.insert((row + 1) * 20);
    QSet<int> drawnReds;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor color = image.pixelColor(x, y);
            if (color.blue() <= 200)
                continue;
            const int red = qRound(color.red() / 20.0) * 20;
            QVERIFY2(qAbs(color.red() - red) <= FUZZ,
                     qPrintable(QStringLiteral("red %1 at %2, %3 is not that of a row").arg(color.red()).arg(x).arg(y)));
            drawnReds.insert(red);
        }
    }
    QCOMPARE(drawnReds, expectedReds);
}

QTEST_MAIN(tst_Instancing)
#include "tst_instancing.moc"
