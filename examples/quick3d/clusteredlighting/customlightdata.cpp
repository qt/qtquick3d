// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

#include "customlightdata.h"
#include <QVector4D>
#include <QRandomGenerator>

struct alignas(16) Light
{
    QVector4D color;
    QVector4D position;
    QVector4D intensity;
};

CustomLightData::CustomLightData(QObject *parent)
    : QQuick3DShaderStorageBufferData(parent)
{
}

int CustomLightData::count() const
{
    return m_count;
}

QVector3D CustomLightData::extents() const
{
    return m_extents;
}

QVector3D CustomLightData::position() const
{
    return m_position;
}

void CustomLightData::setExtents(const QVector3D &ex)
{
    if (m_extents == ex) return;
    m_extents = ex;
    recalculate(m_count, true);
    emit extentsChanged();
}

void CustomLightData::setCount(int count)
{
    if (m_count == count) return;
    int oldCount = m_count;
    m_count = count;
    recalculate(oldCount);
    emit countChanged();
}

void CustomLightData::setPosition(const QVector3D &pos)
{
    if (m_position == pos) return;
    m_position = pos;
    recalculate(m_count, true);
    emit positionChanged();
}

void CustomLightData::recalculate(int oldCount, bool fullRecalculate)
{
    QByteArray oldData = m_data;
    if (oldCount != m_count) {
        m_data.resize(m_count * sizeof(Light));
        m_data.fill(0);
        if (oldCount > 0)
            memcpy(m_data.data(), oldData.constData(), qMin(oldCount, m_count) * sizeof(Light));
    }
    if (m_count == 0 || m_extents.isNull()) {
        setBufferData(m_data);
        return;
    }
    QRandomGenerator *rand(QRandomGenerator::global());
    Light *lights = reinterpret_cast<Light *>(m_data.data());
    int index = fullRecalculate ? 0 : oldCount;
    for (int i = index; i < m_count; i++) {
        double radius = qSqrt(rand->bounded(1.0));
        double angle = rand->bounded(2.0 * M_PI);
        double x = radius * m_extents.x() * qCos(angle) + m_position.x();
        double y = rand->bounded(2.0 * m_extents.y()) - m_extents.y() + m_position.y();
        double z = radius * m_extents.z() * qSin(angle) + m_position.z();
        lights[i].position = QVector4D(x, y, z, 1.0f);

        double r = rand->bounded(0.5) + 0.5;
        double g = rand->bounded(0.5) + 0.5;
        double b = rand->bounded(0.5) + 0.5;
        lights[i].color = QVector4D(r, g, b, 1.0f);

        double intensity = 40.0 + rand->bounded(60.0);
        lights[i].intensity = QVector4D(intensity, 0, 0, 0);
    }
    setBufferData(m_data);
}
