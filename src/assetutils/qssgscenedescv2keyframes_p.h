// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGSCENEDESCRIPTION_V2_KEYFRAMES_P_H
#define QSSGSCENEDESCRIPTION_V2_KEYFRAMES_P_H

//
//  W A R N I N G
//  -------------
//
// This file is not part of the Qt API.  It exists purely as an
// implementation detail.  This header file may change from version to
// version without notice, or even be removed.
//
// We mean it.
//

/*
Keyframe animation in the v2 scene description follows QtQuick.Timeline: a
Timeline resource owns KeyframeGroups (list "keyframeGroups") and the
TimelineAnimations that play it (list "animations"), and each KeyframeGroup
animates one property of one target object through its keyframes.

Timeline and TimelineAnimation are plain Objects. KeyframeGroup is specialized
so that its keyframes are not Objects of their own: a skinned character can
carry tens of thousands of keys, and a property bag, id and sync agent for each
would cost far more than the keys themselves. The keys are stored compactly
and written to the live group in one go.
*/

#include <QtQuick3DAssetUtils/private/qssgscenedescv2_p.h>

#include <QtCore/qeasingcurve.h>
#include <QtCore/qlist.h>
#include <QtCore/qmetatype.h>

QT_BEGIN_NAMESPACE

namespace QSSGSceneDescV2 {

struct Q_QUICK3DASSETUTILS_EXPORT Keyframe
{
    double frame = 0.0;
    QVariant value;
    // Eases the segment that ends at this key, as in QtQuick.Timeline.
    QEasingCurve easing;
    // The value holds until the next key instead of interpolating towards it
    // (a step). QtQuick.Timeline has no step keys, so a hold is written to the
    // live group and to QML as an extra key just before the next one.
    bool hold = false;
};

class Q_QUICK3DASSETUTILS_EXPORT KeyframeGroup : public Object
{
public:
    static constexpr double FrameEpsilon = 1e-6;
    // How far ahead of the next key the extra key for a hold is placed.
    static constexpr double HoldLead = 1e-3;

    KeyframeGroup();

    // The animated object (a reference) and the name of its property, which
    // may be a dotted sub-property such as "eulerRotation.y".
    QByteArray targetId() const;
    void setTargetId(const QByteArray &id);
    QByteArray targetProperty() const;
    void setTargetProperty(const QByteArray &name);

    // The type of the keys' values. Taken from the first key when not set;
    // values of other types are converted to it.
    QMetaType valueType() const { return m_valueType; }
    void setValueType(QMetaType type);

    // Keys, in frame order.
    qsizetype keyCount() const { return qsizetype(m_frames.size()); }
    double frameAt(qsizetype index) const { return m_frames.at(size_t(index)); }
    Keyframe keyAt(qsizetype index) const;
    QList<Keyframe> keys() const;
    // Replaces all keys. They are sorted by frame; of keys at the same frame
    // the last one is kept.
    void setKeys(const QList<Keyframe> &keys);
    // Inserts key, or replaces the key already at its frame. Returns its index.
    qsizetype upsertKey(const Keyframe &key, double epsilon = FrameEpsilon);
    bool removeKeyAt(qsizetype index);
    // The index of the key at frame, or -1.
    qsizetype indexOfKeyAt(double frame, double epsilon = FrameEpsilon) const;
    // The index of the first key at or after frame (keyCount() if none).
    qsizetype lowerBound(double frame) const;

    // The keys as the live group and QML export get them, holds expanded.
    QList<Keyframe> expandedKeys() const;

    // Whether the keys can use QtQuick.Timeline's binary keyframe format:
    // every easing is a plain curve type with default parameters, and the
    // value type is one the format carries at full precision.
    bool isPackable() const;
    // The binary keyframe data (as for KeyframeGroup::keyframeSource) of the
    // expanded keys, or empty when the keys are not packable.
    QByteArray packedKeyframeData() const;

    std::unique_ptr<Object> cloneObject() const override;
    void detach() override;

protected:
    void writeExtra(QCborStreamWriter &writer) const override;
    bool readExtra(const QString &key, QCborStreamReader &reader) override;
    void pushExtra() override;
    bool observesProperty(const QMetaProperty &property) const override;

private:
    QVariant normalized(const QVariant &value);
    quint16 easingIndex(const QEasingCurve &curve);
    void assignSorted(QList<Keyframe> keys);
    void writeKeysLive();

    enum class LiveMode : quint8 { None, Packed, Objects };

    QMetaType m_valueType;
    std::vector<double> m_frames;
    QVariantList m_values;
    std::vector<quint16> m_easing; // index into m_easingPalette
    std::vector<bool> m_hold;
    QList<QEasingCurve> m_easingPalette; // [0] is Linear
    LiveMode m_liveMode = LiveMode::None;
};

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_KEYFRAMES_P_H
