// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

#ifndef CUSTOMLIGHTDATA_H
#define CUSTOMLIGHTDATA_H

#include <QByteArray>
#include <QObject>
#include <qqmlintegration.h>
#include <QVector3D>
#include <QtQuick3D/qquick3dshaderstoragebufferdata.h>

class CustomLightData : public QQuick3DShaderStorageBufferData
{
    Q_OBJECT
    Q_PROPERTY(int count READ count WRITE setCount NOTIFY countChanged)
    Q_PROPERTY(QVector3D extents READ extents WRITE setExtents NOTIFY extentsChanged)
    Q_PROPERTY(QVector3D position READ position WRITE setPosition NOTIFY positionChanged)

    QML_NAMED_ELEMENT(CustomLightData)
public:
    explicit CustomLightData(QObject *parent = nullptr);
    int count() const;
    QVector3D extents() const;
    QVector3D position() const;
public Q_SLOTS:
    void setCount(int c);
    void setExtents(const QVector3D &ex);
    void setPosition(const QVector3D &pos);
Q_SIGNALS:
    void countChanged();
    void extentsChanged();
    void positionChanged();
private:
    void recalculate(int oldCount, bool fullRecalculate = false);
    QVector3D m_position;
    QVector3D m_extents;
    int m_count = 0;
    QByteArray m_data;
};

#endif
