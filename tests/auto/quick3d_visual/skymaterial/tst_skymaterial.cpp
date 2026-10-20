// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickView>
#include <QQuickWindow>

#include "../shared/util.h"

class tst_SkyMaterial : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void reloadDoesNotCrash();
    void nullTextureProperty_data();
    void nullTextureProperty();
};

void tst_SkyMaterial::initTestCase()
{
    QQuick3DDataTest::initTestCase();
    if (!initialized())
        return;
}

void tst_SkyMaterial::reloadDoesNotCrash()
{
    // Regression test for QTBUG-149007 (see skymaterial_reload.qml). It's a
    // use-after-free, so a clean run here isn't a guarantee -- this mainly
    // pays off under ASan/UBSan or QSG_RHI_DEBUG_LAYER=1 QSG_RHI_BACKEND=vulkan.
    QScopedPointer<QQuickView> view(createView(QLatin1String("skymaterial_reload.qml"), QSize(64, 64)));
    QVERIFY(view);
    QVERIFY(QTest::qWaitForWindowExposed(view.data()));

    QObject *rootObject = view->rootObject();
    QVERIFY(rootObject);

    // Toggle every frame to repeatedly hit the crash window.
    for (int i = 0; i < 20; ++i) {
        rootObject->setProperty("useReadyMaterial", (i % 2) == 0);
        QImage frame = grab(view.data());
        QVERIFY(!frame.isNull());
    }
}

void tst_SkyMaterial::nullTextureProperty_data()
{
    // Values of SkyMaterial.SkyboxMode
    QTest::addColumn<int>("skyboxMode");
    QTest::newRow("cubemap") << 0;
    QTest::newRow("screen-space") << 1;
}

void tst_SkyMaterial::nullTextureProperty()
{
    // A null texture property is declared as a sampler and bound to a dummy
    // texture. The sky must not wait for it to load before rendering.
    QFETCH(int, skyboxMode);
    QScopedPointer<QQuickView> view(createView(QLatin1String("skymaterial_null_texture.qml"), QSize(64, 64)));
    QVERIFY(view);
    view->rootObject()->setProperty("skyboxMode", skyboxMode);
    QVERIFY(QTest::qWaitForWindowExposed(view.data()));

    // The cube map based sky can take a few frames to render.
    QColor color;
    for (int i = 0; i < 10; ++i) {
        const QImage frame = grab(view.data());
        QVERIFY(!frame.isNull());
        color = frame.pixelColor(frame.width() / 2, frame.height() / 2);
        if (color.green() > 200)
            break;
    }
    QVERIFY2(color.green() > 200 && color.red() < 50 && color.blue() < 50, qPrintable(color.name()));
}

QTEST_MAIN(tst_SkyMaterial)

#include "tst_skymaterial.moc"
