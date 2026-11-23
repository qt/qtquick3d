// Copyright (C) 2021 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickView>

#include "../shared/util.h"
#include "resultprobe.h"

class tst_Extension : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void simple();
    void renderResultHandles_data();
    void renderResultHandles();
    void renderResultNotScheduled();
};

void tst_Extension::initTestCase()
{
    QQuick3DDataTest::initTestCase();
}

extern int extensionCtorCount;
extern int extensionDtorCount;
extern int extensionFunctional;
extern int childExtensionCtorCount;
extern int childExtensionDtorCount;
extern int childExtensionFunctional;

void tst_Extension::simple()
{
    {
        QScopedPointer<QQuickView> view(createView(QLatin1String("simple.qml"), QSize(640, 480)));
        QVERIFY(view);
        QVERIFY(QTest::qWaitForWindowExposed(view.data()));

        const QImage result = grab(view.data());
        QVERIFY(!result.isNull());
    }

    QCOMPARE(extensionCtorCount, 1);
    QCOMPARE(childExtensionCtorCount, 1);
    QCOMPARE(extensionDtorCount, 1);
    QCOMPARE(childExtensionDtorCount, 1);

    // prepareData, prepareRender, render
    QVERIFY(extensionFunctional >= 3);
    QVERIFY(childExtensionFunctional >= 3);
}

void tst_Extension::renderResultHandles_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<bool>("depthTexture");

    QTest::newRow("depth-stencil buffer") << QStringLiteral("renderresults.qml") << false;
    QTest::newRow("depth texture") << QStringLiteral("renderresults_depthtexture.qml") << true;
}

// The handles for the render results and the render pass attachments refer to
// the resources used in the frame, and are retired when a resize replaces or
// rebuilds those resources.
void tst_Extension::renderResultHandles()
{
    QFETCH(QString, file);
    QFETCH(bool, depthTexture);

    resetResultProbeState();
    QScopedPointer<QQuickView> view(createView(file, QSize(320, 240)));
    QVERIFY(view);
    QVERIFY(QTest::qWaitForWindowExposed(view.data()));

    QTRY_VERIFY(resultProbeState().colorSize.isValid() && resultProbeState().depthResultSize.isValid()
                && resultProbeState().depthStencilSize.isValid());
    const ResultProbeState before = resultProbeState();
    QCOMPARE(before.depthStencilIsTexture, depthTexture);
    QCOMPARE(before.depthStencilIsRenderBuffer, !depthTexture);
    QCOMPARE(before.colorSize, before.depthResultSize);
    QCOMPARE(before.depthStencilSize, before.colorSize);
    QCOMPARE(before.renderAttachmentCount, 1);
    QTRY_COMPARE(resultProbeState().prepareAttachmentCount, 1);

    view->resize(400, 300);
    QTRY_VERIFY(resultProbeState().colorSize.isValid() && resultProbeState().colorSize != before.colorSize
                && resultProbeState().depthResultSize != before.depthResultSize
                && resultProbeState().depthStencilSize != before.depthStencilSize);

    const ResultProbeState after = resultProbeState();
    QCOMPARE(after.colorSize, after.depthResultSize);
    QCOMPARE(after.depthStencilSize, after.colorSize);
    QVERIFY(after.depthResultChanges > before.depthResultChanges);
    QVERIFY(after.colorChanges > before.colorChanges);
    QVERIFY(after.depthStencilChanges > before.depthStencilChanges);
    QVERIFY(!after.replacedHandleStillValid);
}

// A render result is only handed out in the frames where it is produced, so a
// valid handle never refers to the result of an earlier frame, even though the
// renderer keeps the texture around.
void tst_Extension::renderResultNotScheduled()
{
    resetResultProbeState();
    QScopedPointer<QQuickView> view(createView(QStringLiteral("renderresults.qml"), QSize(320, 240)));
    QVERIFY(view);
    QVERIFY(QTest::qWaitForWindowExposed(view.data()));

    auto *probe = view->rootObject()->findChild<ResultProbe *>(QStringLiteral("probe"));
    QVERIFY(probe);
    QTRY_VERIFY(resultProbeState().depthResultValid);

    // Nothing else in the scene needs the depth texture.
    int frames = resultProbeState().frames;
    probe->setScheduleDepthResult(false);
    QTRY_VERIFY(resultProbeState().frames > frames && !resultProbeState().depthResultValid);

    const QSize colorSize = resultProbeState().colorSize;
    view->resize(400, 300);
    QTRY_VERIFY(resultProbeState().colorSize.isValid() && resultProbeState().colorSize != colorSize);
    QVERIFY(!resultProbeState().depthResultValid);

    // Scheduled again, the result is produced at the current size.
    probe->setScheduleDepthResult(true);
    QTRY_VERIFY(resultProbeState().depthResultValid);
    QCOMPARE(resultProbeState().depthResultSize, resultProbeState().colorSize);
}

QTEST_MAIN(tst_Extension)
#include "tst_extension.moc"
