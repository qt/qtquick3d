// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickView>

#include "../shared/util.h"

class tst_ShaderInstancing : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void instanceCount_data();
    void instanceCount();
    void liveInstanceCount();
    void motionVectors_data();
    void motionVectors();

private:
    QImage renderScene(QQuickView &view, const QVariantMap &properties);
};

void tst_ShaderInstancing::initTestCase()
{
    QQuick3DDataTest::initTestCase();
    if (!initialized())
        return;
}

static const int FUZZ = 5;

// Normalized position of the three squares in shaderinstancing.qml, one per
// INSTANCE_INDEX.
static const qreal LeftPos = 0.292;
static const qreal MidPos = 0.5;
static const qreal RightPos = 0.708;
static const qreal RowY = 0.5;

QImage tst_ShaderInstancing::renderScene(QQuickView &view, const QVariantMap &properties)
{
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties(properties);
    view.setSource(testFileUrl(QLatin1String("shaderinstancing.qml")));
    if (view.status() != QQuickView::Ready)
        return QImage();
    view.show();
    if (!QTest::qWaitForWindowExposed(&view))
        return QImage();
    return grab(&view);
}

void tst_ShaderInstancing::instanceCount_data()
{
    QTest::addColumn<bool>("shaded");
    QTest::addColumn<int>("instanceCount");
    QTest::addColumn<bool>("leftVisible");
    QTest::addColumn<bool>("midVisible");
    QTest::addColumn<bool>("rightVisible");

    // Zero is the interesting one: a draw with no instances has to be skipped
    // rather than issued.
    for (bool shaded : { false, true }) {
        const char *mode = shaded ? "shaded" : "unshaded";
        QTest::addRow("%s-none", mode) << shaded << 0 << false << false << false;
        QTest::addRow("%s-one", mode) << shaded << 1 << true << false << false;
        QTest::addRow("%s-two", mode) << shaded << 2 << true << true << false;
        QTest::addRow("%s-three", mode) << shaded << 3 << true << true << true;
    }
}

// Verifies that a mesh Model with ShaderInstancing draws exactly instanceCount
// instances, each placed by the vertex shader from INSTANCE_INDEX. The shaded
// rows follow the documented pattern of offsetting VERTEX; the unshaded ones
// write POSITION directly.
void tst_ShaderInstancing::instanceCount()
{
    QFETCH(bool, shaded);
    QFETCH(int, instanceCount);
    QFETCH(bool, leftVisible);
    QFETCH(bool, midVisible);
    QFETCH(bool, rightVisible);

    QQuickView view;
    const QImage result = renderScene(view, { { QLatin1String("instanceCount"), instanceCount },
                                              { QLatin1String("shaded"), shaded } });
    QVERIFY(!result.isNull());

    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, leftVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, midVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, rightVisible ? Qt::white : Qt::black, FUZZ));
}

// Verifies that changing instanceCount after the first frame takes effect.
void tst_ShaderInstancing::liveInstanceCount()
{
    QQuickView view;
    QImage result = renderScene(view, { { QLatin1String("instanceCount"), 1 } });
    QVERIFY(!result.isNull());
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::black, FUZZ));

    QVERIFY(view.rootObject());
    view.rootObject()->setProperty("instanceCount", 3);

    result = grab(&view);
    QVERIFY(!result.isNull());
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::white, FUZZ));
}

// The motion vector pass tracks the previous frame's instance transforms,
// which only exist for a table with CPU-side data. Verifies that a
// ShaderInstancing table, which has none, is not read there.
void tst_ShaderInstancing::motionVectors_data()
{
    QTest::addColumn<bool>("shaded");

    QTest::newRow("unshaded") << false;
    QTest::newRow("shaded") << true;
}

void tst_ShaderInstancing::motionVectors()
{
    QFETCH(bool, shaded);

    QQuickView view;
    const QImage result = renderScene(view, { { QLatin1String("instanceCount"), 3 },
                                              { QLatin1String("motionVectors"), true },
                                              { QLatin1String("shaded"), shaded } });
    QVERIFY(!result.isNull());

    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::white, FUZZ));
}

QTEST_MAIN(tst_ShaderInstancing)
#include "tst_shaderinstancing.moc"
