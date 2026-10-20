// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickView>
#include <QtQml/qqml.h>
#include <QtQuick3D/qquick3dshaderstoragebufferdata.h>
#include <rhi/qrhi.h>

#include "../shared/util.h"

// One draw command, supplied from the CPU.
class DrawCommand : public QQuick3DShaderStorageBufferData
{
    Q_OBJECT
    Q_PROPERTY(int vertexCount READ vertexCount WRITE setVertexCount)

public:
    int vertexCount() const { return m_vertexCount; }
    void setVertexCount(int vertexCount)
    {
        m_vertexCount = vertexCount;
        const QRhiIndirectDrawCommand cmd { quint32(vertexCount), 1, 0, 0 };
        setBufferData(QByteArray(reinterpret_cast<const char *>(&cmd), sizeof(cmd)));
    }

private:
    int m_vertexCount = 0;
};

class tst_IndirectShaderGeometry : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void drawCommands_data();
    void drawCommands();
    void instanced();
    void shaderInstancing_data();
    void shaderInstancing();
    void noBuffer();
    void cpuData();
    void runtimeBuffer();

private:
    bool showView(QQuickView &view, const QString &file, const QVariantMap &properties = {});
};

void tst_IndirectShaderGeometry::initTestCase()
{
    QQuick3DDataTest::initTestCase();
    if (!initialized())
        return;
    qmlRegisterType<DrawCommand>("IndirectTest", 1, 0, "DrawCommand");
}

static const int FUZZ = 5;

// The same probes as tst_shadergeometry, which shares quads.vert.
static const qreal LeftPos = 0.395;
static const qreal MidPos = 0.499;
static const qreal RightPos = 0.603;
static const qreal RowY = 0.615;

bool tst_IndirectShaderGeometry::showView(QQuickView &view, const QString &file, const QVariantMap &properties)
{
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(QSize(400, 400));
    view.setInitialProperties(properties);
    view.setSource(testFileUrl(file));
    if (view.status() != QQuickView::Ready)
        return false;
    view.show();
    return QTest::qWaitForWindowExposed(&view);
}

static bool indirectSupported(QQuickView &view)
{
    QRhi *rhi = view.rhi();
    return rhi && rhi->isFeatureSupported(QRhi::DrawIndirect)
            && rhi->isFeatureSupported(QRhi::Compute);
}

void tst_IndirectShaderGeometry::drawCommands_data()
{
    QTest::addColumn<QVariantList>("vertexCounts");
    QTest::addColumn<int>("commandStride");
    QTest::addColumn<int>("offset");
    QTest::addColumn<int>("drawCount");
    QTest::addColumn<bool>("leftVisible");
    QTest::addColumn<bool>("midVisible");
    QTest::addColumn<bool>("rightVisible");

    // The vertex count is only known on the GPU. Zero has to be a valid
    // command there, unlike a CPU-side zero-vertex draw.
    QTest::newRow("none") << QVariantList{ 0, 0, 0 } << 16 << 0 << 1 << false << false << false;
    QTest::newRow("one-triangle") << QVariantList{ 3, 0, 0 } << 16 << 0 << 1 << true << false << false;
    QTest::newRow("three-triangles") << QVariantList{ 9, 0, 0 } << 16 << 0 << 1 << true << true << true;
    // Picks the second command.
    QTest::newRow("offset") << QVariantList{ 9, 6, 0 } << 16 << 16 << 1 << true << true << false;
    // Commands 0 and 1 are read; command 2 is not.
    QTest::newRow("draw-count") << QVariantList{ 3, 6, 9 } << 16 << 0 << 2 << true << true << false;
    // With a 32-byte stride the second command read is still the second one written.
    QTest::newRow("stride") << QVariantList{ 0, 9, 3 } << 32 << 0 << 2 << true << true << true;
    QTest::newRow("zero-draw-count") << QVariantList{ 9, 9, 9 } << 16 << 0 << 0 << false << false << false;
}

// Verifies that the vertex count comes from the buffer a ComputePass wrote,
// and that offset, drawCount and stride select the commands read.
void tst_IndirectShaderGeometry::drawCommands()
{
    QFETCH(QVariantList, vertexCounts);
    QFETCH(int, commandStride);
    QFETCH(int, offset);
    QFETCH(int, drawCount);
    QFETCH(bool, leftVisible);
    QFETCH(bool, midVisible);
    QFETCH(bool, rightVisible);

    QQuickView view;
    QVERIFY(showView(view, QLatin1String("indirect.qml"),
                     { { QLatin1String("vertexCounts"), vertexCounts },
                       { QLatin1String("commandStride"), commandStride },
                       { QLatin1String("offset"), offset },
                       { QLatin1String("drawCount"), drawCount } }));
    const QImage result = grab(&view);
    if (result.isNull())
        return; // was QFAIL'ed already
    if (!indirectSupported(view))
        QSKIP("Indirect drawing or compute is not supported");

    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, leftVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, midVisible ? Qt::white : Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, rightVisible ? Qt::white : Qt::black, FUZZ));
}

// The instance count comes from the buffer too, so INSTANCE_INDEX works
// without ShaderInstancing.
void tst_IndirectShaderGeometry::instanced()
{
    QQuickView view;
    QVERIFY(showView(view, QLatin1String("indirect.qml"), { { QLatin1String("instanceCount"), 3 } }));

    const QImage result = grab(&view);
    if (result.isNull())
        return;
    if (!indirectSupported(view))
        QSKIP("Indirect drawing or compute is not supported");

    // Three instances, each shifted vertically, times three triangles: every
    // cell of the 3x3 grid must be lit.
    const qreal rows[] = { 0.407, 0.512, 0.615 };
    const qreal cols[] = { LeftPos, MidPos, RightPos };
    for (qreal y : rows) {
        for (qreal x : cols)
            QVERIFY(comparePixelNormPos(result, x, y, Qt::white, FUZZ));
    }
}

void tst_IndirectShaderGeometry::shaderInstancing_data()
{
    QTest::addColumn<int>("shaderInstanceCount");

    QTest::newRow("fewer") << 1;
    QTest::newRow("more") << 7;
}

// With ShaderInstancing, the instance count still comes from the buffer, and
// ShaderInstancing.instanceCount is ignored.
void tst_IndirectShaderGeometry::shaderInstancing()
{
    QFETCH(int, shaderInstanceCount);

    QQuickView view;
    QVERIFY(showView(view, QLatin1String("indirect.qml"),
                     { { QLatin1String("instanceCount"), 3 },
                       { QLatin1String("shaderInstanceCount"), shaderInstanceCount } }));

    const QImage result = grab(&view);
    if (result.isNull())
        return;
    if (!indirectSupported(view))
        QSKIP("Indirect drawing or compute is not supported");

    // Three instances, as in instanced(), and no fourth row above them.
    const qreal rows[] = { 0.407, 0.512, 0.615 };
    const qreal cols[] = { LeftPos, MidPos, RightPos };
    for (qreal y : rows) {
        for (qreal x : cols)
            QVERIFY(comparePixelNormPos(result, x, y, Qt::white, FUZZ));
    }
    for (qreal x : cols)
        QVERIFY(comparePixelNormPos(result, x, 0.302, Qt::black, FUZZ));
}

// No buffer means an empty geometry, and nothing is drawn. Setting a buffer
// afterwards takes the geometry from empty to drawable.
void tst_IndirectShaderGeometry::noBuffer()
{
    QQuickView view;
    QVERIFY(showView(view, QLatin1String("indirect.qml"), { { QLatin1String("hasBuffer"), false } }));
    QImage result = grab(&view);
    if (result.isNull())
        return;
    if (!indirectSupported(view))
        QSKIP("Indirect drawing or compute is not supported");
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::black, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::black, FUZZ));

    QVERIFY(view.rootObject());
    view.rootObject()->setProperty("hasBuffer", true);

    result = grab(&view);
    if (result.isNull())
        return;
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::white, FUZZ));
}

// The command uploaded from the CPU instead of written by a compute shader.
void tst_IndirectShaderGeometry::cpuData()
{
    QQuickView view;
    QVERIFY(showView(view, QLatin1String("cpudata.qml")));
    const QImage result = grab(&view);
    if (result.isNull())
        return;
    if (!view.rhi() || !view.rhi()->isFeatureSupported(QRhi::DrawIndirect))
        QSKIP("Indirect drawing is not supported");
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::black, FUZZ));
}

// A buffer that nothing else references, assigned after the scene is up, must
// still get a backend node.
void tst_IndirectShaderGeometry::runtimeBuffer()
{
    QQuickView view;
    QVERIFY(showView(view, QLatin1String("cpudata.qml"), { { QLatin1String("hasBuffer"), false } }));
    QImage result = grab(&view);
    if (result.isNull())
        return;
    if (!view.rhi() || !view.rhi()->isFeatureSupported(QRhi::DrawIndirect))
        QSKIP("Indirect drawing is not supported");
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::black, FUZZ));

    QVERIFY(view.rootObject());
    view.rootObject()->setProperty("hasBuffer", true);

    result = grab(&view);
    if (result.isNull())
        return;
    QVERIFY(comparePixelNormPos(result, LeftPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, MidPos, RowY, Qt::white, FUZZ));
    QVERIFY(comparePixelNormPos(result, RightPos, RowY, Qt::black, FUZZ));
}

QTEST_MAIN(tst_IndirectShaderGeometry)
#include "tst_indirectshadergeometry.moc"
