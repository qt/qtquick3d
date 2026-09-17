// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:critical reason:data-parser

#include "qssgscenedescv2keyframes_p.h"
#include "qssgscenedescv2serialization_p.h"

#include <QtCore/qcborarray.h>
#include <QtCore/qcborstreamreader.h>
#include <QtCore/qcborstreamwriter.h>
#include <QtCore/qcborvalue.h>
#include <QtCore/qloggingcategory.h>
#include <QtCore/qpoint.h>
#include <QtCore/qrect.h>
#include <QtCore/qsize.h>
#include <QtGui/qcolor.h>
#include <QtGui/qquaternion.h>
#include <QtGui/qvector2d.h>
#include <QtGui/qvector3d.h>
#include <QtGui/qvector4d.h>
#include <QtQml/qqmllist.h>

#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
#include <QtQuickTimeline/private/qquickkeyframe_p.h>
#include <QtQuickTimeline/private/qquicktimeline_p.h>
#endif

#include <algorithm>
#include <numeric>

QT_BEGIN_NAMESPACE

Q_STATIC_LOGGING_CATEGORY(lcSceneDescV2Keys, "qt.quick3d.assetutils.scenedescv2.keyframes")

namespace QSSGSceneDescV2 {

static constexpr QLatin1StringView kKeys("keys");
static constexpr QLatin1StringView kKeysType("type");
static constexpr QLatin1StringView kKeysFrames("frames");
static constexpr QLatin1StringView kKeysValues("values");
static constexpr QLatin1StringView kKeysEasings("easings");
static constexpr QLatin1StringView kKeysEasing("easing");
static constexpr QLatin1StringView kKeysHold("hold");

static constexpr QByteArrayView kTargetProperty("target");
static constexpr QByteArrayView kPropertyProperty("property");
static constexpr QByteArrayView kKeyframeSourceProperty("keyframeSource");

void registerBuiltinTypes()
{
    Object::registerType(QByteArrayLiteral("KeyframeGroup"), QByteArrayLiteral("QtQuick.Timeline"),
                         [] { return std::make_unique<KeyframeGroup>(); });
}

// -----------------------------------------------------------------------------
// Value flattening
//
// Key values of the common types are written as one flat array of numbers
// (three per key for a QVector3D, and so on), which keeps large groups small.
// Other types fall back to the generic [flags, tag, payload] value encoding,
// one per key.
// -----------------------------------------------------------------------------

static int componentCount(QMetaType type)
{
    switch (type.id()) {
    case QMetaType::Bool:
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Float:
    case QMetaType::Double:
        return 1;
    case QMetaType::QVector2D:
    case QMetaType::QPoint:
    case QMetaType::QPointF:
    case QMetaType::QSize:
    case QMetaType::QSizeF:
        return 2;
    case QMetaType::QVector3D:
        return 3;
    case QMetaType::QVector4D:
    case QMetaType::QQuaternion:
    case QMetaType::QColor:
    case QMetaType::QRect:
    case QMetaType::QRectF:
        return 4;
    default:
        return -1;
    }
}

static void appendComponents(QList<double> &out, const QVariant &value)
{
    switch (value.metaType().id()) {
    case QMetaType::Bool:
        out.append(value.toBool() ? 1.0 : 0.0);
        break;
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Float:
    case QMetaType::Double:
        out.append(value.toDouble());
        break;
    case QMetaType::QVector2D: {
        const QVector2D v = value.value<QVector2D>();
        out << v.x() << v.y();
        break;
    }
    case QMetaType::QPoint:
    case QMetaType::QPointF: {
        const QPointF v = value.toPointF();
        out << v.x() << v.y();
        break;
    }
    case QMetaType::QSize:
    case QMetaType::QSizeF: {
        const QSizeF v = value.toSizeF();
        out << v.width() << v.height();
        break;
    }
    case QMetaType::QVector3D: {
        const QVector3D v = value.value<QVector3D>();
        out << v.x() << v.y() << v.z();
        break;
    }
    case QMetaType::QVector4D: {
        const QVector4D v = value.value<QVector4D>();
        out << v.x() << v.y() << v.z() << v.w();
        break;
    }
    case QMetaType::QQuaternion: {
        const QQuaternion q = value.value<QQuaternion>();
        out << q.scalar() << q.x() << q.y() << q.z();
        break;
    }
    case QMetaType::QColor: {
        const QColor c = value.value<QColor>();
        out << c.redF() << c.greenF() << c.blueF() << c.alphaF();
        break;
    }
    case QMetaType::QRect:
    case QMetaType::QRectF: {
        const QRectF r = value.toRectF();
        out << r.x() << r.y() << r.width() << r.height();
        break;
    }
    default:
        break;
    }
}

static QVariant fromComponents(QMetaType type, const double *d)
{
    switch (type.id()) {
    case QMetaType::Bool:
        return QVariant(d[0] != 0.0);
    case QMetaType::Int:
        return QVariant(int(qRound64(d[0])));
    case QMetaType::UInt:
        return QVariant(uint(qRound64(d[0])));
    case QMetaType::LongLong:
        return QVariant(qint64(qRound64(d[0])));
    case QMetaType::ULongLong:
        return QVariant(quint64(qRound64(d[0])));
    case QMetaType::Float:
        return QVariant(float(d[0]));
    case QMetaType::Double:
        return QVariant(d[0]);
    case QMetaType::QVector2D:
        return QVariant(QVector2D(float(d[0]), float(d[1])));
    case QMetaType::QPoint:
        return QVariant(QPoint(qRound(d[0]), qRound(d[1])));
    case QMetaType::QPointF:
        return QVariant(QPointF(d[0], d[1]));
    case QMetaType::QSize:
        return QVariant(QSize(qRound(d[0]), qRound(d[1])));
    case QMetaType::QSizeF:
        return QVariant(QSizeF(d[0], d[1]));
    case QMetaType::QVector3D:
        return QVariant(QVector3D(float(d[0]), float(d[1]), float(d[2])));
    case QMetaType::QVector4D:
        return QVariant(QVector4D(float(d[0]), float(d[1]), float(d[2]), float(d[3])));
    case QMetaType::QQuaternion:
        return QVariant(QQuaternion(float(d[0]), float(d[1]), float(d[2]), float(d[3])));
    case QMetaType::QColor:
        return QVariant(QColor::fromRgbF(float(d[0]), float(d[1]), float(d[2]), float(d[3])));
    case QMetaType::QRect:
        return QVariant(QRect(qRound(d[0]), qRound(d[1]), qRound(d[2]), qRound(d[3])));
    case QMetaType::QRectF:
        return QVariant(QRectF(d[0], d[1], d[2], d[3]));
    default:
        return QVariant();
    }
}

// -----------------------------------------------------------------------------
// KeyframeGroup
// -----------------------------------------------------------------------------

KeyframeGroup::KeyframeGroup() : Object(QByteArrayLiteral("KeyframeGroup"), Kind::Object)
{
    setModule(QByteArrayLiteral("QtQuick.Timeline"));
    m_easingPalette.append(QEasingCurve(QEasingCurve::Linear));
}

QByteArray KeyframeGroup::targetId() const
{
    const Property *p = property(kTargetProperty.toByteArray());
    return p ? p->value().toByteArray() : QByteArray();
}

void KeyframeGroup::setTargetId(const QByteArray &id)
{
    setProperty(kTargetProperty.toByteArray(), QVariant(id), Property::IsObjectRef);
}

QByteArray KeyframeGroup::targetProperty() const
{
    const Property *p = property(kPropertyProperty.toByteArray());
    return p ? p->value().toString().toUtf8() : QByteArray();
}

void KeyframeGroup::setTargetProperty(const QByteArray &name)
{
    setProperty(kPropertyProperty.toByteArray(), QVariant(QString::fromUtf8(name)));
}

void KeyframeGroup::setValueType(QMetaType type)
{
    if (m_valueType == type)
        return;
    m_valueType = type;
    for (QVariant &value : m_values)
        value = normalized(value);
    writeKeysLive();
}

QVariant KeyframeGroup::normalized(const QVariant &value)
{
    if (!value.isValid())
        return value;
    if (!m_valueType.isValid()) {
        m_valueType = value.metaType();
        return value;
    }
    if (value.metaType() == m_valueType)
        return value;
    QVariant converted = value;
    if (converted.convert(m_valueType))
        return converted;
    qCWarning(lcSceneDescV2Keys, "Keyframe value of type '%s' does not convert to '%s' for '%s'",
              value.metaType().name(), m_valueType.name(), targetProperty().constData());
    return value;
}

quint16 KeyframeGroup::easingIndex(const QEasingCurve &input)
{
    const QEasingCurve curve = normalizedEasing(input);
    const qsizetype index = m_easingPalette.indexOf(curve);
    if (index >= 0)
        return quint16(index);
    if (m_easingPalette.size() >= std::numeric_limits<quint16>::max()) {
        qCWarning(lcSceneDescV2Keys, "Too many distinct easing curves; using Linear");
        return 0;
    }
    m_easingPalette.append(curve);
    return quint16(m_easingPalette.size() - 1);
}

Keyframe KeyframeGroup::keyAt(qsizetype index) const
{
    const size_t i = size_t(index);
    Keyframe key;
    key.frame = m_frames.at(i);
    key.value = m_values.at(index);
    key.easing = m_easingPalette.value(m_easing.at(i));
    key.hold = m_hold.at(i);
    return key;
}

QList<Keyframe> KeyframeGroup::keys() const
{
    QList<Keyframe> result;
    result.reserve(keyCount());
    for (qsizetype i = 0; i < keyCount(); ++i)
        result.append(keyAt(i));
    return result;
}

void KeyframeGroup::assignSorted(QList<Keyframe> keys)
{
    std::stable_sort(keys.begin(), keys.end(),
                     [](const Keyframe &a, const Keyframe &b) { return a.frame < b.frame; });
    m_frames.clear();
    m_values.clear();
    m_easing.clear();
    m_hold.clear();
    m_easingPalette.resize(1); // Linear; the rest is rebuilt from the keys
    m_frames.reserve(size_t(keys.size()));
    m_values.reserve(keys.size());
    m_easing.reserve(size_t(keys.size()));
    m_hold.reserve(size_t(keys.size()));
    for (const Keyframe &key : std::as_const(keys)) {
        // Of keys at the same frame, the later one wins.
        if (!m_frames.empty() && qAbs(m_frames.back() - key.frame) <= FrameEpsilon) {
            m_values.last() = normalized(key.value);
            m_easing.back() = easingIndex(key.easing);
            m_hold.back() = key.hold;
            continue;
        }
        m_frames.push_back(key.frame);
        m_values.append(normalized(key.value));
        m_easing.push_back(easingIndex(key.easing));
        m_hold.push_back(key.hold);
    }
}

void KeyframeGroup::setKeys(const QList<Keyframe> &keys)
{
    assignSorted(keys);
    writeKeysLive();
}

qsizetype KeyframeGroup::lowerBound(double frame) const
{
    return std::lower_bound(m_frames.cbegin(), m_frames.cend(), frame - FrameEpsilon) - m_frames.cbegin();
}

qsizetype KeyframeGroup::indexOfKeyAt(double frame, double epsilon) const
{
    qsizetype index = std::lower_bound(m_frames.cbegin(), m_frames.cend(), frame - epsilon) - m_frames.cbegin();
    if (index < keyCount() && qAbs(m_frames[size_t(index)] - frame) <= epsilon)
        return index;
    return -1;
}

qsizetype KeyframeGroup::upsertKey(const Keyframe &key, double epsilon)
{
    qsizetype index = indexOfKeyAt(key.frame, epsilon);
    if (index >= 0) {
        m_values[index] = normalized(key.value);
        m_easing[size_t(index)] = easingIndex(key.easing);
        m_hold[size_t(index)] = key.hold;
    } else {
        index = std::lower_bound(m_frames.cbegin(), m_frames.cend(), key.frame) - m_frames.cbegin();
        m_frames.insert(m_frames.begin() + index, key.frame);
        m_values.insert(index, normalized(key.value));
        m_easing.insert(m_easing.begin() + index, easingIndex(key.easing));
        m_hold.insert(m_hold.begin() + index, key.hold);
    }
    writeKeysLive();
    return index;
}

bool KeyframeGroup::removeKeyAt(qsizetype index)
{
    if (index < 0 || index >= keyCount())
        return false;
    m_frames.erase(m_frames.begin() + index);
    m_values.removeAt(index);
    m_easing.erase(m_easing.begin() + index);
    m_hold.erase(m_hold.begin() + index);
    writeKeysLive();
    return true;
}

QList<Keyframe> KeyframeGroup::expandedKeys() const
{
    QList<Keyframe> result;
    result.reserve(keyCount());
    for (qsizetype i = 0; i < keyCount(); ++i) {
        result.append(keyAt(i));
        if (!m_hold[size_t(i)] || i + 1 >= keyCount())
            continue;
        const double gap = m_frames[size_t(i) + 1] - m_frames[size_t(i)];
        if (gap <= 0)
            continue;
        Keyframe held;
        held.frame = m_frames[size_t(i) + 1] - std::min(HoldLead, gap / 2);
        held.value = m_values.at(i);
        result.append(held);
    }
    return result;
}

bool KeyframeGroup::isPackable() const
{
    switch (m_valueType.id()) {
    case QMetaType::Bool:
    case QMetaType::Int:
    case QMetaType::Float:
    case QMetaType::Double:
    case QMetaType::QVector2D:
    case QMetaType::QPoint:
    case QMetaType::QPointF:
    case QMetaType::QSize:
    case QMetaType::QSizeF:
    case QMetaType::QVector3D:
    case QMetaType::QVector4D:
    case QMetaType::QQuaternion:
    case QMetaType::QRect:
    case QMetaType::QRectF:
        break;
    default:
        // QColor is carried as 8-bit channels; other types not at all.
        return false;
    }
    std::vector<bool> used(size_t(m_easingPalette.size()), false);
    for (quint16 index : m_easing)
        used[index] = true;
    for (qsizetype i = 0; i < m_easingPalette.size(); ++i) {
        if (!used[size_t(i)])
            continue;
        const QEasingCurve &curve = m_easingPalette.at(i);
        if (curve.type() == QEasingCurve::BezierSpline || curve != QEasingCurve(curve.type()))
            return false;
    }
    return true;
}

// The binary keyframe format of QtQuick.Timeline (see its
// keyframes_file_specification.txt): ["QTimelineKeyframes", 1, metaType,
// [frame, easingType, value components..., ...]].
static QByteArray encodeKeyframeData(QMetaType type, const QList<Keyframe> &keys)
{
    QCborArray data;
    for (const Keyframe &key : keys) {
        data.append(key.frame);
        data.append(qint64(key.easing.type()));
        const QVariant &value = key.value;
        switch (type.id()) {
        case QMetaType::Bool:
            data.append(value.toBool());
            break;
        case QMetaType::Int:
            data.append(qint64(value.toInt()));
            break;
        case QMetaType::QPoint: {
            const QPoint p = value.toPoint();
            data.append(qint64(p.x()));
            data.append(qint64(p.y()));
            break;
        }
        case QMetaType::QSize: {
            const QSize s = value.toSize();
            data.append(qint64(s.width()));
            data.append(qint64(s.height()));
            break;
        }
        case QMetaType::QRect: {
            const QRect r = value.toRect();
            data.append(qint64(r.x()));
            data.append(qint64(r.y()));
            data.append(qint64(r.width()));
            data.append(qint64(r.height()));
            break;
        }
        default: {
            QList<double> components;
            appendComponents(components, value);
            for (double c : std::as_const(components))
                data.append(c);
            break;
        }
        }
    }
    const QCborArray document{ QStringLiteral("QTimelineKeyframes"), 1, qint64(type.id()), data };
    return QCborValue(document).toCbor();
}

QByteArray KeyframeGroup::packedKeyframeData() const
{
    if (!isPackable())
        return QByteArray();
    return encodeKeyframeData(m_valueType, expandedKeys());
}

std::unique_ptr<Object> KeyframeGroup::cloneObject() const
{
    auto copy = std::make_unique<KeyframeGroup>();
    copyInto(*copy);
    copy->m_valueType = m_valueType;
    copy->m_frames = m_frames;
    copy->m_values = m_values;
    copy->m_easing = m_easing;
    copy->m_hold = m_hold;
    copy->m_easingPalette = m_easingPalette;
    return copy;
}

void KeyframeGroup::detach()
{
    Object::detach();
    m_liveMode = LiveMode::None;
}

bool KeyframeGroup::observesProperty(const QMetaProperty &property) const
{
    // Loading keys into the live group clears its keyframeSource; that is not
    // an edit.
    return kKeyframeSourceProperty != property.name();
}

void KeyframeGroup::pushExtra()
{
    writeKeysLive();
}

void KeyframeGroup::writeKeysLive()
{
    QObject *group = m_obj.data();
    if (!group)
        return;
    // A group loaded from a keyframe source keeps it when the description
    // has no keys of its own.
    if (keyCount() == 0 && property(kKeyframeSourceProperty.toByteArray()))
        return;

    const QList<Keyframe> keys = expandedKeys();
#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
    auto *timelineGroup = qobject_cast<QQuickKeyframeGroup *>(group);
    // One load and one sort: much faster for many keys than appending them
    // one by one, which sorts for each.
    const bool packed = timelineGroup && isPackable() && !keys.isEmpty();
    QByteArray data;
    if (packed) {
        data = encodeKeyframeData(m_valueType, keys);
        if (m_liveMode == LiveMode::Packed && timelineGroup->keyframeData() == data)
            return;
    }
#endif

    QQmlListReference list(group, "keyframes");
    if (!list.isValid() || !list.canAppend() || !list.canClear()) {
        qCWarning(lcSceneDescV2Keys, "'%s' has no keyframes list", group->metaObject()->className());
        return;
    }

    // A group applies its timeline whenever one of its keys changes, and it
    // does so over its sorted keys, which can still hold the keys being
    // replaced. Out of its timeline while the keys change, the group applies
    // nothing; the timeline is applied once afterwards.
    QPointer<QObject> timeline = group->parent();
    const bool inTimeline = timeline && timeline->inherits("QQuickTimeline");
    if (inTimeline)
        group->setParent(nullptr);

    list.clear();
    const QList<QObject *> children = group->findChildren<QObject *>(Qt::FindDirectChildrenOnly);
    for (QObject *child : children) {
        if (child->inherits("QQuickKeyframe"))
            delete child;
    }

#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
    if (packed) {
        timelineGroup->setKeyframeData(data);
        m_liveMode = LiveMode::Packed;
    } else {
        if (timelineGroup && m_liveMode == LiveMode::Packed) {
            // An empty but valid key set replaces the group's copy of the
            // data, so loading the same data again later is not mistaken for
            // no change.
            timelineGroup->setKeyframeData(encodeKeyframeData(QMetaType::fromType<double>(), {}));
        }
#endif
        for (const Keyframe &key : keys) {
            QObject *live = Factory::create(QByteArrayLiteral("Keyframe"), nullptr,
                                            QByteArrayLiteral("QtQuick.Timeline"));
            if (!live) {
                qCWarning(lcSceneDescV2Keys, "Cannot create Keyframe objects: QtQuick.Timeline is not available");
                break;
            }
            live->setProperty("frame", key.frame);
            live->setProperty("easing", QVariant::fromValue(key.easing));
            live->setProperty("value", key.value);
            live->setParent(group);
            list.append(live);
        }
        m_liveMode = LiveMode::Objects;
#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
    }
#endif

    if (inTimeline && timeline) {
        group->setParent(timeline);
#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
        if (auto *liveTimeline = qobject_cast<QQuickTimeline *>(timeline.data()); liveTimeline && liveTimeline->enabled())
            liveTimeline->reevaluate();
#endif
    }
}

void KeyframeGroup::writeExtra(QCborStreamWriter &writer) const
{
    if (keyCount() == 0 && !m_valueType.isValid())
        return;

    writer.append(kKeys);
    writer.startMap();

    writer.append(kKeysType);
    writer.append(QString::fromUtf8(m_valueType.isValid() ? m_valueType.name() : ""));

    writer.append(kKeysFrames);
    writer.startArray(quint64(m_frames.size()));
    for (double frame : m_frames)
        writer.append(frame);
    writer.endArray();

    writer.append(kKeysValues);
    const int components = componentCount(m_valueType);
    if (components > 0) {
        QList<double> flat;
        flat.reserve(keyCount() * components);
        for (const QVariant &value : m_values) {
            const qsizetype before = flat.size();
            appendComponents(flat, value);
            // A value that did not convert still takes its slots.
            flat.resize(before + components);
        }
        writer.startArray(quint64(flat.size()));
        for (double c : std::as_const(flat))
            writer.append(c);
        writer.endArray();
    } else {
        writer.startArray(quint64(m_values.size()));
        for (const QVariant &value : m_values)
            writeValue(writer, Property(QByteArrayLiteral("value"), value));
        writer.endArray();
    }

    // Only the curves in use, renumbered.
    std::vector<int> remap(size_t(m_easingPalette.size()), -1);
    QList<QEasingCurve> used;
    std::vector<quint16> indices;
    indices.reserve(m_easing.size());
    bool anyEased = false;
    for (quint16 index : m_easing) {
        if (remap[index] < 0) {
            remap[index] = int(used.size());
            used.append(m_easingPalette.at(index));
        }
        indices.push_back(quint16(remap[index]));
        anyEased = anyEased || m_easingPalette.at(index) != QEasingCurve(QEasingCurve::Linear);
    }
    if (anyEased) {
        writer.append(kKeysEasings);
        writer.startArray(quint64(used.size()));
        for (const QEasingCurve &curve : std::as_const(used))
            writeEasing(writer, curve);
        writer.endArray();

        writer.append(kKeysEasing);
        writer.startArray(quint64(indices.size()));
        for (quint16 index : indices)
            writer.append(quint64(index));
        writer.endArray();
    }

    QList<quint64> holds;
    for (size_t i = 0; i < m_hold.size(); ++i) {
        if (m_hold[i])
            holds.append(quint64(i));
    }
    if (!holds.isEmpty()) {
        writer.append(kKeysHold);
        writer.startArray(quint64(holds.size()));
        for (quint64 index : std::as_const(holds))
            writer.append(index);
        writer.endArray();
    }

    writer.endMap();
}

bool KeyframeGroup::readExtra(const QString &key, QCborStreamReader &reader)
{
    if (key != kKeys)
        return false;
    if (!reader.isMap()) {
        reader.next();
        return true;
    }

    QMetaType type;
    QCborArray frames, values, holds, indices;
    QList<QEasingCurve> easings;
    reader.enterContainer();
    while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
        const QString name = readString(reader);
        if (name == kKeysType) {
            const QByteArray typeName = readString(reader).toUtf8();
            if (!typeName.isEmpty()) {
                type = metaTypeFromName(typeName);
                if (!type.isValid())
                    qCWarning(lcSceneDescV2Keys, "Unknown keyframe value type '%s'", typeName.constData());
            }
        } else if (name == kKeysFrames) {
            frames = QCborValue::fromCbor(reader).toArray();
        } else if (name == kKeysValues) {
            values = QCborValue::fromCbor(reader).toArray();
        } else if (name == kKeysEasings && reader.isArray()) {
            reader.enterContainer();
            while (reader.lastError() == QCborError::NoError && reader.hasNext())
                easings.append(readEasing(reader));
            if (reader.lastError() == QCborError::NoError)
                reader.leaveContainer();
        } else if (name == kKeysEasing) {
            indices = QCborValue::fromCbor(reader).toArray();
        } else if (name == kKeysHold) {
            holds = QCborValue::fromCbor(reader).toArray();
        } else {
            reader.next();
        }
    }
    if (reader.lastError() == QCborError::NoError)
        reader.leaveContainer();

    m_valueType = type;
    const qsizetype count = frames.size();
    const int components = componentCount(type);
    QList<Keyframe> keys(count);
    for (qsizetype i = 0; i < count; ++i) {
        Keyframe &k = keys[i];
        k.frame = frames.at(i).toDouble();
        if (components > 0) {
            double d[4] = {};
            for (int c = 0; c < components; ++c)
                d[c] = values.at(i * components + c).toDouble();
            k.value = fromComponents(type, d);
        } else if (i < values.size()) {
            // A generic value array, read through the stream decoder.
            QCborStreamReader valueReader(values.at(i).toCbor());
            Property p(QByteArrayLiteral("value"), QVariant());
            readValue(valueReader, p);
            k.value = p.value();
        }
        const qsizetype easing = qsizetype(indices.at(i).toInteger(0));
        if (easing >= 0 && easing < easings.size())
            k.easing = easings.at(easing);
    }
    for (const QCborValue &hold : std::as_const(holds)) {
        const qsizetype index = qsizetype(hold.toInteger(-1));
        if (index >= 0 && index < count)
            keys[index].hold = true;
    }
    assignSorted(keys);
    return true;
}

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE
