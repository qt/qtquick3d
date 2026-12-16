// Copyright (C) 2021 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QSignalSpy>
#include <QScopedPointer>

#include <QtQuick3DParticles/private/qquick3dparticlespriteparticle_p.h>
#include <QtQuick3DParticles/private/qquick3dparticlemodelparticle_p.h>
#include <QtQuick3DParticles/private/qquick3dparticlesystem_p.h>
#include <QtQuick3DParticles/private/qquick3dparticleemitter_p.h>
#include <QtQml/qqmlparserstatus.h>

class TestSpriteParticle : public QQuick3DParticleSpriteParticle
{
public:
    using QQuick3DParticleSpriteParticle::QQuick3DParticleSpriteParticle;

    // Particles emitted so far, sorted by id
    QList<QQuick3DParticleData> emitted() const
    {
        QList<QQuick3DParticleData> list;
        for (const auto &d : m_particleData) {
            if (d.startTime >= 0.0f)
                list << d;
        }
        std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.index < b.index; });
        return list;
    }

    int aliveCount(int timeMs) const
    {
        const float timeS = timeMs / 1000.0f;
        int count = 0;
        for (const auto &d : m_particleData) {
            if (d.startTime >= 0.0f && timeS >= d.startTime && timeS <= d.startTime + d.lifetime)
                count++;
        }
        return count;
    }
};

static void compareParticles(const QList<QQuick3DParticleData> &actual, const QList<QQuick3DParticleData> &expected)
{
    QCOMPARE(actual.size(), expected.size());
    for (qsizetype i = 0; i < actual.size(); i++) {
        QCOMPARE(actual[i].index, expected[i].index);
        QCOMPARE(actual[i].startTime, expected[i].startTime);
        QCOMPARE(actual[i].lifetime, expected[i].lifetime);
        QCOMPARE(actual[i].startPosition, expected[i].startPosition);
        QCOMPARE(actual[i].startVelocity, expected[i].startVelocity);
    }
}


class tst_QQuick3DParticleSystem : public QObject
{
    Q_OBJECT

private slots:
    void testInitialization();
    void testSystem();
    void testRewind();
    void testRewindFullRingBuffer();
};

void tst_QQuick3DParticleSystem::testInitialization()
{
    QQuick3DParticleSystem *system = new QQuick3DParticleSystem();

    QCOMPARE(system->isRunning(), true);
    QCOMPARE(system->isPaused(), false);
    QCOMPARE(system->particleCount(), 0);
    QCOMPARE(system->startTime(), 0);
    QCOMPARE(system->time(), 0);
    QCOMPARE(system->logging(), false);
    QCOMPARE(system->useRandomSeed(), true);
    QCOMPARE(system->seed(), 0);

    delete system;
}

void tst_QQuick3DParticleSystem::testSystem()
{
    QQuick3DParticleSystem *system = new QQuick3DParticleSystem();

    QQuick3DParticleSpriteParticle *sp = new QQuick3DParticleSpriteParticle(system);
    sp->setMaxAmount(10);

    system->registerParticle(sp);
    QCOMPARE(system->particleCount(), 10);

    QQuick3DParticleModelParticle *mp = new QQuick3DParticleModelParticle(system);
    mp->setMaxAmount(10);

    system->registerParticle(mp);
    QCOMPARE(system->particleCount(), 20);

    system->setStartTime(2000);
    QCOMPARE(system->startTime(), 2000);

    system->setTime(2000);
    QCOMPARE(system->time(), 2000);

    system->setUseRandomSeed(false);
    QCOMPARE(system->useRandomSeed(), false);

    system->setSeed(1234);
    QCOMPARE(system->seed(), 1234);

    delete system;
}

struct RewindScene
{
    RewindScene(int maxAmount, int lifeSpan)
    {
        system = new QQuick3DParticleSystem();
        system->setRunning(false);
        system->setUseRandomSeed(false);
        particle = new TestSpriteParticle(system);
        particle->setMaxAmount(maxAmount);
        emitter = new QQuick3DParticleEmitter(system);
        emitter->setSystem(system);
        emitter->setParticle(particle);
        // One particle each 20 ms frame
        emitter->setEmitRate(50);
        emitter->setLifeSpan(lifeSpan);
        emitter->setParticleScaleVariation(0.5f);
        static_cast<QQmlParserStatus *>(system)->componentComplete();
    }
    ~RewindScene() { delete system; }

    // Advances the system frame by frame like the animation does
    void run(int from, int to)
    {
        for (int t = from; t <= to; t += 20)
            system->updateCurrentTime(t);
    }

    QQuick3DParticleSystem *system = nullptr;
    TestSpriteParticle *particle = nullptr;
    QQuick3DParticleEmitter *emitter = nullptr;
};

void tst_QQuick3DParticleSystem::testRewind()
{
    // Moving the time backwards and forwards again must give the same particles, not emit them again
    RewindScene scene(200, 1000);
    scene.run(0, 3000);
    const auto expected = scene.particle->emitted();
    QCOMPARE(expected.size(), 150);

    scene.run(1000, 3000);
    compareParticles(scene.particle->emitted(), expected);

    // Rewinding to the very beginning
    scene.run(0, 3000);
    compareParticles(scene.particle->emitted(), expected);
}

void tst_QQuick3DParticleSystem::testRewindFullRingBuffer()
{
    // When the particles wrap around the ring buffer, the re-emitted particles must neither
    // duplicate nor overwrite the alive ones.
    RewindScene scene(40, 400);
    QList<int> expectedAlive;
    for (int t = 0; t <= 3000; t += 20) {
        scene.system->updateCurrentTime(t);
        expectedAlive << scene.particle->aliveCount(t);
    }
    QVERIFY(expectedAlive.last() >= 20);

    for (int rewind = 0; rewind < 3; rewind++) {
        for (int t = 2800, i = 2800 / 20; t <= 3000; t += 20, i++) {
            scene.system->updateCurrentTime(t);
            QCOMPARE(scene.particle->aliveCount(t), expectedAlive[i]);
        }
    }
}

QTEST_MAIN(tst_QQuick3DParticleSystem)
#include "tst_qquick3dparticlesystem.moc"
