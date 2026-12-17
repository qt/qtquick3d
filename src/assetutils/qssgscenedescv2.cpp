// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:critical reason:data-parser

#include "qssgscenedescv2_p.h"
#include "qssgscenedescv2edit_p.h"
#include "qssgscenedescv2serialization_p.h"
#include "qssgscenedescv2sync_p.h"

#include <QtCore/qcbormap.h>
#include <QtCore/qcborstreamreader.h>
#include <QtCore/qcborstreamwriter.h>
#include <QtCore/qcborvalue.h>
#include <QtCore/qbuffer.h>
#include <QtCore/qdatastream.h>
#include <QtCore/qatomic.h>
#include <QtCore/qdir.h>
#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qjsonvalue.h>
#include <QtCore/qloggingcategory.h>
#include <QtCore/qmetasequence.h>
#include <QtCore/qmutex.h>
#include <QtCore/qpoint.h>
#include <QtCore/qrect.h>
#include <QtCore/qsize.h>
#include <QtCore/private/qtools_p.h>
#include <QtCore/qtemporarydir.h>
#include <QtGui/qcolor.h>
#include <QtGui/qfont.h>
#include <QtGui/qmatrix4x4.h>
#include <QtGui/qquaternion.h>
#include <QtGui/qvector2d.h>
#include <QtGui/qvector3d.h>
#include <QtGui/qvector4d.h>

#include <QtQml/private/qqmlmetatype_p.h>
#include <QtQml/private/qqmltype_p.h>
#include <QtQml/qqml.h>
#include <QtQml/qqmlcomponent.h>
#include <QtQml/qqmlcontext.h>
#include <QtQml/qqmlengine.h>
#include <QtQml/qqmlfile.h>
#include <QtQml/qqmllist.h>
#include <QtQml/qqmlparserstatus.h>

#include <QtQuick/qquickitem.h>
#include <QtQuick3D/qquick3dobject.h>
#include <QtQuick3D/private/qquick3dobject_p.h>
#include <QtQuick3DAssetImport/private/qssgassetimportmanager_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderbuffermanager_p.h>
#include <QtQuick3DUtils/private/qssgmesh_p.h>

#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
#include <QtQuickTimeline/private/qquicktimeline_p.h>
#include <QtQuickTimeline/private/qquickkeyframe_p.h>
#endif

#include <algorithm>
#include <limits>
#include <mutex>
#include <optional>

QT_BEGIN_NAMESPACE

Q_STATIC_LOGGING_CATEGORY(lcSceneDescV2, "qt.quick3d.assetutils.scenedescv2")

namespace QSSGSceneDescV2 {

// Document keys.
static constexpr QLatin1StringView kVersion("v");
static constexpr QLatin1StringView kResources("resources");
static constexpr QLatin1StringView kRoots("roots");
static constexpr QLatin1StringView kCustom("custom");
static constexpr QLatin1StringView kPayloads("payloads");
static constexpr QLatin1StringView kPayloadScheme("payload");

// Object map keys.
static constexpr QLatin1StringView kId("id");
static constexpr QLatin1StringView kName("name");
static constexpr QLatin1StringView kType("type");
static constexpr QLatin1StringView kModule("module");
static constexpr QLatin1StringView kProps("props");
static constexpr QLatin1StringView kChildren("children");
static constexpr QLatin1StringView kOwned("owned");
static constexpr QLatin1StringView kTemplates("templates");
static constexpr QLatin1StringView kMeta("meta");
// Importer keys, written by Node (Kind::Importer) and Resource
// (Kind::ResourceImporter); kImports2D is Node-only.
static constexpr QLatin1StringView kKind("kind");
static constexpr QLatin1StringView kSource("source");
static constexpr QLatin1StringView kKindImporter("importer");
static constexpr QLatin1StringView kImports2D("item2d");
static constexpr QLatin1StringView kImportOptions("importOptions");

// Special type tags for values that are not encoded by their QMetaType name.
static constexpr QLatin1StringView kTagRef("ref");
static constexpr QLatin1StringView kTagRefList("reflist");
static constexpr QLatin1StringView kTagNull("null"); // an invalid (unset) QVariant

// QDataStream version used for the generic payload encoding. Fixed so that
// documents stay readable across Qt releases.
static constexpr QDataStream::Version kDataStreamVersion = QDataStream::Qt_6_0;

// -----------------------------------------------------------------------------
// Value (QVariant) (de)serialization
//
// A value is the array [flags, typeTag, payload]. The tag is the QMetaType
// name, since type ids differ between builds. The payload is, in the order
// tried: ids for references; the CBOR type for scalars, strings and urls; an
// integer for enums; an array of numbers for colors, vectors, matrices and
// geometry; QDataStream bytes for anything streamable; a property map for
// other gadgets; and the string form as a last resort.
// -----------------------------------------------------------------------------


static void appendFloatArray(QCborStreamWriter &writer, const float *data, int count)
{
    writer.startArray(quint64(count));
    for (int i = 0; i < count; ++i)
        writer.append(double(data[i]));
    writer.endArray();
}


// The base directory of the current toCbor() or fromCbor(); thread-local so
// the recursive helpers need not pass it along.
namespace {
thread_local QUrl t_serializationBase;

struct SerializationBaseScope
{
    explicit SerializationBaseScope(const QUrl &base)
    {
        // A directory URL resolves relative paths only with a trailing slash.
        QUrl dir = base;
        if (dir.isValid() && !dir.isEmpty() && !dir.path().endsWith(QLatin1Char('/')))
            dir.setPath(dir.path() + QLatin1Char('/'));
        t_serializationBase = dir;
    }
    ~SerializationBaseScope() { t_serializationBase = QUrl(); }
};

// Whether url has a path and no scheme. A fragment-only URL such as "#Cube"
// must stay as written; resolving it would give the document directory.
static bool isRelativePath(const QUrl &url)
{
    return url.isRelative() && !url.path().isEmpty();
}

// The string form of a URL for the document: a relative path when the URL
// is a local file in the base directory, else the URL itself. A file outside
// it stays absolute, so it is still found when the document moves.
QString urlToDocument(const QUrl &url)
{
    const QUrl &base = t_serializationBase;
    if (base.isEmpty() || !base.isLocalFile() || !url.isLocalFile() || url.hasQuery())
        return url.toString();
    QString relative = QDir(base.toLocalFile()).relativeFilePath(url.toLocalFile());
    if (relative.isEmpty() || QDir::isAbsolutePath(relative) || relative == QLatin1String("..")
        || relative.startsWith(QLatin1String("../"))) {
        return url.toString();
    }
    // toLocalFile() drops a fragment; keep it.
    if (url.hasFragment())
        relative += QLatin1Char('#') + url.fragment();
    return relative;
}

QUrl urlFromDocument(const QString &text)
{
    const QUrl url(text);
    if (isRelativePath(url) && !t_serializationBase.isEmpty())
        return t_serializationBase.resolved(url);
    return url;
}
} // namespace

static bool isGadgetType(QMetaType metaType)
{
    return (metaType.flags() & QMetaType::IsGadget) && metaType.metaObject();
}

// The types stored as their QDataStream form. Only types whose stream
// operators read plain data qualify: a stream holding a QVariant reads any
// type its tag names, and the QtGui paint types (QPixmap, QImage, QBrush and
// what holds one) decode images, so neither may be read from a document.
// QVariantList and QVariantMap are stored element by element instead.
static bool isStreamedType(QMetaType metaType)
{
    static const QMetaType types[] = {
        QMetaType::fromType<QStringList>(),       QMetaType::fromType<QByteArrayList>(),
        QMetaType::fromType<QEasingCurve>(),      QMetaType::fromType<QFont>(),
        QMetaType::fromType<QList<int>>(),        QMetaType::fromType<QList<unsigned int>>(),
        QMetaType::fromType<QList<float>>(),      QMetaType::fromType<QList<double>>(),
        QMetaType::fromType<QList<QUrl>>(),       QMetaType::fromType<QList<QColor>>(),
        QMetaType::fromType<QList<QVector2D>>(),  QMetaType::fromType<QList<QVector3D>>(),
        QMetaType::fromType<QList<QVector4D>>(),  QMetaType::fromType<QList<QQuaternion>>(),
        QMetaType::fromType<QList<QMatrix4x4>>(),
    };
    return metaType.isValid() && std::find(std::begin(types), std::end(types), metaType) != std::end(types);
}

// Writes a Q_GADGET value as a map of its readable properties.
static void writeGadget(QCborStreamWriter &writer, const QVariant &value)
{
    const QMetaObject *mo = value.metaType().metaObject();
    writer.startMap();
    for (int i = 0; i < mo->propertyCount(); ++i) {
        const QMetaProperty mp = mo->property(i);
        if (!mp.isReadable() || !mp.isWritable())
            continue;
        writer.append(QString::fromUtf8(mp.name()));
        writeValue(writer, Property(mp.name(), mp.readOnGadget(value.constData())));
    }
    writer.endMap();
}

// Objects nest through children, owned lists and the like, and values
// through gadgets, lists and maps. Past these depths the rest is skipped
// rather than allowed to run the stack out (1 MB on Windows). A value level
// takes several KB of stack, so values get the lower limit.
static constexpr int kMaxReadDepth = 256;
static constexpr int kMaxValueDepth = 32;
static thread_local int readDepth = 0;
static thread_local int valueDepth = 0;

namespace {
struct ReadDepthGuard
{
    explicit ReadDepthGuard(int &depth = readDepth, int maxDepth = kMaxReadDepth)
        : m_depth(++depth), m_counter(depth), m_maxDepth(maxDepth)
    {
    }
    ~ReadDepthGuard() { --m_counter; }
    bool tooDeep() const { return m_depth > m_maxDepth; }

private:
    int m_depth;
    int &m_counter;
    int m_maxDepth;
};
} // namespace

// Reads a gadget map written by writeGadget() into a value of metaType.
static QVariant readGadget(QCborStreamReader &reader, QMetaType metaType)
{
    QVariant value(metaType);
    const QMetaObject *mo = metaType.metaObject();
    reader.enterContainer();
    while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
        const QString key = readString(reader);
        Property member(key.toUtf8(), QVariant());
        readValue(reader, member);
        const int index = mo->indexOfProperty(member.name().constData());
        if (index >= 0 && mo->property(index).isWritable())
            mo->property(index).writeOnGadget(value.data(), member.value());
    }
    if (reader.lastError() == QCborError::NoError)
        reader.leaveContainer();
    return value;
}

// Easing curves are stored as a readable map rather than their QDataStream
// form, so documents stay readable without Qt and bezier splines survive.
static constexpr QLatin1StringView kEasingType("type");
static constexpr QLatin1StringView kEasingAmplitude("amplitude");
static constexpr QLatin1StringView kEasingPeriod("period");
static constexpr QLatin1StringView kEasingOvershoot("overshoot");
static constexpr QLatin1StringView kEasingBezier("bezier");

static QEasingCurve bezierFromPoints(const QList<QPointF> &points)
{
    QEasingCurve curve(QEasingCurve::BezierSpline);
    for (qsizetype i = 0; i + 2 < points.size(); i += 3)
        curve.addCubicBezierSegment(points.at(i), points.at(i + 1), points.at(i + 2));
    return curve;
}

QEasingCurve normalizedEasing(const QEasingCurve &curve)
{
    switch (curve.type()) {
    case QEasingCurve::TCBSpline:
        return bezierFromPoints(curve.toCubicSpline());
    case QEasingCurve::Custom:
        qCWarning(lcSceneDescV2, "A custom easing function cannot be stored; using Linear");
        return QEasingCurve(QEasingCurve::Linear);
    default:
        return curve;
    }
}

void writeEasing(QCborStreamWriter &writer, const QEasingCurve &input)
{
    const QEasingCurve curve = normalizedEasing(input);
    const QEasingCurve defaults(curve.type());
    const QMetaEnum types = QMetaEnum::fromType<QEasingCurve::Type>();

    writer.startMap();
    writer.append(kEasingType);
    writer.append(QString::fromLatin1(types.valueToKey(curve.type())));
    if (curve.amplitude() != defaults.amplitude()) {
        writer.append(kEasingAmplitude);
        writer.append(curve.amplitude());
    }
    if (curve.period() != defaults.period()) {
        writer.append(kEasingPeriod);
        writer.append(curve.period());
    }
    if (curve.overshoot() != defaults.overshoot()) {
        writer.append(kEasingOvershoot);
        writer.append(curve.overshoot());
    }
    if (curve.type() == QEasingCurve::BezierSpline) {
        const QList<QPointF> points = curve.toCubicSpline();
        writer.append(kEasingBezier);
        writer.startArray(quint64(points.size() * 2));
        for (const QPointF &point : points) {
            writer.append(point.x());
            writer.append(point.y());
        }
        writer.endArray();
    }
    writer.endMap();
}

// The typed QCborStreamReader accessors assert on the type, and a document
// read from disk may hold anything, so these check the type first and skip
// an item that does not match.
static double readDouble(QCborStreamReader &reader)
{
    double result = 0;
    if (reader.lastError() != QCborError::NoError)
        return result;
    if (reader.isDouble())
        result = reader.toDouble();
    else if (reader.isFloat())
        result = reader.toFloat();
    else if (reader.isFloat16())
        result = reader.toFloat16();
    else if (reader.isInteger())
        result = double(reader.toInteger());
    reader.next();
    return result;
}

// Skips what is left of the current container and leaves it; leaving with
// items left over is an error in the stream reader.
static void leaveContainer(QCborStreamReader &reader)
{
    while (reader.lastError() == QCborError::NoError && reader.hasNext())
        reader.next();
    if (reader.lastError() == QCborError::NoError)
        reader.leaveContainer();
}

QEasingCurve readEasing(QCborStreamReader &reader)
{
    if (!reader.isMap()) {
        reader.next();
        return QEasingCurve();
    }
    QEasingCurve::Type type = QEasingCurve::Linear;
    std::optional<qreal> amplitude, period, overshoot;
    QList<QPointF> bezier;
    reader.enterContainer();
    while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
        const QString key = readString(reader);
        if (key == kEasingType) {
            const QByteArray name = readString(reader).toLatin1();
            bool ok = false;
            const int value = QMetaEnum::fromType<QEasingCurve::Type>().keyToValue(name.constData(), &ok);
            if (ok && value != QEasingCurve::Custom && value != QEasingCurve::TCBSpline)
                type = QEasingCurve::Type(value);
            else
                qCWarning(lcSceneDescV2, "Unknown easing type '%s'; using Linear", name.constData());
        } else if (key == kEasingAmplitude) {
            amplitude = readDouble(reader);
        } else if (key == kEasingPeriod) {
            period = readDouble(reader);
        } else if (key == kEasingOvershoot) {
            overshoot = readDouble(reader);
        } else if (key == kEasingBezier && reader.isArray()) {
            QList<double> values;
            reader.enterContainer();
            while (reader.lastError() == QCborError::NoError && reader.hasNext())
                values.append(readDouble(reader));
            if (reader.lastError() == QCborError::NoError)
                reader.leaveContainer();
            for (qsizetype i = 0; i + 1 < values.size(); i += 2)
                bezier.append(QPointF(values.at(i), values.at(i + 1)));
        } else {
            reader.next();
        }
    }
    if (reader.lastError() == QCborError::NoError)
        reader.leaveContainer();

    QEasingCurve curve = type == QEasingCurve::BezierSpline ? bezierFromPoints(bezier) : QEasingCurve(type);
    if (amplitude)
        curve.setAmplitude(*amplitude);
    if (period)
        curve.setPeriod(*period);
    if (overshoot)
        curve.setOvershoot(*overshoot);
    return curve;
}

void writeValue(QCborStreamWriter &writer, const Property &property)
{
    const QVariant &value = property.value();
    const Property::Flags flags = property.flags();

    writer.startArray(3);
    writer.append(quint64(flags.toInt()));

    if (flags.testFlag(Property::IsObjectRef)) {
        writer.append(kTagRef);
        writer.append(value.toByteArray());
        writer.endArray();
        return;
    }

    if (flags.testFlag(Property::IsObjectRefList)) {
        writer.append(kTagRefList);
        const QByteArrayList ids = value.value<QByteArrayList>();
        writer.startArray(quint64(ids.size()));
        for (const QByteArray &id : ids)
            writer.append(id);
        writer.endArray();
        writer.endArray();
        return;
    }

    if (!value.isValid()) {
        // An unset value, e.g. a QVariant-typed property that was never
        // assigned. Kept so the property list stays complete.
        writer.append(kTagNull);
        writer.append(QCborSimpleType::Null);
        writer.endArray();
        return;
    }

    const QMetaType metaType = value.metaType();
    const int typeId = metaType.id();
    writer.append(QString::fromUtf8(metaType.name()));

    if (metaType.flags() & (QMetaType::IsEnumeration | QMetaType::IsUnsignedEnumeration)) {
        writer.append(qint64(value.toLongLong()));
        writer.endArray();
        return;
    }

    switch (typeId) {
    case QMetaType::Bool:
        writer.append(value.toBool());
        break;
    case QMetaType::Int:
    case QMetaType::Short:
    case QMetaType::Long:
    case QMetaType::LongLong:
        writer.append(qint64(value.toLongLong()));
        break;
    case QMetaType::UInt:
    case QMetaType::UShort:
    case QMetaType::ULong:
    case QMetaType::ULongLong:
        writer.append(quint64(value.toULongLong()));
        break;
    case QMetaType::Float:
    case QMetaType::Double:
        writer.append(value.toDouble());
        break;
    case QMetaType::QString:
        writer.append(value.toString());
        break;
    case QMetaType::QByteArray:
        writer.append(value.toByteArray());
        break;
    case QMetaType::QUrl:
        writer.append(urlToDocument(value.toUrl()));
        break;
    case QMetaType::QColor: {
        const QColor c = value.value<QColor>();
        float rgba[4] = { c.redF(), c.greenF(), c.blueF(), c.alphaF() };
        appendFloatArray(writer, rgba, 4);
        break;
    }
    case QMetaType::QVector2D: {
        const QVector2D v = value.value<QVector2D>();
        float d[2] = { v.x(), v.y() };
        appendFloatArray(writer, d, 2);
        break;
    }
    case QMetaType::QVector3D: {
        const QVector3D v = value.value<QVector3D>();
        float d[3] = { v.x(), v.y(), v.z() };
        appendFloatArray(writer, d, 3);
        break;
    }
    case QMetaType::QVector4D: {
        const QVector4D v = value.value<QVector4D>();
        float d[4] = { v.x(), v.y(), v.z(), v.w() };
        appendFloatArray(writer, d, 4);
        break;
    }
    case QMetaType::QQuaternion: {
        const QQuaternion q = value.value<QQuaternion>();
        float d[4] = { q.scalar(), q.x(), q.y(), q.z() };
        appendFloatArray(writer, d, 4);
        break;
    }
    case QMetaType::QMatrix4x4: {
        const QMatrix4x4 m = value.value<QMatrix4x4>();
        appendFloatArray(writer, m.constData(), 16);
        break;
    }
    case QMetaType::QSize: {
        const QSize v = value.toSize();
        float d[2] = { float(v.width()), float(v.height()) };
        appendFloatArray(writer, d, 2);
        break;
    }
    case QMetaType::QSizeF: {
        const QSizeF v = value.toSizeF();
        float d[2] = { float(v.width()), float(v.height()) };
        appendFloatArray(writer, d, 2);
        break;
    }
    case QMetaType::QPoint: {
        const QPoint v = value.toPoint();
        float d[2] = { float(v.x()), float(v.y()) };
        appendFloatArray(writer, d, 2);
        break;
    }
    case QMetaType::QPointF: {
        const QPointF v = value.toPointF();
        float d[2] = { float(v.x()), float(v.y()) };
        appendFloatArray(writer, d, 2);
        break;
    }
    case QMetaType::QRect: {
        const QRect v = value.toRect();
        float d[4] = { float(v.x()), float(v.y()), float(v.width()), float(v.height()) };
        appendFloatArray(writer, d, 4);
        break;
    }
    case QMetaType::QRectF: {
        const QRectF v = value.toRectF();
        float d[4] = { float(v.x()), float(v.y()), float(v.width()), float(v.height()) };
        appendFloatArray(writer, d, 4);
        break;
    }
    case QMetaType::QEasingCurve:
        writeEasing(writer, value.value<QEasingCurve>());
        break;
    case QMetaType::QVariantList: {
        // Each element as a value of its own, so it goes through the same
        // checks when read back.
        const QVariantList list = value.toList();
        writer.startArray(quint64(list.size()));
        for (const QVariant &element : list)
            writeValue(writer, Property(QByteArray(), element));
        writer.endArray();
        break;
    }
    case QMetaType::QVariantMap:
    case QMetaType::QVariantHash: {
        const QVariantMap map = value.toMap();
        writer.startMap(quint64(map.size()));
        for (auto it = map.cbegin(); it != map.cend(); ++it) {
            writer.append(it.key());
            writeValue(writer, Property(QByteArray(), it.value()));
        }
        writer.endMap();
        break;
    }
    default:
        if (isStreamedType(metaType)) {
            // Tried before the gadget map since gadgets like QFont expose no
            // properties.
            QByteArray bytes;
            QDataStream stream(&bytes, QIODevice::WriteOnly);
            stream.setVersion(kDataStreamVersion);
            metaType.save(stream, value.constData());
            writer.append(bytes);
            break;
        }
        if (isGadgetType(metaType)) {
            writeGadget(writer, value);
            break;
        }
        // The string form may not read back as the same type.
        qCWarning(lcSceneDescV2, "Unsupported property type '%s' for '%s'; serializing as string",
                  metaType.name(), property.name().constData());
        writer.append(value.toString());
        break;
    }

    writer.endArray();
}

static QList<float> readFloatArray(QCborStreamReader &reader)
{
    QList<float> result;
    if (!reader.isArray()) {
        reader.next();
        return result;
    }
    reader.enterContainer();
    while (reader.lastError() == QCborError::NoError && reader.hasNext())
        result.append(float(readDouble(reader)));
    if (reader.lastError() == QCborError::NoError)
        reader.leaveContainer();
    return result;
}

QString readString(QCborStreamReader &reader)
{
    QString result;
    // A string read clears the last error, and reading on from a failed one
    // asserts, so stop at the first error.
    if (reader.lastError() != QCborError::NoError)
        return result;
    if (!reader.isString()) {
        reader.next();
        return result;
    }
    auto r = reader.readString();
    while (r.status == QCborStreamReader::Ok) {
        result += r.data;
        r = reader.readString();
    }
    return result;
}

QByteArray readByteArray(QCborStreamReader &reader)
{
    QByteArray result;
    if (reader.lastError() != QCborError::NoError)
        return result;
    if (!reader.isByteArray()) {
        reader.next();
        return result;
    }
    auto r = reader.readByteArray();
    while (r.status == QCborStreamReader::Ok) {
        result += r.data;
        r = reader.readByteArray();
    }
    return result;
}

// Reads the value array [flags, typeTag, payload].
void readValue(QCborStreamReader &reader, Property &property)
{
    if (reader.lastError() != QCborError::NoError)
        return;
    ReadDepthGuard depth(valueDepth, kMaxValueDepth);
    if (depth.tooDeep()) {
        qCWarning(lcSceneDescV2, "Skipping a value: values nest too deeply");
        reader.next(kMaxReadDepth); // fails with an error when nested deeper still
        return;
    }
    if (!reader.isArray()) {
        reader.next();
        return;
    }
    reader.enterContainer();
    if (!reader.hasNext()) {
        reader.leaveContainer();
        return;
    }

    Property::Flags flags;
    if (reader.isUnsignedInteger())
        flags = { Property::Flag(reader.toUnsignedInteger()) };
    reader.next();
    if (reader.lastError() != QCborError::NoError || !reader.hasNext()) {
        leaveContainer(reader);
        return;
    }

    const QString typeTag = readString(reader);

    if (typeTag == kTagRef) {
        const QByteArray id = readByteArray(reader);
        property = Property(property.name(), QVariant(id), flags);
    } else if (typeTag == kTagNull) {
        reader.next();
        property = Property(property.name(), QVariant(), flags);
    } else if (typeTag == kTagRefList) {
        QByteArrayList ids;
        if (reader.isArray()) {
            reader.enterContainer();
            while (reader.lastError() == QCborError::NoError && reader.hasNext())
                ids.append(readByteArray(reader));
            if (reader.lastError() == QCborError::NoError)
                reader.leaveContainer();
        }
        property = Property(property.name(), QVariant::fromValue(ids), flags);
    } else if (reader.isInteger() || reader.isUnsignedInteger() || reader.isNegativeInteger()) {
        // An enum. Without its type registered here it is read as an int
        // flagged IsEnumFlag.
        const QMetaType metaType = metaTypeFromName(typeTag.toUtf8());
        const qlonglong raw = reader.toInteger();
        reader.next();
        QVariant value(raw);
        if (!metaType.isValid() || !value.convert(metaType)) {
            value = QVariant(int(raw));
            flags |= Property::IsEnumFlag;
        } else if (metaType.flags() & (QMetaType::IsEnumeration | QMetaType::IsUnsignedEnumeration)) {
            flags |= Property::IsEnumFlag;
        }
        property = Property(property.name(), value, flags);
    } else if (typeTag == QLatin1StringView("QEasingCurve") && reader.isMap()) {
        // The readable map form; documents written before it hold the
        // QDataStream bytes, which the generic path below still reads.
        property = Property(property.name(), QVariant::fromValue(readEasing(reader)), flags);
    } else {
        const QMetaType metaType = metaTypeFromName(typeTag.toUtf8());
        QVariant value;
        switch (metaType.id()) {
        case QMetaType::Bool:
            value = reader.isBool() && reader.toBool();
            reader.next();
            break;
        case QMetaType::Int:
        case QMetaType::Short:
        case QMetaType::Long:
        case QMetaType::LongLong: {
            value = QVariant(qlonglong(reader.isInteger() ? reader.toInteger() : 0));
            reader.next();
            value.convert(metaType);
            break;
        }
        case QMetaType::UInt:
        case QMetaType::UShort:
        case QMetaType::ULong:
        case QMetaType::ULongLong: {
            value = QVariant(qulonglong(reader.isUnsignedInteger() ? reader.toUnsignedInteger() : 0));
            reader.next();
            value.convert(metaType);
            break;
        }
        case QMetaType::Float:
            value = float(readDouble(reader));
            break;
        case QMetaType::Double:
            value = readDouble(reader);
            break;
        case QMetaType::QString:
            value = readString(reader);
            break;
        case QMetaType::QByteArray:
            value = readByteArray(reader);
            break;
        case QMetaType::QUrl:
            value = urlFromDocument(readString(reader));
            break;
        case QMetaType::QColor: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 4)
                value = QColor::fromRgbF(d[0], d[1], d[2], d[3]);
            break;
        }
        case QMetaType::QVector2D: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 2)
                value = QVector2D(d[0], d[1]);
            break;
        }
        case QMetaType::QVector3D: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 3)
                value = QVector3D(d[0], d[1], d[2]);
            break;
        }
        case QMetaType::QVector4D: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 4)
                value = QVector4D(d[0], d[1], d[2], d[3]);
            break;
        }
        case QMetaType::QQuaternion: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 4)
                value = QQuaternion(d[0], d[1], d[2], d[3]);
            break;
        }
        case QMetaType::QMatrix4x4: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 16)
                value = QMatrix4x4(d.constData()).transposed(); // written column-major
            break;
        }
        case QMetaType::QSize: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 2)
                value = QSize(int(d[0]), int(d[1]));
            break;
        }
        case QMetaType::QSizeF: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 2)
                value = QSizeF(d[0], d[1]);
            break;
        }
        case QMetaType::QPoint: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 2)
                value = QPoint(int(d[0]), int(d[1]));
            break;
        }
        case QMetaType::QPointF: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 2)
                value = QPointF(d[0], d[1]);
            break;
        }
        case QMetaType::QRect: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 4)
                value = QRect(int(d[0]), int(d[1]), int(d[2]), int(d[3]));
            break;
        }
        case QMetaType::QRectF: {
            const QList<float> d = readFloatArray(reader);
            if (d.size() == 4)
                value = QRectF(d[0], d[1], d[2], d[3]);
            break;
        }
        case QMetaType::QVariantList: {
            QVariantList list;
            if (reader.isArray()) {
                reader.enterContainer();
                while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                    Property element{ QByteArray(), QVariant() };
                    readValue(reader, element);
                    list.append(element.value());
                }
                if (reader.lastError() == QCborError::NoError)
                    reader.leaveContainer();
            } else {
                reader.next();
            }
            value = list;
            break;
        }
        case QMetaType::QVariantMap:
        case QMetaType::QVariantHash: {
            QVariantMap map;
            if (reader.isMap()) {
                reader.enterContainer();
                while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                    const QString key = readString(reader);
                    Property element{ QByteArray(), QVariant() };
                    readValue(reader, element);
                    map.insert(key, element.value());
                }
                if (reader.lastError() == QCborError::NoError)
                    reader.leaveContainer();
            } else {
                reader.next();
            }
            value = map;
            value.convert(metaType);
            break;
        }
        default:
            if (reader.isMap()) {
                if (metaType.isValid() && isGadgetType(metaType)) {
                    value = readGadget(reader, metaType);
                } else {
                    qCWarning(lcSceneDescV2, "Cannot restore property '%s': type '%s' is not available",
                              property.name().constData(), qPrintable(typeTag));
                    reader.next(); // skip the whole map
                }
            } else if (reader.isByteArray()) {
                // A QDataStream payload, only for the types isStreamedType()
                // allows; anything else stays bytes.
                const QByteArray bytes = readByteArray(reader);
                if (isStreamedType(metaType) && metaType.hasRegisteredDataStreamOperators()) {
                    value = QVariant(metaType);
                    QDataStream stream(bytes);
                    stream.setVersion(kDataStreamVersion);
                    if (!metaType.load(stream, value.data()))
                        value = QVariant();
                } else if (metaType.isValid()) {
                    qCWarning(lcSceneDescV2, "Cannot restore property '%s': type '%s' is not read from documents",
                              property.name().constData(), qPrintable(typeTag));
                    value = bytes;
                } else {
                    qCWarning(lcSceneDescV2, "Cannot restore property '%s': type '%s' is not available",
                              property.name().constData(), qPrintable(typeTag));
                    value = bytes;
                }
            } else {
                // String fallback written by writeValue(); try to get the tagged
                // type back from its string form.
                value = readString(reader);
                if (metaType.isValid() && metaType.id() != QMetaType::QString) {
                    QVariant converted = value;
                    if (converted.convert(metaType))
                        value = converted;
                }
            }
            break;
        }
        property = Property(property.name(), value, flags);
    }

    leaveContainer(reader);
}

// -----------------------------------------------------------------------------
// Factory
// -----------------------------------------------------------------------------

// Registers the types of a module whose library is linked in, as importing
// it would, so that types resolve without a QML engine (when exporting QML
// from a tool, say). Returns false if that was tried before.
static bool registerLinkedModule(const QByteArray &module)
{
    static QMutex mutex;
    static QSet<QByteArray> tried;
    {
        QMutexLocker locker(&mutex);
        if (tried.contains(module))
            return false;
        tried.insert(module);
    }
    // Registered already (by an engine importing it): registering again
    // only warns about every type.
    const QString uri = QString::fromUtf8(module);
    if (QQmlMetaType::typeModule(uri, QTypeRevision()))
        return false;
    return QQmlMetaType::qmlRegisterModuleTypes(uri);
}

static QQmlType lookupTypeRegistered(const QByteArray &typeName, const QByteArray &module)
{
    const QString name = QString::fromUtf8(typeName);
    const QHashedStringRef nameRef(name.constData(), name.size());
    // Exact module, any version: an unversioned revision skips the version
    // check while still requiring the module to match. Types without a
    // module are QtQuick3D's.
    const QString moduleName = module.isEmpty() ? QStringLiteral("QtQuick3D") : QString::fromUtf8(module);
    const QQmlType type = QQmlMetaType::qmlType(nameRef, QHashedStringRef(moduleName.constData(), moduleName.size()),
                                                QTypeRevision());
    if (type.isValid())
        return type;
    qCDebug(lcSceneDescV2, "Type '%s' not found in module '%s'; matching by element name only",
            typeName.constData(), qPrintable(moduleName));
    // Match by element name across any module. A QML document of the same
    // name (an asset's component named after a QtQuick3D type, say) is not
    // the type.
    const QQmlType any = QQmlMetaType::qmlType(nameRef, QHashedStringRef(), QTypeRevision());
    return any.isComposite() ? QQmlType() : any;
}

static QQmlType lookupType(const QByteArray &typeName, const QByteArray &module)
{
    QQmlType type = lookupTypeRegistered(typeName, module);
    if (!type.isValid() && registerLinkedModule(module.isEmpty() ? QByteArrayLiteral("QtQuick3D") : module))
        type = lookupTypeRegistered(typeName, module);
    return type;
}

const QMetaObject *Factory::resolveMetaObject(const QByteArray &typeName, const QByteArray &module)
{
    const QQmlType type = lookupType(typeName, module);
    return type.isValid() ? type.metaObject() : nullptr;
}

// The nearest QML engine up the QObject parent chain of start.
static QQmlEngine *findEngine(QObject *start, QQmlContext **context = nullptr)
{
    for (QObject *p = start; p; p = p->parent()) {
        if (QQmlEngine *engine = qmlEngine(p)) {
            if (context)
                *context = qmlContext(p);
            return engine;
        }
    }
    return nullptr;
}

bool isQmlIdentifier(QByteArrayView name)
{
    if (name.isEmpty() || QtMiscUtils::isAsciiDigit(name.front()))
        return false;
    for (char c : name) {
        if (!QtMiscUtils::isAsciiLetterOrNumber(c) && c != '_')
            return false;
    }
    return true;
}

QMetaType metaTypeFromName(QByteArrayView name)
{
    // QMetaType::fromName() asserts on a name that normalizes to nothing
    // (spaces, say), and normalizing stops at a NUL.
    for (char c : name) {
        if (uchar(c) < 0x20)
            return QMetaType();
    }
    const QByteArray normalized = QMetaObject::normalizedType(name.toByteArray().constData());
    return normalized.isEmpty() ? QMetaType() : QMetaType::fromName(normalized);
}

bool isDottedQmlIdentifier(QByteArrayView name)
{
    if (name.isEmpty())
        return false;
    qsizetype start = 0;
    while (start <= name.size()) {
        qsizetype end = name.indexOf('.', start);
        if (end < 0)
            end = name.size();
        if (!isQmlIdentifier(name.sliced(start, end - start)))
            return false;
        start = end + 1;
    }
    return true;
}

QObject *Factory::create(const QByteArray &typeName, QObject *parent, const QByteArray &module)
{
    QQmlType type = lookupType(typeName, module);
    if (!type.isValid() && !module.isEmpty() && !isDottedQmlIdentifier(module)) {
        qCWarning(lcSceneDescV2, "Cannot import module '%s' for type '%s': not a module URI",
                  module.constData(), typeName.constData());
    } else if (!type.isValid() && !module.isEmpty()) {
        // A module's types are registered once something imports it. A
        // description can name types from modules the process has not used
        // yet (QtQuick.Timeline, say), so import the module through the engine
        // of the live tree and look again.
        if (QQmlEngine *engine = findEngine(parent)) {
            QQmlComponent importer(engine);
            importer.setData("import QtQml\nimport " + module + "\nQtObject {}\n", QUrl());
            std::unique_ptr<QObject> instance(importer.create());
            if (!instance) {
                qCWarning(lcSceneDescV2, "Cannot import module '%s' for type '%s': %s", module.constData(),
                          typeName.constData(), qPrintable(importer.errorString()));
            }
            type = lookupType(typeName, module);
        }
    }
    if (!type.isValid() || !type.isCreatable())
        return nullptr;
    // createWithQQmlData() allocates the object together with its QQmlData, so
    // the instance behaves like a properly created QML object (needed for
    // QQuick3DObject scene-graph bookkeeping).
    QObject *o = type.createWithQQmlData();
    if (o && parent)
        o->setParent(parent);
    return o;
}

QByteArray Factory::resolveElementName(const QMetaObject *metaObject, QByteArray *module)
{
    // A metaobject is also registered for anonymous revisions, and the
    // single-type lookup returns the last one inserted; search the named types.
    const QList<QQmlType> types = QQmlMetaType::qmlTypes();
    for (const QMetaObject *mo = metaObject; mo; mo = mo->superClass()) {
        for (const QQmlType &type : types) {
            if (type.metaObject() != mo || type.isComposite() || !type.isCreatable() || type.elementName().isEmpty())
                continue;
            if (module)
                *module = type.module().toUtf8();
            return type.elementName().toUtf8();
        }
    }
    if (module)
        module->clear();
    return QByteArray();
}

// -----------------------------------------------------------------------------
// Object
// -----------------------------------------------------------------------------

Object::Object(const QByteArray &typeName, Kind kind) : m_typeName(typeName), m_kind(kind) {}

Object::~Object()
{
    // Also leaves the Component's reverse index.
    detach();
}

void Object::setId(const QByteArray &id)
{
    if (id == m_id)
        return;
    // Only this object's own entry; its subtree keeps its ids.
    if (m_document) {
        const auto it = m_document->m_byId.constFind(m_id);
        if (it != m_document->m_byId.cend() && it.value() == this)
            m_document->m_byId.erase(it);
    }
    m_id = id;
    if (m_document && !m_id.isEmpty())
        m_document->m_byId.insert(m_id, this);
}

const QMetaObject *Object::metaObject() const
{
    if (m_obj)
        return m_obj->metaObject();
    if (!m_metaObjectResolved) {
        m_metaObject = Factory::resolveMetaObject(m_typeName, m_module);
        m_metaObjectResolved = true;
    }
    return m_metaObject;
}

// A property declared in a QML component (the parameter of an imported
// material, say) lives in the composite type's metaobject. Such properties
// are not marked designable (the property cache records only writable and
// resettable), yet they are the component's interface, so they count like a
// C++ type's own. The metaobject maps back to the composite type, or, for a
// component that was never registered as a type, to no type at all.
static bool isDeclaredByComposite(const QMetaProperty &property)
{
    const QMetaObject *mo = property.enclosingMetaObject();
    if (!mo || !mo->superClass())
        return false;
    const QQmlType type = QQmlMetaType::qmlType(mo);
    return !type.isValid() || type.isComposite();
}

static bool holdsComponent(const QMetaProperty &property)
{
    return property.metaType() == QMetaType::fromType<QQmlComponent *>();
}

bool Object::isUserFacingProperty(const QMetaProperty &property)
{
    // A component property holds a template, not a value (see templates).
    return property.isWritable() && !holdsComponent(property)
            && (property.isDesignable() || isDeclaredByComposite(property));
}

// A plain list of objects (QList<QQuick3DNode *>): QML assigns it like a list
// property, but it is written and read as a whole.
static bool holdsObjectSequence(const QMetaProperty &mp)
{
    const QMetaType type = mp.metaType();
    if (!QMetaType::canView(type, QMetaType::fromType<QMetaSequence::Iterable>()))
        return false;
    QVariant probe(type);
    const QMetaSequence::Iterable list = probe.view<QMetaSequence::Iterable>();
    return list.metaContainer().valueMetaType().flags().testFlag(QMetaType::PointerToQObject);
}

// A JS array arrives as a QVariantList; store it as the property's list type.
static QVariant toDeclaredListType(const QMetaObject *mo, const QByteArray &name, const QVariant &value)
{
    if (!mo || value.metaType() != QMetaType::fromType<QVariantList>())
        return value;
    const int index = mo->indexOfProperty(name.constData());
    if (index < 0)
        return value;
    const QMetaProperty mp = mo->property(index);
    const QMetaType target = mp.metaType();
    if (target == value.metaType() || QByteArrayView(mp.typeName()).startsWith("QQmlListProperty")
        || !QMetaType::canView(target, QMetaType::fromType<QMetaSequence::Iterable>())) {
        return value;
    }
    QVariant typed(target);
    QMetaSequence::Iterable list = typed.view<QMetaSequence::Iterable>();
    for (const QVariant &element : value.value<QVariantList>())
        list.append(element);
    return typed;
}

Property *Object::setProperty(const QByteArray &name, const QVariant &value, Property::Flags flags)
{
    const QVariant stored = flags.testAnyFlags(Property::IsObjectRef | Property::IsObjectRefList)
            ? value
            : toDeclaredListType(metaObject(), name, value);
    Property *p = property(name);
    if (p) {
        p->setValue(stored);
        p->setFlags(flags);
    } else {
        m_properties.emplace_back(name, stored, flags);
        p = &m_properties.back();
    }
    if (m_obj)
        writeProperty(*p);
    return p;
}

const Property *Object::property(const QByteArray &name) const
{
    for (const Property &p : m_properties) {
        if (p.name() == name)
            return &p;
    }
    return nullptr;
}

Property *Object::property(const QByteArray &name)
{
    for (Property &p : m_properties) {
        if (p.name() == name)
            return &p;
    }
    return nullptr;
}

bool Object::pushProperty(const QByteArray &name)
{
    Property *p = property(name);
    if (!p || !m_obj)
        return false;
    writeProperty(*p);
    return true;
}

bool Object::repushReference(const QByteArray &name)
{
    Property *p = property(name);
    if (!p || !m_obj || !p->flags().testAnyFlags(Property::IsObjectRef | Property::IsObjectRefList))
        return false;
    writeProperty(*p, false, true);
    return true;
}

// -----------------------------------------------------------------------------
// Object: owned objects
// -----------------------------------------------------------------------------

QByteArrayList Object::ownedListNames() const
{
    QByteArrayList names;
    names.reserve(qsizetype(m_owned.size()));
    for (const OwnedSlot &slot : m_owned)
        names.append(slot.listProperty);
    return names;
}

const Object::OwnedList &Object::ownedObjects(const QByteArray &listProperty) const
{
    static const OwnedList empty;
    for (const OwnedSlot &slot : m_owned) {
        if (slot.listProperty == listProperty)
            return slot.objects;
    }
    return empty;
}

Object *Object::addOwned(const QByteArray &listProperty, std::unique_ptr<Object> object)
{
    return insertOwned(listProperty, std::numeric_limits<size_t>::max(), std::move(object));
}

#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
// A timeline applies its keyframe groups when its frame changes; one whose
// groups changed while it is enabled is applied again right away.
static void reevaluateTimeline(QObject *live)
{
    if (auto *timeline = qobject_cast<QQuickTimeline *>(live)) {
        if (timeline->enabled())
            timeline->reevaluate();
    }
}
#else
static void reevaluateTimeline(QObject *) {}
#endif

Object *Object::insertOwned(const QByteArray &listProperty, size_t index, std::unique_ptr<Object> object)
{
    if (!object || listProperty.isEmpty())
        return nullptr;
    Object *raw = object.get();
    OwnedSlot *slot = nullptr;
    for (OwnedSlot &candidate : m_owned) {
        if (candidate.listProperty == listProperty) {
            slot = &candidate;
            break;
        }
    }
    if (!slot) {
        m_owned.push_back(OwnedSlot{ listProperty, {} });
        slot = &m_owned.back();
    }
    index = std::min(index, slot->objects.size());
    raw->m_ownerObject = this;
    raw->m_ownerList = listProperty;
    // Held in an object property, it is that property's value: a reference
    // stored there before would be written over it.
    if (const QMetaObject *mo = metaObject()) {
        const int property = mo->indexOfProperty(listProperty.constData());
        if (property >= 0 && (mo->property(property).metaType().flags() & QMetaType::PointerToQObject)) {
            m_properties.erase(std::remove_if(m_properties.begin(), m_properties.end(),
                                              [&](const Property &p) { return p.name() == listProperty; }),
                               m_properties.end());
        }
    }
    slot->objects.insert(slot->objects.begin() + std::ptrdiff_t(index), std::move(object));
    if (Component *document = indexOwner())
        document->indexObject(raw);

    if (m_obj && m_component && !raw->m_obj) {
        Component *component = m_component;
        if (QObject *live = Factory::create(raw->m_typeName, m_obj, raw->m_module)) {
            raw->bindCreated(live, component);
            raw->createOwnedLive(component);
            raw->pushLiveTree();
            rebuildLiveList(listProperty);
            raw->completeLiveTree();
            raw->observeLiveTree();
            reevaluateTimeline(m_obj);
        } else {
            qCWarning(lcSceneDescV2, "Cannot create '%s' in '%s'", raw->m_typeName.constData(), m_id.constData());
        }
        component->repushReferencesTo(collectIds(raw));
    }
    return raw;
}

size_t Object::indexOfOwned(const Object *object) const
{
    if (!object || object->m_ownerObject != this)
        return std::numeric_limits<size_t>::max();
    const OwnedList &list = ownedObjects(object->m_ownerList);
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].get() == object)
            return i;
    }
    return std::numeric_limits<size_t>::max();
}

static void destroyLive(Object *object);

std::unique_ptr<Object> Object::removeOwned(Object *object)
{
    for (OwnedSlot &slot : m_owned) {
        for (auto it = slot.objects.begin(); it != slot.objects.end(); ++it) {
            if (it->get() != object)
                continue;
            std::unique_ptr<Object> owned = std::move(*it);
            slot.objects.erase(it);
            owned->m_ownerObject = nullptr;
            owned->m_ownerList.clear();
            if (m_obj && owned->m_obj) {
#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
                // A group leaving an enabled timeline gives its target back
                // the value it had before the timeline animated it.
                auto *timeline = qobject_cast<QQuickTimeline *>(m_obj.data());
                auto *group = qobject_cast<QQuickKeyframeGroup *>(owned->m_obj.data());
                if (group && timeline && timeline->enabled() && group->target())
                    group->resetDefaultValue();
#endif
                // Out of the live list before the object goes away.
                rebuildLiveList(slot.listProperty);
                destroyLive(owned.get());
                reevaluateTimeline(m_obj);
            }
            // The caller may drop it, so no id may lead to it any more.
            if (Component *document = indexOwner())
                document->unindexObject(owned.get());
            return owned;
        }
    }
    return nullptr;
}

void Object::forEachOwned(const std::function<void(Object *)> &visitor) const
{
    for (const OwnedSlot &slot : m_owned) {
        for (const std::unique_ptr<Object> &child : slot.objects) {
            visitor(child.get());
            child->forEachOwned(visitor);
        }
    }
}

// -----------------------------------------------------------------------------
// Object: templates
// -----------------------------------------------------------------------------

static void visitObjectTree(Object *object, const std::function<void(Object *)> &visitor);

// Instantiates the template as it was when the component was made; the
// instances are not kept in sync.
class TemplateComponent : public QQmlComponent
{
public:
    TemplateComponent(QQmlEngine *engine, Component *document, std::unique_ptr<Node> root, QObject *parent)
        : QQmlComponent(engine, parent), m_document(document), m_root(std::move(root))
    {
    }

    QObject *create(QQmlContext *context = nullptr) override
    {
        Q_UNUSED(context);
        if (!m_document || !m_root)
            return nullptr;
        std::unique_ptr<Node> instance = m_root->clone();
        // The instance's objects have the prototype's ids; references between
        // them go to the instance's own (a skinned model to its own skeleton),
        // anything else to the document's.
        QHash<QByteArray, Object *> ids;
        visitObjectTree(instance.get(), [&ids](Object *object) {
            if (!object->id().isEmpty())
                ids.insert(object->id(), object);
        });
        m_document->m_idScopes.push_back(&ids);
        instance->createAndBindSubtree(nullptr, m_document);
        instance->pushAndObserveSubtree();
        m_document->m_idScopes.pop_back();
        QObject *live = instance->liveObject();
        instance->detach();
        return live;
    }
    QObject *beginCreate(QQmlContext *context) override { return create(context); }
    void completeCreate() override {}

    // The document is going away; nothing more is made from it.
    void invalidate() { m_document = nullptr; }

private:
    Component *m_document;
    std::unique_ptr<Node> m_root;
};

// A template makes its instances through QQmlComponent::create(), which the
// particle delegates call. Others, Loader3D's sourceComponent and
// Repeater3D's delegate among them, go through an incubator and would get
// nothing from a template.
namespace {
struct TemplateProperties
{
    QMutex mutex;
    QList<std::pair<QByteArray, QByteArray>> list = {
        { "QQuick3DParticleModelParticle", "delegate" },
        { "QQuick3DParticleModelBlendParticle", "delegate" },
        { "QQuick3DParticleModelShape", "delegate" },
    };
};
} // namespace
Q_GLOBAL_STATIC(TemplateProperties, templatePropertyList)

void Object::registerTemplateProperty(const QByteArray &className, const QByteArray &property)
{
    TemplateProperties *properties = templatePropertyList();
    QMutexLocker locker(&properties->mutex);
    if (!properties->list.contains(std::pair(className, property)))
        properties->list.append({ className, property });
}

bool Object::isTemplateProperty(const QMetaProperty &property)
{
    if (!property.isWritable() || !holdsComponent(property) || !property.enclosingMetaObject())
        return false;
    const std::pair<QByteArray, QByteArray> key(property.enclosingMetaObject()->className(), property.name());
    TemplateProperties *properties = templatePropertyList();
    QMutexLocker locker(&properties->mutex);
    return properties->list.contains(key);
}

QByteArrayList Object::templateProperties() const
{
    QByteArrayList names;
    if (const QMetaObject *mo = metaObject()) {
        for (int i = 0; i < mo->propertyCount(); ++i) {
            const QMetaProperty mp = mo->property(i);
            if (isTemplateProperty(mp))
                names.append(mp.name());
        }
    }
    return names;
}

QByteArrayList Object::templateNames() const
{
    QByteArrayList names;
    for (const TemplateSlot &slot : m_templates)
        names.append(slot.property);
    return names;
}

Node *Object::templateRoot(const QByteArray &property) const
{
    for (const TemplateSlot &slot : m_templates) {
        if (slot.property == property)
            return slot.root.get();
    }
    return nullptr;
}

// Visits object's owned objects and the templates they hold (a particle
// shape an emitter declares, holding the model it emits from).
static void visitOwned(Object *object, const std::function<void(Object *)> &visitor)
{
    object->forEachOwned([&visitor](Object *owned) {
        visitor(owned);
        owned->forEachTemplateObject(visitor);
    });
}

static void visitTemplateTree(Node *node, const std::function<void(Object *)> &visitor)
{
    visitor(node);
    visitOwned(node, visitor);
    node->forEachTemplateObject(visitor);
    for (const std::unique_ptr<Node> &child : node->children())
        visitTemplateTree(child.get(), visitor);
}

void Object::forEachTemplateObject(const std::function<void(Object *)> &visitor) const
{
    for (const TemplateSlot &slot : m_templates) {
        if (slot.root)
            visitTemplateTree(slot.root.get(), visitor);
    }
}

Node *Object::setTemplate(const QByteArray &property, std::unique_ptr<Node> root)
{
    if (!root) {
        takeTemplate(property);
        return nullptr;
    }
    if (const QMetaObject *mo = metaObject()) {
        const int index = mo->indexOfProperty(property.constData());
        if (index >= 0 && !isTemplateProperty(mo->property(index))) {
            qCWarning(lcSceneDescV2, "'%s' of '%s' cannot hold a template; only particle delegates can",
                      property.constData(), m_id.constData());
            return nullptr;
        }
    }
    TemplateSlot *slot = nullptr;
    for (TemplateSlot &candidate : m_templates) {
        if (candidate.property == property)
            slot = &candidate;
    }
    if (!slot) {
        m_templates.push_back(TemplateSlot{ property, nullptr, false });
        slot = &m_templates.back();
    } else {
        destroyTemplateLive(*slot);
        slot->root->m_templateHolder = nullptr;
        // The old tree goes; no id may lead to it any more.
        if (Component *document = indexOwner())
            document->unindexObject(slot->root.get());
    }
    root->m_templateHolder = this;
    root->m_templateProperty = property;
    slot->root = std::move(root);
    Node *raw = slot->root.get();
    if (Component *document = indexOwner())
        document->indexObject(raw);
    if (m_obj)
        createTemplatesLive();
    return raw;
}

std::unique_ptr<Node> Object::takeTemplate(const QByteArray &property)
{
    for (auto it = m_templates.begin(); it != m_templates.end(); ++it) {
        if (it->property != property)
            continue;
        destroyTemplateLive(*it);
        std::unique_ptr<Node> root = std::move(it->root);
        m_templates.erase(it);
        if (root) {
            root->m_templateHolder = nullptr;
            // The caller may drop it, so no id may lead to it any more.
            if (Component *document = indexOwner())
                document->unindexObject(root.get());
        }
        writeTemplateComponent(property);
        return root;
    }
    return nullptr;
}

Object *Object::templateHolder(QByteArray *property) const
{
    const Object *o = this;
    while (o && !o->m_templateHolder) {
        if (o->m_kind == Kind::Node || o->m_kind == Kind::Importer)
            o = static_cast<const Node *>(o)->parent();
        else
            o = o->m_ownerObject;
    }
    if (!o)
        return nullptr;
    if (property)
        *property = o->m_templateProperty;
    return o->m_templateHolder;
}

void Object::createTemplatesLive()
{
    if (!m_obj)
        return;
    for (TemplateSlot &slot : m_templates) {
        if (!slot.root)
            continue;
        if (!slot.root->m_obj) {
            // The prototype, for editing: not in the scene, and gone with
            // the holder's live object.
            slot.root->createAndBindSubtree(nullptr, m_component);
            if (QObject *prototype = slot.root->m_obj.data())
                prototype->setParent(m_obj);
            slot.root->pushAndObserveSubtree();
        }
        writeTemplateComponent(slot.property);
        slot.ready = true;
    }
}

void Object::destroyTemplateLive(TemplateSlot &slot)
{
    slot.ready = false;
    if (!slot.root || !slot.root->m_obj)
        return;
    QObject *prototype = slot.root->m_obj.data();
    slot.root->detach();
    prototype->deleteLater();
}

void Object::writeTemplateComponent(const QByteArray &property)
{
    if (!m_obj)
        return;
    // Checked again here: a template read before the type resolved got past
    // setTemplate()'s check.
    const int index = m_obj->metaObject()->indexOfProperty(property.constData());
    if (index < 0 || !isTemplateProperty(m_obj->metaObject()->property(index))) {
        qCWarning(lcSceneDescV2, "'%s' has no property '%s' that can hold a template", m_id.constData(),
                  property.constData());
        return;
    }
    const QMetaProperty mp = m_obj->metaObject()->property(index);
    QObject *previous = mp.read(m_obj).value<QQmlComponent *>();
    QQmlComponent *component = nullptr;
    if (Node *root = templateRoot(property)) {
        QQmlEngine *engine = findEngine(m_obj);
        if (!engine) {
            qCWarning(lcSceneDescV2, "Cannot make the template '%s' of '%s': the live object has no QML engine",
                      property.constData(), m_id.constData());
        } else {
            auto *made = new TemplateComponent(engine, m_component, root->clone(), m_obj);
            if (m_component) {
                m_component->m_templateComponents.removeIf(
                        [](const QPointer<TemplateComponent> &c) { return c.isNull(); });
                m_component->m_templateComponents.append(made);
            }
            component = made;
        }
    }
    {
        SyncAgent::Guard guard(m_agent.get());
        mp.write(m_obj, QVariant::fromValue(component));
    }
    if (auto *made = dynamic_cast<TemplateComponent *>(previous); made && previous != component) {
        if (m_component)
            m_component->m_templateComponents.removeOne(made);
        made->deleteLater();
    }
}

void Object::templateChanged()
{
    QByteArray property;
    Object *holder = templateHolder(&property);
    if (!holder || !holder->m_obj)
        return;
    // Not while the prototype is being made: the holder writes the
    // component once it is.
    for (const TemplateSlot &slot : holder->m_templates) {
        if (slot.property == property && slot.ready)
            holder->writeTemplateComponent(property);
    }
}

void Object::copyInto(Object &copy) const
{
    copy.m_module = m_module;
    copy.m_id = m_id;
    copy.m_objectName = m_objectName;
    copy.m_importSource = m_importSource;
    copy.m_metadata = m_metadata;
    for (const Property &p : m_properties)
        copy.m_properties.emplace_back(p.name(), p.value(), p.flags());
    for (const OwnedSlot &slot : m_owned) {
        for (const std::unique_ptr<Object> &child : slot.objects)
            copy.addOwned(slot.listProperty, child->cloneObject());
    }
    for (const TemplateSlot &slot : m_templates) {
        if (slot.root)
            copy.setTemplate(slot.property, slot.root->clone());
    }
}

std::unique_ptr<Object> Object::cloneObject() const
{
    auto copy = std::make_unique<Object>(m_typeName, m_kind);
    copyInto(*copy);
    return copy;
}

std::unique_ptr<Object> Resource::cloneObject() const
{
    auto copy = std::make_unique<Resource>(m_typeName, m_kind);
    copyInto(*copy);
    return copy;
}

// -----------------------------------------------------------------------------
// Object: type registry and serialization
// -----------------------------------------------------------------------------

namespace {
struct RegisteredType
{
    QByteArray typeName;
    QByteArray module;
    Object::TypeFactory factory;
};

struct TypeRegistry
{
    QMutex mutex;
    QList<RegisteredType> types;
    std::once_flag builtinsOnce;
};
Q_GLOBAL_STATIC(TypeRegistry, typeRegistry)
} // namespace

void Object::registerType(const QByteArray &typeName, const QByteArray &module, TypeFactory factory)
{
    TypeRegistry *registry = typeRegistry();
    QMutexLocker lock(&registry->mutex);
    for (RegisteredType &type : registry->types) {
        if (type.typeName == typeName && type.module == module) {
            type.factory = std::move(factory);
            return;
        }
    }
    registry->types.append(RegisteredType{ typeName, module, std::move(factory) });
}

static std::unique_ptr<Object> createRegistered(const QByteArray &typeName, const QByteArray &module)
{
    if (typeName.isEmpty())
        return nullptr;
    TypeRegistry *registry = typeRegistry();
    std::call_once(registry->builtinsOnce, registerBuiltinTypes);

    Object::TypeFactory factory;
    {
        QMutexLocker lock(&registry->mutex);
        for (const RegisteredType &type : std::as_const(registry->types)) {
            if (type.typeName == typeName && (type.module.isEmpty() || module.isEmpty() || type.module == module)) {
                factory = type.factory;
                break;
            }
        }
    }
    return factory ? factory() : nullptr;
}

void Object::write(QCborStreamWriter &writer) const
{
    writer.startMap();

    writer.append(kId);
    writer.append(m_id);

    writer.append(kName);
    writer.append(m_objectName);

    writer.append(kType);
    writer.append(QString::fromUtf8(m_typeName));

    if (!m_module.isEmpty()) {
        writer.append(kModule);
        writer.append(QString::fromUtf8(m_module));
    }

    writer.append(kProps);
    writer.startMap(quint64(m_properties.size()));
    for (const Property &p : m_properties) {
        writer.append(QString::fromUtf8(p.name()));
        writeValue(writer, p);
    }
    writer.endMap();

    if (!m_metadata.isEmpty()) {
        writer.append(kMeta);
        writer.startMap(quint64(m_metadata.size()));
        for (auto it = m_metadata.cbegin(); it != m_metadata.cend(); ++it) {
            writer.append(it.key());
            writeValue(writer, Property(it.key().toUtf8(), it.value()));
        }
        writer.endMap();
    }

    bool hasOwned = false;
    for (const OwnedSlot &slot : m_owned)
        hasOwned = hasOwned || !slot.objects.empty();
    if (hasOwned) {
        writer.append(kOwned);
        writer.startMap();
        for (const OwnedSlot &slot : m_owned) {
            if (slot.objects.empty())
                continue;
            writer.append(QString::fromUtf8(slot.listProperty));
            writer.startArray(quint64(slot.objects.size()));
            for (const std::unique_ptr<Object> &child : slot.objects)
                child->write(writer);
            writer.endArray();
        }
        writer.endMap();
    }

    if (!m_templates.empty()) {
        writer.append(kTemplates);
        writer.startMap(quint64(m_templates.size()));
        for (const TemplateSlot &slot : m_templates) {
            writer.append(QString::fromUtf8(slot.property));
            slot.root->write(writer);
        }
        writer.endMap();
    }

    writeExtra(writer);

    writer.endMap();
}

bool Object::readKey(const QString &key, QCborStreamReader &reader)
{
    if (key == kId) {
        m_id = readByteArray(reader);
    } else if (key == kName) {
        m_objectName = readByteArray(reader);
    } else if (key == kType) {
        m_typeName = readString(reader).toUtf8();
    } else if (key == kModule) {
        m_module = readString(reader).toUtf8();
    } else if (key == kProps) {
        if (reader.isMap()) {
            reader.enterContainer();
            while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                Property property(readString(reader).toUtf8(), QVariant());
                readValue(reader, property);
                m_properties.push_back(std::move(property));
            }
            if (reader.lastError() == QCborError::NoError)
                reader.leaveContainer();
        } else {
            reader.next();
        }
    } else if (key == kMeta) {
        if (reader.isMap()) {
            reader.enterContainer();
            while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                Property entry(readString(reader).toUtf8(), QVariant());
                readValue(reader, entry);
                m_metadata.insert(QString::fromUtf8(entry.name()), entry.value());
            }
            if (reader.lastError() == QCborError::NoError)
                reader.leaveContainer();
        } else {
            reader.next();
        }
    } else if (key == kOwned) {
        if (reader.isMap()) {
            reader.enterContainer();
            while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                const QByteArray listProperty = readString(reader).toUtf8();
                if (!reader.isArray()) {
                    reader.next();
                    continue;
                }
                reader.enterContainer();
                while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                    std::unique_ptr<Object> child =
                            readObject(reader, [] { return std::make_unique<Object>(QByteArray{}); });
                    if (child)
                        addOwned(listProperty, std::move(child));
                }
                if (reader.lastError() == QCborError::NoError)
                    reader.leaveContainer();
            }
            if (reader.lastError() == QCborError::NoError)
                reader.leaveContainer();
        } else {
            reader.next();
        }
    } else if (key == kTemplates) {
        if (reader.isMap()) {
            reader.enterContainer();
            while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                const QByteArray property = readString(reader).toUtf8();
                std::unique_ptr<Object> root =
                        readObject(reader, [] { return std::make_unique<Node>(QByteArray{}); });
                if (root && (root->kind() == Kind::Node || root->kind() == Kind::Importer))
                    setTemplate(property, std::unique_ptr<Node>(static_cast<Node *>(root.release())));
            }
            if (reader.lastError() == QCborError::NoError)
                reader.leaveContainer();
        } else {
            reader.next();
        }
    } else {
        return readExtra(key, reader);
    }
    return true;
}

void Object::read(QCborStreamReader &reader)
{
    ReadDepthGuard depth;
    if (depth.tooDeep()) {
        qCWarning(lcSceneDescV2, "Skipping an object: objects nest too deeply");
        reader.next(kMaxReadDepth); // fails with an error when nested deeper still
        return;
    }
    if (!reader.isMap()) {
        reader.next();
        return;
    }
    reader.enterContainer();

    while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
        const QString key = readString(reader);
        if (!readKey(key, reader))
            reader.next(); // skip the value of any unrecognised key to stay in sync
    }

    if (reader.lastError() == QCborError::NoError)
        reader.leaveContainer();
}

std::unique_ptr<Object> Object::readObject(QCborStreamReader &reader,
                                           const std::function<std::unique_ptr<Object>()> &makeDefault)
{
    ReadDepthGuard depth;
    if (depth.tooDeep()) {
        qCWarning(lcSceneDescV2, "Skipping an object: objects nest too deeply");
        reader.next(kMaxReadDepth);
        return nullptr;
    }
    if (!reader.isMap()) {
        reader.next();
        return nullptr;
    }
    reader.enterContainer();

    // The header keys come first (see write()); they pick the class.
    QByteArray id, name, typeName, module;
    QString pendingKey;
    bool hasPendingKey = false;
    while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
        const QString key = readString(reader);
        if (key == kId) {
            id = readByteArray(reader);
        } else if (key == kName) {
            name = readByteArray(reader);
        } else if (key == kType) {
            typeName = readString(reader).toUtf8();
        } else if (key == kModule) {
            module = readString(reader).toUtf8();
        } else {
            pendingKey = key;
            hasPendingKey = true;
            break;
        }
    }

    std::unique_ptr<Object> object = createRegistered(typeName, module);
    if (!object)
        object = makeDefault();
    object->m_id = id;
    object->m_objectName = name;
    object->m_typeName = typeName;
    object->m_module = module;

    if (hasPendingKey && !object->readKey(pendingKey, reader))
        reader.next();
    while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
        const QString key = readString(reader);
        if (!object->readKey(key, reader))
            reader.next();
    }

    if (reader.lastError() == QCborError::NoError)
        reader.leaveContainer();
    return object;
}

// -----------------------------------------------------------------------------
// Object: live sync
// -----------------------------------------------------------------------------

void Object::attach(QObject *live, Component *owner, AttachMode mode)
{
    if (m_obj)
        detach();
    if (!live)
        return;

    if (mode == AttachMode::PushDescToObject) {
        bindCreated(live, owner, false);
        createOwnedLive(owner);
        pushLiveTree();
        completeLiveTree();
        observeLiveTree();
    } else {
        bindLive(live, owner);
        adoptLiveValues();
        startObserving();
    }
}

void Object::detach()
{
    for (const OwnedSlot &slot : m_owned) {
        for (const std::unique_ptr<Object> &child : slot.objects)
            child->detach();
    }
    // The prototypes are QObject children of the live object and go with it.
    for (TemplateSlot &slot : m_templates) {
        slot.ready = false;
        if (slot.root)
            slot.root->detach();
    }
    m_classBegun = false;
    if (m_agent) {
        m_agent->disconnectAll();
        m_agent->unobserveChildren();
    }
    // By the pointer it was registered with: m_obj is null by now if the live
    // object was destroyed from outside.
    if (m_component && m_liveKey)
        m_component->unregisterLive(m_liveKey, this);
    m_liveKey = nullptr;
    if (m_component)
        m_component->releaseLivePayloads(this);
    m_agent.reset();
    m_obj = nullptr;
    m_component = nullptr;
}

void Object::bindLive(QObject *live, Component *owner)
{
    // A live tree destroyed from outside is never detached, so a rebind
    // still finds the previous registration here.
    if (m_component && m_liveKey)
        m_component->unregisterLive(m_liveKey, this);
    m_liveKey = nullptr;
    m_obj = live;
    m_component = owner;
    const QMetaObject *mo = live->metaObject();
    // Record where the type comes from, so the description is self-describing
    // for export and resolution once it has been live. Importers are composite
    // types without a module of their own, and adopted objects can be of a
    // subclass; only take the module when the registered type is ours.
    if (m_module.isEmpty() && !isImporter()) {
        QByteArray module;
        if (Factory::resolveElementName(mo, &module) == m_typeName)
            m_module = module;
    }
    for (Property &p : m_properties)
        p.m_metaPropIndex = mo->indexOfProperty(p.name().constData());
    m_agent = std::make_unique<SyncAgent>(this, live, owner);
    if (owner) {
        owner->registerLive(live, this);
        m_liveKey = live;
    }
}

void Object::pushProperties()
{
    for (Property &p : m_properties)
        writeProperty(p, false);
    pushExtra();
}

void Object::setObjectName(const QByteArray &name)
{
    m_objectName = name;
    if (m_obj)
        m_obj->setObjectName(QString::fromUtf8(name));
}

void Object::bindCreated(QObject *live, Component *owner, bool created)
{
    bindLive(live, owner);
    if (!m_objectName.isEmpty())
        live->setObjectName(QString::fromUtf8(m_objectName));
    // Objects go through the parser status calls as the QML engine would
    // take them through: a Timeline, a particle system or a Repeater3D only
    // starts working once completed. An object the QML engine instantiated
    // (an imported document's root) has been through them.
    if (!created)
        return;
    if (auto *status = qobject_cast<QQmlParserStatus *>(live)) {
        status->classBegin();
        m_classBegun = true;
    }
}

bool Object::isDeferredLive() const
{
    return m_classBegun && !qobject_cast<QQuick3DObject *>(m_obj.data());
}

void Object::createOwnedLive(Component *owner)
{
    if (!m_obj)
        return;
    for (const OwnedSlot &slot : m_owned) {
        for (const std::unique_ptr<Object> &child : slot.objects) {
            if (child->m_obj)
                continue;
            QObject *live = Factory::create(child->m_typeName, m_obj, child->m_module);
            if (!live) {
                qCWarning(lcSceneDescV2, "Cannot create '%s' in '%s'", child->m_typeName.constData(),
                          m_id.constData());
                continue;
            }
            child->bindCreated(live, owner);
            child->createOwnedLive(owner);
        }
    }
}

void Object::pushLiveTree()
{
    if (m_obj) {
        pushProperties();
        createTemplatesLive();
    }
    for (const OwnedSlot &slot : m_owned) {
        for (const std::unique_ptr<Object> &child : slot.objects)
            child->pushLiveTree();
    }
    for (const OwnedSlot &slot : m_owned)
        rebuildLiveList(slot.listProperty);
}

void Object::completeLiveTree()
{
    for (const OwnedSlot &slot : m_owned) {
        for (const std::unique_ptr<Object> &child : slot.objects)
            child->completeLiveTree();
    }
    if (m_classBegun && m_obj) {
        m_classBegun = false;
        if (auto *status = qobject_cast<QQmlParserStatus *>(m_obj.data()))
            status->componentComplete();
    }
}

void Object::observeLiveTree()
{
    if (m_obj)
        startObserving();
    for (const OwnedSlot &slot : m_owned) {
        for (const std::unique_ptr<Object> &child : slot.objects)
            child->observeLiveTree();
    }
}

void Object::rebuildLiveList(const QByteArray &listProperty)
{
    if (!m_obj)
        return;
    // An object property holds one owned object: an inline object, as an
    // emitter holds "shape: ParticleShape3D { }", whose QObject parent it is.
    const QMetaObject *mo = m_obj->metaObject();
    const int index = mo->indexOfProperty(listProperty.constData());
    if (index >= 0 && (mo->property(index).metaType().flags() & QMetaType::PointerToQObject)) {
        const QMetaProperty mp = mo->property(index);
        const OwnedList &objects = ownedObjects(listProperty);
        if (objects.size() > 1)
            qCWarning(lcSceneDescV2, "'%s' holds %zu objects in '%s', which takes one", m_id.constData(),
                      objects.size(), listProperty.constData());
        QObject *value = objects.empty() ? nullptr : objects.front()->m_obj.data();
        SyncAgent::Guard guard(m_agent.get());
        // A null of the property's own type: a null QObject * does not
        // convert to it.
        if (!mp.write(m_obj, value ? QVariant::fromValue(value) : QVariant(mp.metaType())))
            qCWarning(lcSceneDescV2, "Cannot set '%s' of '%s' to the object it holds", listProperty.constData(),
                      m_id.constData());
        return;
    }
    QQmlListReference ref(m_obj, listProperty.constData());
    if (!ref.isValid() || !ref.canAppend()) {
        qCWarning(lcSceneDescV2, "'%s' has no list property '%s' to hold owned objects", m_id.constData(),
                  listProperty.constData());
        return;
    }
    const OwnedList &objects = ownedObjects(listProperty);
    // Appending can change properties of the appended objects (a
    // TimelineAnimation's target becomes the timeline); that is structure,
    // not an edit, so none of it is mirrored back.
    std::vector<std::unique_ptr<SyncAgent::Guard>> guards;
    guards.push_back(std::make_unique<SyncAgent::Guard>(m_agent.get()));
    for (const std::unique_ptr<Object> &child : objects)
        guards.push_back(std::make_unique<SyncAgent::Guard>(child->m_agent.get()));
    if (ref.canClear())
        ref.clear();
    else if (ref.count() > 0)
        qCWarning(lcSceneDescV2, "Cannot clear list property '%s' of '%s'", listProperty.constData(), m_id.constData());
    for (const std::unique_ptr<Object> &child : objects) {
        if (child->m_obj)
            ref.append(child->m_obj);
    }
}

// The value of a declared property that is a dynamic property of the live
// object, where nothing tells the type to convert to.
QVariant Object::declaredValue(const Property &p) const
{
    const QVariant &v = p.value();
    const auto liveObject = [this](const QByteArray &id) -> QObject * {
        const Object *o = m_component ? m_component->objectById(id) : nullptr;
        return o ? o->liveObject() : nullptr;
    };
    if (p.flags().testFlag(Property::IsObjectRef))
        return QVariant::fromValue(liveObject(v.toByteArray()));
    if (p.flags().testFlag(Property::IsObjectRefList)) {
        QList<QObject *> objects;
        for (const QByteArray &id : v.value<QByteArrayList>()) {
            if (QObject *o = liveObject(id))
                objects.append(o);
        }
        return QVariant::fromValue(objects);
    }
    if (m_component && v.metaType().id() == QMetaType::QUrl && Component::isPayloadUrl(v.toUrl()))
        return m_component->livePayloadUrl(Component::payloadName(v.toUrl()));
    return v;
}

QVariant Object::coerce(const Property &p, const QMetaProperty &mp) const
{
    const QVariant &v = p.value();
    if (p.flags().testFlag(Property::IsObjectRef)) {
        QObject *target = nullptr;
        if (m_component) {
            if (Object *o = m_component->objectById(v.toByteArray()))
                target = o->liveObject();
        }
        QVariant out = QVariant::fromValue(target);
        if (!target && (mp.metaType().flags() & QMetaType::PointerToQObject))
            out.convert(mp.metaType());
        return out;
    }
    if (m_component && v.metaType().id() == QMetaType::QUrl && Component::isPayloadUrl(v.toUrl()))
        return m_component->livePayloadUrl(Component::payloadName(v.toUrl()));
    return v;
}

void Object::writeProperty(Property &p, bool refreshAliases, bool ignoreSyncGuard)
{
    if (!m_obj)
        return;
    if (m_component && m_component->syncMode(this, p.name()) == SyncMode::DescriptionOnly)
        return; // kept in the description only; stays dirty
    SyncAgent *agent = m_agent.get();
    if (!ignoreSyncGuard && agent && agent->inSync())
        return; // change originated from the live object; do not echo it back
    SyncAgent::Guard guard(agent);

    int idx = p.m_metaPropIndex;
    if (idx < 0) {
        idx = m_obj->metaObject()->indexOfProperty(p.name().constData());
        p.m_metaPropIndex = idx;
    }
    if (idx < 0 && p.flags().testFlag(Property::IsDeclared)) {
        m_obj->setProperty(p.name().constData(), declaredValue(p));
        if (m_component)
            m_component->holdLivePayload(this, p);
        p.clearDirty();
        return;
    }
    if (idx < 0) {
        qCWarning(lcSceneDescV2, "No property '%s' on %s", p.name().constData(),
                  m_obj->metaObject()->className());
        return;
    }
    const QMetaProperty mp = m_obj->metaObject()->property(idx);

    if (p.flags().testFlag(Property::IsObjectRefList)) {
        const QByteArrayList ids = p.value().value<QByteArrayList>();
        QList<QObject *> objects;
        for (const QByteArray &id : ids) {
            Object *o = m_component ? m_component->objectById(id) : nullptr;
            if (o && o->liveObject())
                objects.append(o->liveObject());
        }
        QQmlListReference ref(m_obj, p.name().constData());
        if (ref.isValid() && ref.canClear() && ref.canAppend()) {
            ref.clear();
            for (QObject *object : std::as_const(objects))
                ref.append(object);
        } else if (holdsObjectSequence(mp)) {
            QVariant typed(mp.metaType());
            QMetaSequence::Iterable list = typed.view<QMetaSequence::Iterable>();
            const QMetaType element = list.metaContainer().valueMetaType();
            for (QObject *object : std::as_const(objects)) {
                QVariant entry = QVariant::fromValue(object);
                if (entry.convert(element))
                    list.append(entry);
            }
            mp.write(m_obj, typed);
        }
        p.clearDirty();
        templateChanged();
        return;
    }

    if (!mp.write(m_obj, coerce(p, mp))) {
        qCWarning(lcSceneDescV2, "Failed to set '%s' on %s", p.name().constData(),
                  m_obj->metaObject()->className());
    }
    if (m_component)
        m_component->holdLivePayload(this, p);
    p.clearDirty();
    if (refreshAliases)
        refreshStoredAliases(p);
    templateChanged();
}

// Whether v holds a number-like value, so two variants of different numeric
// types (a float read from the object, a double stored) still compare.
static bool numberLike(const QVariant &v)
{
    const QMetaType type = v.metaType();
    if (type.flags() & QMetaType::IsEnumeration)
        return true;
    switch (type.id()) {
    case QMetaType::Bool:
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Double:
    case QMetaType::Float:
    case QMetaType::Long:
    case QMetaType::ULong:
    case QMetaType::Short:
    case QMetaType::UShort:
    case QMetaType::Char:
    case QMetaType::UChar:
        return true;
    default:
        return false;
    }
}

// Properties such as x and position share state, and writing one changes
// the other while its notification is dropped as an echo. Reread the other
// stored properties, so a stale alias does not override the value just
// written on the next push or in the saved document.
void Object::refreshStoredAliases(const Property &written)
{
    if (!m_obj)
        return;
    const QMetaObject *mo = m_obj->metaObject();
    for (Property &q : m_properties) {
        if (&q == &written
            || q.flags().testAnyFlags(Property::IsObjectRef | Property::IsObjectRefList | Property::IsUrl)) {
            continue;
        }
        // The live value is not the description's.
        if (m_component && m_component->syncMode(this, q.name()) != SyncMode::Full)
            continue;
        if (q.m_metaPropIndex < 0)
            q.m_metaPropIndex = mo->indexOfProperty(q.name().constData());
        if (q.m_metaPropIndex < 0)
            continue;
        const QMetaProperty mq = mo->property(q.m_metaPropIndex);
        if (!mq.isReadable() || (mq.metaType().flags() & QMetaType::PointerToQObject)
            || QByteArray(mq.typeName()).startsWith("QQmlListProperty")) {
            continue;
        }
        const QVariant live = mq.read(m_obj);
        // Do not risk replacing the value with another representation.
        if (live.metaType() != q.value().metaType() && !(numberLike(live) && numberLike(q.value())))
            continue;
        if (live == q.value())
            continue;
        q.setValue(live);
        q.clearDirty();
    }
}

void Object::adoptLiveValues()
{
    if (!m_obj)
        return;
    const QMetaObject *mo = m_obj->metaObject();
    for (int i = 0; i < mo->propertyCount(); ++i) {
        const QMetaProperty mp = mo->property(i);
        if (isUserFacingProperty(mp) && mp.hasNotifySignal())
            pullProperty(mp, false);
    }
}

void Object::pullProperty(const QMetaProperty &mp, bool notify)
{
    if (!m_obj)
        return;
    // List properties have no generic QVariant representation; skip them.
    if (QByteArray(mp.typeName()).startsWith("QQmlListProperty"))
        return;

    const QByteArray name = mp.name();
    // A property holding an owned object is the owned object, not a value.
    if (!ownedObjects(name).empty())
        return;
    if (m_component && m_component->syncMode(this, name) != SyncMode::Full)
        return; // the live value is not the description's
    const QVariant v = mp.read(m_obj);
    Property *p = property(name);
    const QVariant oldValue = p ? p->value() : QVariant();

    if (holdsObjectSequence(mp)) {
        QByteArrayList ids;
        for (const QVariant &entry : v.value<QVariantList>()) {
            Object *o = m_component ? m_component->objectByLive(entry.value<QObject *>()) : nullptr;
            if (o)
                ids.append(o->id());
        }
        if (!p) {
            m_properties.emplace_back(name, QVariant::fromValue(ids), Property::IsObjectRefList);
            p = &m_properties.back();
        } else {
            p->m_value = QVariant::fromValue(ids);
            p->m_flags = p->flags() | Property::IsObjectRefList;
        }
    } else if (mp.metaType().flags() & QMetaType::PointerToQObject) {
        QObject *target = v.value<QObject *>();
        QByteArray id;
        if (target && m_component) {
            if (Object *o = m_component->objectByLive(target))
                id = o->id();
        }
        const Property::Flags flags = (p ? p->flags() : Property::NoFlag) | Property::IsObjectRef;
        if (!p) {
            m_properties.emplace_back(name, QVariant(id), flags);
            p = &m_properties.back();
        } else {
            p->m_value = QVariant(id);
            p->m_flags = flags;
        }
    } else {
        // A payload's live URL stands for the payload in the description.
        QVariant stored = v;
        if (m_component && v.metaType().id() == QMetaType::QUrl) {
            const QUrl payload = m_component->payloadUrlForLive(v.toUrl());
            if (!payload.isEmpty())
                stored = payload;
        }
        if (!p) {
            m_properties.emplace_back(name, stored);
            p = &m_properties.back();
        } else {
            p->m_value = stored;
        }
    }
    p->m_dirty = 0;

    if (notify && m_component)
        m_component->notifyPropertyChanged(this, name, oldValue);
}

void Object::handleLivePropertyChanged(int metaPropIndex)
{
    if (!m_obj)
        return;
    const QMetaProperty mp = m_obj->metaObject()->property(metaPropIndex);
    pullProperty(mp, true);
    if (m_component && mp.metaType().id() == QMetaType::QUrl)
        m_component->holdLiveUrl(this, mp.name(), mp.read(m_obj).toUrl());
    templateChanged();
}

void Object::startObserving()
{
    if (!m_agent || (m_component && !m_component->isObservingLive()))
        return;
    m_agent->connectNotifySignals();
    // An importer's live children belong to its document.
    if (m_kind == Kind::Node && qobject_cast<QQuick3DObject *>(m_obj.data()))
        m_agent->observeChildren();
}

// -----------------------------------------------------------------------------
// Node
// -----------------------------------------------------------------------------

Node::Node(const QByteArray &typeName, Kind kind) : Object(typeName, kind) {}

Node *Node::addChild(std::unique_ptr<Node> child)
{
    return insertChild(m_children.size(), std::move(child));
}

size_t Node::indexOfChild(const Node *child) const
{
    for (size_t i = 0; i < m_children.size(); ++i) {
        if (m_children[i].get() == child)
            return i;
    }
    return m_children.size();
}

std::unique_ptr<Node> Node::clone() const
{
    auto copy = std::make_unique<Node>(m_typeName, m_kind);
    copyInto(*copy);
    copy->m_imports2D = m_imports2D;
    copy->m_importOptions = m_importOptions;
    for (const std::unique_ptr<Node> &child : m_children) {
        std::unique_ptr<Node> childCopy = child->clone();
        childCopy->m_parent = copy.get();
        copy->m_children.push_back(std::move(childCopy));
    }
    return copy;
}

Node *Node::insertChild(size_t index, std::unique_ptr<Node> child)
{
    Node *raw = child.get();
    raw->m_parent = this;
    index = std::min(index, m_children.size());
    m_children.insert(m_children.begin() + std::ptrdiff_t(index), std::move(child));
    if (Component *document = indexOwner())
        document->indexObject(raw);

    if (m_obj) {
        // Reflect the addition into the live tree. Guard so the resulting
        // itemChildAdded() does not echo back as a duplicate.
        SyncAgent::Guard guard(m_agent.get());
        auto *parentItem = qobject_cast<QQuick3DObject *>(m_obj.data());
        if (raw->m_obj) {
            // The child already has a live object (a move/reparent).
            raw->m_obj->setParent(parentItem);
            if (auto *q3d = qobject_cast<QQuick3DObject *>(raw->m_obj.data()))
                q3d->setParentItem(parentItem);
        } else {
            Component *component = m_component;
            raw->createAndBindSubtree(parentItem, component);
            raw->pushAndObserveSubtree();
            // References to the subtree (from anywhere in the document) point
            // at the new instances.
            if (component)
                component->repushReferencesTo(collectIds(raw));
        }
    }
    return raw;
}

// Detaches object (recursively for nodes and owned objects) and destroys its
// live object. References to the destroyed objects are written again, which
// now resolves them to null, so nothing live keeps a pointer that is about to
// dangle (a keyframe group's target, a camera, ...).
static void destroyLive(Object *object)
{
    QObject *live = object->liveObject();
    Component *component = object->component();
    const QSet<QByteArray> ids = component ? collectIds(object) : QSet<QByteArray>();
#ifdef QT_QUICK3D_ENABLE_RT_ANIMATIONS
    // An enabled timeline hands its targets their original values back.
    if (auto *timeline = qobject_cast<QQuickTimeline *>(live))
        timeline->setEnabled(false);
#endif
    object->detach(); // recursive for nodes and owned objects; nulls the live pointers
    if (live) {
        if (auto *q3d = qobject_cast<QQuick3DObject *>(live)) {
            q3d->setParentItem(nullptr);
            q3d->deleteLater();
        } else {
            live->deleteLater();
        }
    }
    if (component && !ids.isEmpty())
        component->repushReferencesTo(ids);
}

std::unique_ptr<Node> Node::removeChild(Node *child)
{
    for (auto it = m_children.begin(); it != m_children.end(); ++it) {
        if (it->get() != child)
            continue;
        if (m_obj && child->m_obj) {
            SyncAgent::Guard guard(m_agent.get());
            destroyLive(child);
        }
        std::unique_ptr<Node> owned = std::move(*it);
        m_children.erase(it);
        owned->m_parent = nullptr;
        // The caller may drop it, so no id may lead to it any more.
        if (Component *document = indexOwner())
            document->unindexObject(owned.get());
        return owned;
    }
    return nullptr;
}

std::unique_ptr<Node> Node::takeChild(Node *child)
{
    for (auto it = m_children.begin(); it != m_children.end(); ++it) {
        if (it->get() == child) {
            std::unique_ptr<Node> owned = std::move(*it);
            m_children.erase(it);
            owned->m_parent = nullptr;
            // Inserting it again indexes it again.
            if (Component *document = indexOwner())
                document->unindexObject(owned.get());
            return owned;
        }
    }
    return nullptr;
}

void Node::detach()
{
    for (const std::unique_ptr<Node> &c : m_children)
        c->detach();
    Object::detach();
}

bool isAssetSource(const QUrl &source)
{
    const QString path = source.path();
    return !path.isEmpty() && !path.endsWith(QLatin1StringView(".qml"), Qt::CaseInsensitive);
}

namespace {
// Owns the description an asset import was built from, as a child of the
// live root, so that it (and the mesh data it registered) lives exactly as
// long as the live objects built from it.
class ImportedComponentHolder : public QObject
{
public:
    std::unique_ptr<Component> component;
};
}

const Component *Node::importedComponent() const
{
    const auto *holder = static_cast<const ImportedComponentHolder *>(m_importedHolder.data());
    return holder ? holder->component.get() : nullptr;
}

QObject *Node::createImportedAsset(QQuick3DObject *parentItem, Component *owner)
{
    // An asset carried as payloads is imported from a copy of its folder.
    QString file;
    if (Component::isPayloadUrl(m_importSource)) {
        if (owner)
            file = owner->livePayloadFolderUrl(Component::payloadName(m_importSource)).toLocalFile();
    } else {
        file = QQmlFile::urlToLocalFileOrQrc(m_importSource);
    }
    QJsonObject options = assetImportOptions(file, m_importOptions);
    // The textures refer to the asset's image files rather than copying
    // them, unless the asset is itself a temporary copy.
    if (!Component::isPayloadUrl(m_importSource))
        options = setReferencesImageFiles(options, true);
    QSSGAssetImportManager importManager;
    auto imported = std::make_unique<Component>();
    QString error;
    if (file.isEmpty())
        error = QStringLiteral("not a local file");
    else if (importManager.importFile(QUrl::fromLocalFile(file), *imported, options, &error)
             != QSSGAssetImportManager::ImportState::Success && error.isEmpty())
        error = QStringLiteral("the import failed");
    // The copy has served its purpose: the imported description carries the
    // asset's images and mesh data itself. Every instantiation writes one.
    if (Component::isPayloadUrl(m_importSource) && owner && !file.isEmpty())
        owner->releaseLivePayloadFolder(QUrl::fromLocalFile(file));
    if (!error.isEmpty()) {
        qCWarning(lcSceneDescV2, "Cannot import '%s' for '%s': %s", qPrintable(m_importSource.toString()),
                  m_id.constData(), qPrintable(error));
        return nullptr;
    }

    // The description stays as imported, however the live objects change
    // (when its timelines play, say).
    imported->setObservingLive(false);
    auto *root = qobject_cast<QQuick3DObject *>(imported->createLiveTree(parentItem));
    if (!root) {
        qCWarning(lcSceneDescV2, "Cannot import '%s' for '%s': the asset has no scene",
                  qPrintable(m_importSource.toString()), m_id.constData());
        return nullptr;
    }
    // The resources were created under parentItem; they belong to the asset.
    for (Resource *resource : imported->resources()) {
        if (QObject *live = resource->liveObject())
            live->setParent(root);
    }
    auto *holder = new ImportedComponentHolder;
    holder->component = std::move(imported);
    holder->setParent(root);
    m_importedHolder = holder;
    m_imports2D = false;
    return root;
}

QObject *Node::createImportedLive(QQuick3DObject *parentItem, Component *owner)
{
    if (isAssetSource(m_importSource))
        return createImportedAsset(parentItem, owner);
    QObject *o = createImported(parentItem);
    if (!o)
        return nullptr;
    if (qobject_cast<QQuick3DObject *>(o)) {
        m_imports2D = false;
        return o;
    }
    auto *item = qobject_cast<QQuickItem *>(o);
    if (!item) {
        // Nothing to put in the scene (a QtObject or a Timeline, say).
        qCWarning(lcSceneDescV2, "Cannot import '%s' for '%s': its root %s is neither a QtQuick3D object nor an Item",
                  qPrintable(m_importSource.toString()), m_id.constData(), o->metaObject()->className());
        delete o;
        return nullptr;
    }
    // A 2D document: the node's live object is a plain Node and the item goes
    // into its data list, which is what "Node { Item { } }" does in QML;
    // QtQuick3D wraps it for rendering in the node's XY plane.
    QObject *wrapper = Factory::create(QByteArrayLiteral("Node"), parentItem, QByteArrayLiteral("QtQuick3D"));
    auto *wrapperNode = qobject_cast<QQuick3DObject *>(wrapper);
    if (!wrapperNode) {
        qCWarning(lcSceneDescV2, "Cannot import 2D document '%s' for '%s': QtQuick3D Node is not available",
                  qPrintable(m_importSource.toString()), m_id.constData());
        delete wrapper;
        delete item;
        return nullptr;
    }
    // QtQuick3D takes ownership of the item along with the wrapper.
    QQmlListProperty<QObject> data = QQuick3DObjectPrivate::get(wrapperNode)->data();
    data.append(&data, item);
    m_imports2D = true;
    return wrapperNode;
}

bool Node::reloadImport()
{
    if (m_kind != Kind::Importer) {
        qCWarning(lcSceneDescV2, "Cannot reload '%s': not an importer", m_id.constData());
        return false;
    }
    // The live scene parent: the current object's, or the parent node's when
    // a previous reload failed and left this node without a live object.
    QQuick3DObject *parentItem = nullptr;
    if (auto *live = qobject_cast<QQuick3DObject *>(m_obj.data()))
        parentItem = live->parentItem();
    else if (m_parent)
        parentItem = qobject_cast<QQuick3DObject *>(m_parent->m_obj.data());
    if (!parentItem) {
        qCWarning(lcSceneDescV2, "Cannot reload '%s': no live scene parent", m_id.constData());
        return false;
    }
    Component *owner = m_component ? m_component : (m_parent ? m_parent->m_component : nullptr);

    // The parent's agent would otherwise mirror the swap as child changes.
    SyncAgent::Guard guard(m_parent ? m_parent->m_agent.get() : nullptr);

    // The old compiled unit stays in the engine's cache: clearComponentCache()
    // invalidates the host application's components too, and
    // trimComponentCache() frees units JavaScript modules still point to; both
    // crash the host later.
    for (const std::unique_ptr<Node> &child : m_children)
        destroyLive(child.get());
    if (QObject *old = m_obj.data()) {
        Object::detach(); // this node only; the children are detached above
        if (auto *q3d = qobject_cast<QQuick3DObject *>(old))
            q3d->setParentItem(nullptr);
        old->deleteLater();
    }
    ++m_reloadCount;

    QObject *newLive = createImportedLive(parentItem, owner);
    if (!newLive) {
        // createImported() logged the failure. References are null until a
        // reload works.
        if (owner)
            owner->repushReferencesTo(collectIds(this));
        return false;
    }
    auto *newParent = qobject_cast<QQuick3DObject *>(newLive);
    newParent->setParentItem(parentItem);
    bindCreated(newLive, owner, false);
    if (owner)
        owner->notifyImportInstantiated(this, newLive);
    createOwnedLive(owner);
    pushLiveTree();
    completeLiveTree();
    observeLiveTree();
    for (const std::unique_ptr<Node> &child : m_children) {
        child->createAndBindSubtree(newParent, owner);
        child->pushAndObserveSubtree();
    }
    if (owner)
        owner->repushReferencesTo(collectIds(this));
    return true;
}

void Node::createAndBindSubtree(QQuick3DObject *parentItem, Component *owner)
{
    QObject *o = m_kind == Kind::Importer ? createImportedLive(parentItem, owner)
                                          : Factory::create(typeName(), parentItem, module());
    if (!o)
        return;
    if (auto *q3d = qobject_cast<QQuick3DObject *>(o))
        q3d->setParentItem(parentItem);
    bindCreated(o, owner, m_kind != Kind::Importer);
    if (m_kind == Kind::Importer && owner)
        owner->notifyImportInstantiated(this, o);
    createOwnedLive(owner);
    auto *childParent = qobject_cast<QQuick3DObject *>(o);
    if (!childParent) {
        // Nothing would parent or own the children's live objects.
        if (!m_children.empty())
            qCWarning(lcSceneDescV2, "Not creating the children of '%s': '%s' is not a Quick 3D object",
                      m_id.constData(), typeName().constData());
        return;
    }
    for (const std::unique_ptr<Node> &c : m_children)
        c->createAndBindSubtree(childParent, owner);
}

QObject *Object::createImported(QObject *engineSource) const
{
    // Objects Factory created have no engine; use the nearest ancestor's.
    QQmlContext *context = nullptr;
    QQmlEngine *engine = findEngine(engineSource, &context);
    if (!engine) {
        qCWarning(lcSceneDescV2, "Cannot import '%s' for '%s': the live parent has no QML engine",
                  qPrintable(m_importSource.toString()), m_id.constData());
        return nullptr;
    }
    if (m_importSource.isEmpty()) {
        qCWarning(lcSceneDescV2, "Importer '%s' has no source", m_id.constData());
        return nullptr;
    }

    // The engine caches compiled documents by URL and cannot safely drop them
    // (see Node::reloadImport()), so a reload adds a query the file loader
    // ignores.
    QUrl loadUrl = m_importSource;
    if (m_reloadCount > 0)
        loadUrl.setQuery(QStringLiteral("scenedescv2reload=%1").arg(m_reloadCount));
    // A local file is read here rather than by the type loader, whose cached
    // directory listing does not know about a file written after it (the
    // file is then reported as a case mismatch).
    QQmlComponent component(engine);
    QFile file(m_importSource.isLocalFile() ? m_importSource.toLocalFile() : QString());
    if (file.open(QIODevice::ReadOnly))
        component.setData(file.readAll(), loadUrl);
    else
        component.loadUrl(loadUrl, QQmlComponent::PreferSynchronous);
    if (!component.isReady()) {
        qCWarning(lcSceneDescV2, "Cannot import '%s' for '%s': %s", qPrintable(m_importSource.toString()),
                  m_id.constData(), qPrintable(component.errorString()));
        return nullptr;
    }

    QObject *o = component.create(context ? context : engine->rootContext());
    if (!o) {
        qCWarning(lcSceneDescV2, "Cannot import '%s' for '%s': %s", qPrintable(m_importSource.toString()),
                  m_id.constData(), qPrintable(component.errorString()));
        return nullptr;
    }
    o->setParent(engineSource);
    return o;
}

void Object::writeImporterKeys(QCborStreamWriter &writer) const
{
    writer.append(kKind);
    writer.append(kKindImporter);
    writer.append(kSource);
    writer.append(urlToDocument(m_importSource));
}

bool Object::readImporterKey(const QString &key, QCborStreamReader &reader, Kind importerKind)
{
    if (key == kKind) {
        if (readString(reader) == kKindImporter)
            m_kind = importerKind;
        return true;
    }
    if (key == kSource) {
        m_importSource = urlFromDocument(readString(reader));
        return true;
    }
    return false;
}

void Node::pushAndObserveSubtree()
{
    if (m_obj) {
        pushLiveTree();
        completeLiveTree();
        observeLiveTree();
    }
    for (const std::unique_ptr<Node> &c : m_children)
        c->pushAndObserveSubtree();
}

void Node::handleLiveChildAdded(QQuick3DObject *child)
{
    if (!child || !m_component)
        return;
    if (m_component->objectByLive(child))
        return; // already tracked (our own creation, or a move)
    // Only what QML or JavaScript created; a node an object makes for its
    // own use from C++ (a particle system's update node) is its business.
    if (!qmlContext(child))
        return;

    QByteArray module;
    const QByteArray elem = Factory::resolveElementName(child->metaObject(), &module);
    if (elem.isEmpty())
        return; // unknown/abstract type; do not mirror

    auto node = std::make_unique<Node>(elem);
    node->setModule(module);
    Node *raw = node.get();
    raw->m_parent = this;
    m_children.push_back(std::move(node));
    // Indexed before attaching, so what it adopts, and its own children
    // below, land in the same index.
    if (m_document)
        m_document->indexObject(raw);

    raw->attach(child, m_component, AttachMode::AdoptObjectValues);

    // Pick up any children the discovered object already has.
    const auto grandchildren = child->childItems();
    for (QQuick3DObject *gc : grandchildren)
        raw->handleLiveChildAdded(gc);
}

void Node::handleLiveChildRemoved(QQuick3DObject *child)
{
    if (!child || !m_component)
        return;
    Object *o = m_component->objectByLive(child);
    if (!o)
        return;
    for (auto it = m_children.begin(); it != m_children.end(); ++it) {
        if (it->get() == o) {
            (*it)->detach();
            m_component->unindexObject(it->get());
            m_children.erase(it);
            return;
        }
    }
    // Not one of our children (e.g. already moved): ignore.
}

void Node::writeExtra(QCborStreamWriter &writer) const
{
    if (m_kind == Kind::Importer) {
        writeImporterKeys(writer);
        if (m_imports2D) {
            writer.append(kImports2D);
            writer.append(true);
        }
        if (!m_importOptions.isEmpty()) {
            writer.append(kImportOptions);
            QCborMap::fromVariantMap(m_importOptions).toCborValue().toCbor(writer);
        }
    }
    if (m_children.empty())
        return;
    writer.append(kChildren);
    writer.startArray(quint64(m_children.size()));
    for (const std::unique_ptr<Node> &child : m_children)
        child->write(writer);
    writer.endArray();
}

bool Node::readExtra(const QString &key, QCborStreamReader &reader)
{
    if (readImporterKey(key, reader, Kind::Importer))
        return true;
    if (key == kImports2D) {
        m_imports2D = reader.isBool() && reader.toBool();
        reader.next();
        return true;
    }
    if (key == kImportOptions) {
        m_importOptions = QCborValue::fromCbor(reader).toMap().toVariantMap();
        return true;
    }
    if (key != kChildren)
        return false;

    if (reader.isArray()) {
        reader.enterContainer();
        while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
            auto child = std::make_unique<Node>(QByteArray{});
            child->read(reader);
            addChild(std::move(child));
        }
        if (reader.lastError() == QCborError::NoError)
            reader.leaveContainer();
    } else {
        reader.next();
    }
    return true;
}

// -----------------------------------------------------------------------------
// Importer
// -----------------------------------------------------------------------------

Importer::Importer(const QUrl &source, const QByteArray &typeName) : Node(typeName, Kind::Importer)
{
    setImportSource(source);
}

// -----------------------------------------------------------------------------
// Resource
// -----------------------------------------------------------------------------

ResourceImporter::ResourceImporter(const QUrl &source, const QByteArray &typeName)
    : Resource(typeName, Kind::ResourceImporter)
{
    setImportSource(source);
}

void Resource::writeExtra(QCborStreamWriter &writer) const
{
    if (m_kind == Kind::ResourceImporter)
        writeImporterKeys(writer);
}

bool Resource::readExtra(const QString &key, QCborStreamReader &reader)
{
    return readImporterKey(key, reader, Kind::ResourceImporter);
}

bool Resource::reloadImport()
{
    if (m_kind != Kind::ResourceImporter) {
        qCWarning(lcSceneDescV2, "Cannot reload '%s': not an importer", m_id.constData());
        return false;
    }
    // m_component is null while detached (a previous reload failed), so go by
    // the Component that stores this resource.
    Component *owner = m_component ? m_component : m_owner;
    QQuick3DObject *sceneParent = owner ? owner->liveSceneParent() : nullptr;
    if (!sceneParent) {
        qCWarning(lcSceneDescV2, "Cannot reload '%s': no live scene parent", m_id.constData());
        return false;
    }

    // The previous instance goes first; references to this resource are
    // written again below, so nothing keeps pointing at it. Its compiled unit
    // stays in the engine's cache, see Node::reloadImport().
    if (QObject *old = m_obj.data()) {
        detach();
        if (auto *q3d = qobject_cast<QQuick3DObject *>(old))
            q3d->setParentItem(nullptr);
        old->deleteLater();
    }
    ++m_reloadCount;

    QObject *live = createImported(sceneParent);
    if (!live) {
        // createImported() logged the failure. References are null until a
        // reload works.
        owner->repushReferencesTo(collectIds(this));
        return false;
    }
    bindCreated(live, owner, false);
    owner->notifyImportInstantiated(this, live);
    createOwnedLive(owner);
    pushLiveTree();
    completeLiveTree();
    observeLiveTree();
    owner->repushReferencesTo(collectIds(this));
    return true;
}

// -----------------------------------------------------------------------------
// Component
// -----------------------------------------------------------------------------

// Live forms of the payloads, created on first use by a live tree. Meshes
// are registered with the buffer manager under an asset id of their own, so
// replacing one never hands out a URL the buffer manager has cached; other
// payloads become files, each version in its own directory for the same
// reason.
struct Component::LivePayloads
{
    ~LivePayloads()
    {
        for (const QString &assetId : std::as_const(meshAssets))
            QSSGBufferManager::unregisterMeshData(assetId);
    }

    QUrl urlFor(const QString &name, const QByteArray &data)
    {
        if (const auto it = urls.constFind(name); it != urls.cend())
            return it.value();
        const QUrl url = name.endsWith(QLatin1StringView(".mesh")) ? registerMesh(name, data)
                                                                   : writeFile(name, data, ++fileVersion);
        if (url.isValid()) {
            urls.insert(name, url);
            names.insert(url, name);
        }
        return url;
    }

    // No longer handed out, and released once no live property holds it.
    void forget(const QString &name)
    {
        const QUrl url = urls.take(name);
        if (url.isEmpty())
            return;
        names.remove(url);
        retired.insert(url);
        releaseIfUnheld(url);
    }

    void hold(const Object *object, const QByteArray &property, const QUrl &url)
    {
        const auto objectIt = heldBy.find(object);
        const QUrl previous = objectIt != heldBy.end() ? objectIt->value(property) : QUrl();
        if (previous == url)
            return;
        if (!url.isEmpty()) {
            heldBy[object].insert(property, url);
            ++holders[url];
        } else {
            objectIt->remove(property);
            if (objectIt->isEmpty())
                heldBy.erase(objectIt);
        }
        if (!previous.isEmpty())
            unhold(previous);
    }

    void releaseHeldBy(const Object *object)
    {
        const QHash<QByteArray, QUrl> held = heldBy.take(object);
        for (const QUrl &url : held)
            unhold(url);
    }

    void unhold(const QUrl &url)
    {
        if (--holders[url] > 0)
            return;
        holders.remove(url);
        releaseIfUnheld(url);
    }

    void releaseIfUnheld(const QUrl &url)
    {
        if (!retired.contains(url) || holders.value(url) > 0)
            return;
        retired.remove(url);
        release(url);
    }

    void release(const QUrl &url)
    {
        if (const auto it = meshAssets.constFind(url); it != meshAssets.cend()) {
            QSSGBufferManager::unregisterMeshData(it.value());
            meshAssets.erase(it);
            return;
        }
        if (!dir || !url.isLocalFile())
            return;
        const QString path = url.toLocalFile();
        if (!path.startsWith(dir->path() + u'/'))
            return;
        QFile file(path);
        if (!file.remove()) {
            // On Windows, while anything still has the file open.
            qCWarning(lcSceneDescV2, "Cannot remove payload file '%s': %s", qPrintable(path),
                      qPrintable(file.errorString()));
        }
        QDir parent = QFileInfo(path).absoluteDir();
        while (parent.absolutePath() != QDir(dir->path()).absolutePath() && parent.isEmpty()) {
            const QString name = parent.dirName();
            if (!parent.cdUp() || !parent.rmdir(name))
                break;
        }
    }

    QUrl registerMesh(const QString &name, const QByteArray &data)
    {
        QBuffer buffer;
        buffer.setData(data);
        buffer.open(QIODevice::ReadOnly);
        const QSSGMesh::Mesh mesh = QSSGMesh::Mesh::loadMesh(&buffer);
        if (!mesh.isValid()) {
            qCWarning(lcSceneDescV2, "Payload '%s' is not valid mesh data", qPrintable(name));
            return QUrl();
        }
        static QBasicAtomicInteger<quint64> nextAsset = Q_BASIC_ATOMIC_INITIALIZER(0);
        const QString assetId = QStringLiteral("qssgscenedescv2_%1").arg(nextAsset.fetchAndAddRelaxed(1));
        QSSGBufferManager::registerMeshData(assetId, { mesh });
        const QUrl url(QSSGBufferManager::runtimeMeshSourceName(assetId, 0));
        meshAssets.insert(url, assetId);
        return url;
    }

    // Each version is a directory of its own, so a payload written again
    // gets a new URL (and nothing reads a stale file from a cache).
    QUrl writeFile(const QString &name, const QByteArray &data, int version)
    {
        if (!dir) {
            dir = std::make_unique<QTemporaryDir>();
            if (!dir->isValid()) {
                qCWarning(lcSceneDescV2, "Cannot create a directory for payloads: %s",
                          qPrintable(dir->errorString()));
                dir.reset();
                return QUrl();
            }
        }
        const QString path = QDir(dir->path()).filePath(QString::number(version) + u'/' + name);
        QFile file(path);
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !file.open(QIODevice::WriteOnly)
            || file.write(data) != data.size()) {
            qCWarning(lcSceneDescV2, "Cannot write payload '%s' to '%s': %s", qPrintable(name),
                      qPrintable(path), qPrintable(file.errorString()));
            return QUrl();
        }
        return QUrl::fromLocalFile(path);
    }

    QUrl writeFolder(const QString &name, const QHash<QString, QByteArray> &payloads)
    {
        const int version = ++fileVersion;
        QUrl url;
        for (auto it = payloads.cbegin(); it != payloads.cend(); ++it) {
            const QUrl written = writeFile(it.key(), it.value(), version);
            if (!written.isValid())
                return QUrl();
            if (it.key() == name)
                url = written;
        }
        return url;
    }

    // Removes the version directory a file of writeFolder() is in.
    void removeFolder(const QUrl &url)
    {
        if (!dir || !url.isLocalFile())
            return;
        const QString root = QDir(dir->path()).absolutePath() + u'/';
        const QString path = QFileInfo(url.toLocalFile()).absoluteFilePath();
        if (!path.startsWith(root))
            return;
        const QString version = path.mid(root.size()).section(u'/', 0, 0);
        if (!version.isEmpty() && !QDir(root + version).removeRecursively())
            qCWarning(lcSceneDescV2, "Cannot remove payload folder '%s'", qPrintable(root + version));
    }

    QHash<QString, QUrl> urls;
    QHash<QUrl, QString> names;
    // The live URL each live property holds, how many hold each, and the
    // versions replaced since that wait for their last holder.
    QHash<const Object *, QHash<QByteArray, QUrl>> heldBy;
    QHash<QUrl, int> holders;
    QSet<QUrl> retired;
    QHash<QUrl, QString> meshAssets;
    std::unique_ptr<QTemporaryDir> dir;
    int fileVersion = 0;
};

Component::Component() = default;

Component::~Component()
{
    for (const QPointer<TemplateComponent> &component : std::as_const(m_templateComponents)) {
        if (component)
            component->invalidate();
    }
    // Detach while the reverse index is still valid for the destructors.
    for (Node *root : m_roots)
        root->detach();
    for (Resource *resource : m_resources)
        resource->detach();
    for (Object *custom : m_customObjects)
        custom->detach();
}

Node *Component::addRoot(std::unique_ptr<Node> node)
{
    Node *raw = node.get();
    m_rootStorage.push_back(std::move(node));
    m_roots.push_back(raw);
    indexObject(raw);
    return raw;
}

Resource *Component::addResource(std::unique_ptr<Resource> resource)
{
    Resource *raw = resource.get();
    raw->m_owner = this;
    m_resourceStorage.push_back(std::move(resource));
    m_resources.push_back(raw);
    indexObject(raw);
    return raw;
}

Resource *Component::addResourceLive(std::unique_ptr<Resource> resource)
{
    Resource *raw = addResource(std::move(resource));

    // Without a live tree, createLiveTree() instantiates it later.
    QQuick3DObject *sceneParent = liveSceneParent();
    if (!sceneParent || raw->liveObject())
        return raw;

    instantiateResource(raw, sceneParent);
    return raw;
}

void Component::instantiateResource(Resource *resource, QQuick3DObject *sceneParent)
{
    indexObject(resource); // make the new ids resolvable before anything references them
    if (QObject *o = createResourceLive(resource, sceneParent)) {
        resource->bindCreated(o, this, !resource->isImporter());
        if (resource->isImporter())
            notifyImportInstantiated(resource, o);
        resource->createOwnedLive(this);
        resource->pushLiveTree();
        resource->completeLiveTree();
        resource->observeLiveTree();
    }
    repushReferencesTo(collectIds(resource));
}

void Component::notifyImportInstantiated(Object *importer, QObject *live) const
{
    if (m_importInstantiated)
        m_importInstantiated(importer, live);
}

QQuick3DObject *Component::liveSceneParent() const
{
    for (Node *root : m_roots) {
        if (auto *o = qobject_cast<QQuick3DObject *>(root->liveObject())) {
            if (auto *parent = qobject_cast<QQuick3DObject *>(o->parentItem()))
                return parent;
        }
    }
    return nullptr;
}

// The live object for a resource: its element type, or the document it
// imports. Not yet bound.
QObject *Component::createResourceLive(Resource *resource, QQuick3DObject *sceneParent) const
{
    if (resource->isImporter())
        return resource->createImported(sceneParent);
    return Factory::create(resource->typeName(), sceneParent, resource->module());
}

std::unique_ptr<Node> Component::removeRoot(Node *root)
{
    const auto it = std::find(m_roots.begin(), m_roots.end(), root);
    if (it == m_roots.end())
        return nullptr;
    destroyLive(root);
    m_roots.erase(it);
    std::unique_ptr<Node> owned;
    for (auto sit = m_rootStorage.begin(); sit != m_rootStorage.end(); ++sit) {
        if (sit->get() == root) {
            owned = std::move(*sit);
            m_rootStorage.erase(sit);
            break;
        }
    }
    // The caller may drop it, so no id may lead to it any more.
    unindexObject(owned.get());
    rebuildIndex();
    return owned;
}

std::unique_ptr<Resource> Component::removeResource(Resource *resource)
{
    const auto it = std::find(m_resources.begin(), m_resources.end(), resource);
    if (it == m_resources.end())
        return nullptr;
    destroyLive(resource);
    resource->m_owner = nullptr;
    m_resources.erase(it);
    std::unique_ptr<Resource> owned;
    for (auto sit = m_resourceStorage.begin(); sit != m_resourceStorage.end(); ++sit) {
        if (sit->get() == resource) {
            owned = std::move(*sit);
            m_resourceStorage.erase(sit);
            break;
        }
    }
    // The caller may drop it, so no id may lead to it any more.
    unindexObject(owned.get());
    rebuildIndex();
    return owned;
}

static int clearReferencesOn(Object *object, const QByteArray &id)
{
    int changed = 0;
    // Collect first: setProperty() may reallocate the property vector.
    QList<std::pair<QByteArray, QVariant>> updates;
    for (const Property &p : object->properties()) {
        if (p.flags().testFlag(Property::IsObjectRef)) {
            if (p.value().toByteArray() == id)
                updates.append({ p.name(), QVariant(QByteArray()) });
        } else if (p.flags().testFlag(Property::IsObjectRefList)) {
            QByteArrayList ids = p.value().value<QByteArrayList>();
            if (ids.removeAll(id) > 0)
                updates.append({ p.name(), QVariant::fromValue(ids) });
        }
    }
    for (const auto &[name, value] : updates) {
        object->setProperty(name, value, object->property(name)->flags());
        ++changed;
    }
    return changed;
}

static int repushReferencesOn(Object *object, const QSet<QByteArray> &ids)
{
    if (!object->liveObject())
        return 0;
    int changed = 0;
    // Collect first: setProperty() may reallocate the property vector.
    QList<QByteArray> names;
    for (const Property &p : object->properties()) {
        if (p.flags().testFlag(Property::IsObjectRef)) {
            if (ids.contains(p.value().toByteArray()))
                names.append(p.name());
        } else if (p.flags().testFlag(Property::IsObjectRefList)) {
            const QByteArrayList list = p.value().value<QByteArrayList>();
            if (std::any_of(list.cbegin(), list.cend(), [&ids](const QByteArray &id) { return ids.contains(id); }))
                names.append(p.name());
        }
    }
    // The same values, written to the live object again. A parent removing or
    // inserting a child guards its agent while it does, so an ordinary write
    // would be taken for an echo and dropped; its own reference to the child
    // must follow the child's instance all the same.
    for (const QByteArray &name : names) {
        if (object->repushReference(name))
            ++changed;
    }
    return changed;
}

int Component::repushReferencesTo(const QByteArray &id)
{
    if (id.isEmpty())
        return 0;
    return repushReferencesTo(QSet<QByteArray>{ id });
}

int Component::repushReferencesTo(const QSet<QByteArray> &ids)
{
    if (ids.isEmpty())
        return 0;
    int changed = 0;
    forEachObject([&](Object *object) { changed += repushReferencesOn(object, ids); });
    return changed;
}

int Component::clearReferencesTo(const QByteArray &id)
{
    if (id.isEmpty())
        return 0;
    int changed = 0;
    forEachObject([&](Object *object) { changed += clearReferencesOn(object, id); });
    return changed;
}

static void visitNodeTree(Node *node, const std::function<void(Object *)> &visitor)
{
    visitor(node);
    visitOwned(node, visitor);
    node->forEachTemplateObject(visitor);
    for (const std::unique_ptr<Node> &child : node->children())
        visitNodeTree(child.get(), visitor);
}

void Component::forEachObject(const std::function<void(Object *)> &visitor) const
{
    // Copies: a visitor that writes to live objects can cause objects to be
    // adopted, which must not invalidate the iteration.
    const std::vector<Resource *> resources = m_resources;
    for (Resource *resource : resources) {
        visitor(resource);
        visitOwned(resource, visitor);
        resource->forEachTemplateObject(visitor);
    }
    const std::vector<Object *> custom = m_customObjects;
    for (Object *object : custom) {
        visitor(object);
        visitOwned(object, visitor);
        object->forEachTemplateObject(visitor);
    }
    const std::vector<Node *> roots = m_roots;
    for (Node *root : roots)
        visitNodeTree(root, visitor);
}

// Visits object, its node subtree, owned objects and templates.
static void visitObjectTree(Object *object, const std::function<void(Object *)> &visitor)
{
    if (object->kind() == Object::Kind::Node || object->kind() == Object::Kind::Importer) {
        visitNodeTree(static_cast<Node *>(object), visitor);
    } else {
        visitor(object);
        visitOwned(object, visitor);
        object->forEachTemplateObject(visitor);
    }
}

QSet<QByteArray> collectIds(const Object *object)
{
    QSet<QByteArray> ids;
    if (!object)
        return ids;
    // The visit does not modify anything.
    visitObjectTree(const_cast<Object *>(object), [&ids](Object *o) {
        if (!o->id().isEmpty())
            ids.insert(o->id());
    });
    return ids;
}

void Component::indexObject(Object *object)
{
    if (!object)
        return;
    visitObjectTree(object, [this](Object *o) {
        o->m_document = this;
        if (!o->id().isEmpty())
            m_byId.insert(o->id(), o);
    });
}

void Component::unindexObject(Object *object)
{
    if (!object)
        return;
    visitObjectTree(object, [this](Object *o) {
        if (o->m_document == this)
            o->m_document = nullptr;
        const auto it = m_byId.constFind(o->id());
        if (it != m_byId.cend() && it.value() == o)
            m_byId.erase(it);
    });
}

Object *Component::addCustomObject(std::unique_ptr<Object> object)
{
    Object *raw = object.get();
    m_customStorage.push_back(std::move(object));
    m_customObjects.push_back(raw);
    return raw;
}

void Component::rebuildIndex()
{
    m_byId.clear();
    forEachObject([this](Object *object) {
        object->m_document = this;
        if (!object->id().isEmpty())
            m_byId.insert(object->id(), object);
    });
}

Object *Component::objectById(const QByteArray &id) const
{
    for (auto it = m_idScopes.crbegin(); it != m_idScopes.crend(); ++it) {
        if (Object *object = (*it)->value(id, nullptr))
            return object;
    }
    return m_byId.value(id, nullptr);
}

Object *Component::resolveReference(const Property &property) const
{
    if (!property.flags().testFlag(Property::IsObjectRef))
        return nullptr;
    return objectById(property.value().toByteArray());
}

QQuick3DObject *Component::createLiveTree(QQuick3DObject *sceneParent)
{
    rebuildIndex();

    // Create everything before pushing anything, so all references resolve.
    for (Resource *resource : m_resources) {
        if (QObject *o = createResourceLive(resource, sceneParent)) {
            resource->bindCreated(o, this, !resource->isImporter());
            if (resource->isImporter())
                notifyImportInstantiated(resource, o);
            resource->createOwnedLive(this);
        }
    }

    for (Node *root : m_roots)
        root->createAndBindSubtree(sceneParent, this);

    for (Resource *resource : m_resources) {
        if (resource->liveObject() && !resource->isDeferredLive()) {
            resource->pushLiveTree();
            resource->completeLiveTree();
            resource->observeLiveTree();
        }
    }
    for (Node *root : m_roots)
        root->pushAndObserveSubtree();

    // Resources such as a Timeline go last, so on completion they read the
    // pushed state of the tree, not type defaults.
    for (Resource *resource : m_resources) {
        if (resource->liveObject() && resource->isDeferredLive()) {
            resource->pushLiveTree();
            resource->completeLiveTree();
            resource->observeLiveTree();
        }
    }

    return m_roots.empty() ? nullptr : qobject_cast<QQuick3DObject *>(m_roots.front()->liveObject());
}

Object *Component::objectByLive(QObject *live) const
{
    // An entry outlives a live object destroyed from outside until its Object
    // detaches; a new object at the same address is not that Object's.
    Object *object = m_byLive.value(live, nullptr);
    return object && object->m_obj == live ? object : nullptr;
}

void Component::registerLive(QObject *live, Object *object)
{
    if (live)
        m_byLive.insert(live, object);
}

void Component::unregisterLive(QObject *live, Object *object)
{
    const auto it = m_byLive.constFind(live);
    if (it != m_byLive.cend() && it.value() == object)
        m_byLive.erase(it);
}

void Component::notifyPropertyChanged(Object *object, const QByteArray &name, const QVariant &oldValue)
{
    if (m_propertyChanged)
        m_propertyChanged(object, name, oldValue);
}

bool Component::isValidPayloadName(const QString &name)
{
    // The QML writer puts the name in a URL, where '#', '?' and '%' change
    // what it means and ':' makes a scheme (and an alternate data stream on
    // NTFS); the rest cannot be in a file name on Windows.
    for (QChar ch : name) {
        if (ch.unicode() < 0x20 || QStringView(u"#?%:\\*\"<>|").contains(ch))
            return false;
    }
    return !name.isEmpty() && QDir::isRelativePath(name) && QDir::cleanPath(name) == name
            && name != QLatin1StringView("..") && !name.startsWith(QLatin1StringView("../"))
            && !name.endsWith(u'/');
}

bool Component::setPayload(const QString &name, const QByteArray &data)
{
    if (!isValidPayloadName(name)) {
        qCWarning(lcSceneDescV2, "Invalid payload name '%s'", qPrintable(name));
        return false;
    }
    m_payloads.insert(name, data);
    if (m_livePayloads)
        m_livePayloads->forget(name);
    return true;
}

bool Component::removePayload(const QString &name)
{
    if (m_livePayloads)
        m_livePayloads->forget(name);
    return m_payloads.remove(name) > 0;
}

QUrl Component::payloadUrl(const QString &name)
{
    QUrl url;
    url.setScheme(kPayloadScheme);
    url.setPath(name);
    return url;
}

bool Component::isPayloadUrl(const QUrl &url)
{
    return url.scheme() == kPayloadScheme;
}

QString Component::payloadName(const QUrl &url)
{
    return isPayloadUrl(url) ? url.path() : QString();
}

void Component::holdLivePayload(const Object *object, const Property &property)
{
    if (!m_livePayloads)
        return;
    QUrl url;
    const QVariant &value = property.value();
    if (value.metaType().id() == QMetaType::QUrl && isPayloadUrl(value.toUrl()))
        url = m_livePayloads->urls.value(payloadName(value.toUrl()));
    m_livePayloads->hold(object, property.name(), url);
}

void Component::holdLiveUrl(const Object *object, const QByteArray &property, const QUrl &liveUrl)
{
    if (!m_livePayloads)
        return;
    const LivePayloads &live = *m_livePayloads;
    const bool payload = live.names.contains(liveUrl) || live.holders.contains(liveUrl);
    m_livePayloads->hold(object, property, payload ? liveUrl : QUrl());
}

void Component::releaseLivePayloads(const Object *object)
{
    if (m_livePayloads)
        m_livePayloads->releaseHeldBy(object);
}

QUrl Component::livePayloadUrl(const QString &name)
{
    const auto it = m_payloads.constFind(name);
    if (it == m_payloads.cend())
        return QUrl();
    if (!m_livePayloads)
        m_livePayloads = std::make_unique<LivePayloads>();
    return m_livePayloads->urlFor(name, it.value());
}

void Component::dropPayloadData()
{
    for (QByteArray &data : m_payloads)
        data = QByteArray();
}

QStringList Component::payloadFolder(const QString &name) const
{
    if (!m_payloads.contains(name))
        return {};
    const qsizetype slash = name.lastIndexOf(u'/');
    const QString folder = name.left(slash + 1); // empty at the top level
    QStringList names;
    for (auto it = m_payloads.cbegin(); it != m_payloads.cend(); ++it) {
        // At the top level, the other top level payloads (a .gltf's .bin);
        // in a folder, everything below it.
        if (folder.isEmpty() ? !it.key().contains(u'/') : it.key().startsWith(folder))
            names.append(it.key());
    }
    return names;
}

void Component::releaseLivePayloadFolder(const QUrl &liveUrl)
{
    if (m_livePayloads)
        m_livePayloads->removeFolder(liveUrl);
}

QUrl Component::livePayloadFolderUrl(const QString &name)
{
    QHash<QString, QByteArray> folder;
    for (const QString &payload : payloadFolder(name))
        folder.insert(payload, m_payloads.value(payload));
    if (folder.isEmpty())
        return QUrl();
    if (!m_livePayloads)
        m_livePayloads = std::make_unique<LivePayloads>();
    return m_livePayloads->writeFolder(name, folder);
}

QUrl Component::payloadUrlForLive(const QUrl &liveUrl) const
{
    if (!m_livePayloads)
        return QUrl();
    const auto it = m_livePayloads->names.constFind(liveUrl);
    return it != m_livePayloads->names.cend() ? payloadUrl(it.value()) : QUrl();
}

bool Component::toCbor(QIODevice *device, const QUrl &baseUrl) const
{
    SerializationBaseScope base(baseUrl);
    QCborStreamWriter writer(device);

    writer.startMap();

    writer.append(kVersion);
    writer.append(qint64(formatVersion));

    writer.append(kResources);
    writer.startArray(quint64(m_resources.size()));
    for (const Resource *resource : m_resources)
        resource->write(writer);
    writer.endArray();

    writer.append(kRoots);
    writer.startArray(quint64(m_roots.size()));
    for (const Node *root : m_roots)
        root->write(writer);
    writer.endArray();

    writer.append(kCustom);
    writer.startArray(quint64(m_customObjects.size()));
    for (const Object *custom : m_customObjects)
        custom->write(writer);
    writer.endArray();

    if (!m_payloads.isEmpty()) {
        writer.append(kPayloads);
        writer.startMap(quint64(m_payloads.size()));
        for (auto it = m_payloads.cbegin(); it != m_payloads.cend(); ++it) {
            writer.append(it.key());
            writer.append(it.value());
        }
        writer.endMap();
    }

    writer.endMap();

    return true;
}

QByteArray Component::toCbor(const QUrl &baseUrl) const
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    toCbor(&buffer, baseUrl);
    return data;
}

std::unique_ptr<Component> Component::fromCbor(QIODevice *device, const QUrl &baseUrl)
{
    SerializationBaseScope base(baseUrl);
    QCborStreamReader reader(device);
    if (!reader.isMap())
        return nullptr;

    auto component = std::make_unique<Component>();
    bool versionSeen = false;

    reader.enterContainer();
    while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
        const QString key = readString(reader);

        if (key == kVersion) {
            const qint64 version = reader.isInteger() ? reader.toInteger() : -1;
            reader.next();
            if (version < oldestReadableFormatVersion || version > formatVersion) {
                qCWarning(lcSceneDescV2,
                          "Cannot read scene description version %lld; this reader supports versions %d to %d",
                          version, oldestReadableFormatVersion, formatVersion);
                return nullptr;
            }
            versionSeen = true;
        } else if (key == kResources) {
            if (reader.isArray()) {
                reader.enterContainer();
                while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                    auto resource = std::make_unique<Resource>(QByteArray{});
                    resource->read(reader);
                    component->addResource(std::move(resource));
                }
                if (reader.lastError() == QCborError::NoError)
                    reader.leaveContainer();
            } else {
                reader.next();
            }
        } else if (key == kRoots) {
            if (reader.isArray()) {
                reader.enterContainer();
                while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                    auto root = std::make_unique<Node>(QByteArray{});
                    root->read(reader);
                    component->addRoot(std::move(root));
                }
                if (reader.lastError() == QCborError::NoError)
                    reader.leaveContainer();
            } else {
                reader.next();
            }
        } else if (key == kCustom) {
            if (reader.isArray()) {
                reader.enterContainer();
                while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                    std::unique_ptr<Object> object =
                            Object::readObject(reader, [] { return std::make_unique<Object>(QByteArray{}); });
                    if (object)
                        component->addCustomObject(std::move(object));
                }
                if (reader.lastError() == QCborError::NoError)
                    reader.leaveContainer();
            } else {
                reader.next();
            }
        } else if (key == kPayloads) {
            if (reader.isMap()) {
                reader.enterContainer();
                while (reader.lastError() == QCborError::NoError && reader.hasNext()) {
                    const QString name = readString(reader);
                    const QByteArray data = readByteArray(reader);
                    component->setPayload(name, data);
                }
                if (reader.lastError() == QCborError::NoError)
                    reader.leaveContainer();
            } else {
                reader.next();
            }
        } else {
            reader.next();
        }
    }

    if (reader.lastError() != QCborError::NoError)
        return nullptr;
    reader.leaveContainer();

    if (!versionSeen) {
        qCWarning(lcSceneDescV2, "Cannot read scene description: no format version");
        return nullptr;
    }

    // Second pass: build the id index so object references can be resolved.
    component->rebuildIndex();

    return component;
}

std::unique_ptr<Component> Component::fromCbor(const QByteArray &data, const QUrl &baseUrl)
{
    QByteArray copy = data;
    QBuffer buffer(&copy);
    buffer.open(QIODevice::ReadOnly);
    return fromCbor(&buffer, baseUrl);
}

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE
