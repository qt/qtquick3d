// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QQuickView>

#include "../shared/util.h"

class tst_Effects : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void nullTexture_data();
    void nullTexture();
};

static constexpr int FUZZ = 5;

void tst_Effects::nullTexture_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("2d") << QStringLiteral("null_texture.qml");
}

void tst_Effects::nullTexture()
{
    // A sampler without a texture gets a dummy texture, which must have been
    // filled with opaque black before the effect samples it.
    QFETCH(QString, file);
    QScopedPointer<QQuickView> view(createView(file, QSize(400, 400)));
    QVERIFY(view);
    QVERIFY(QTest::qWaitForWindowExposed(view.data()));

    const QImage result = grab(view.data());
    if (result.isNull())
        return; // was QFAIL'ed already

    QVERIFY(comparePixelNormPos(result, 0.5, 0.5, Qt::black, FUZZ));
}

QTEST_MAIN(tst_Effects)
#include "tst_effects.moc"
