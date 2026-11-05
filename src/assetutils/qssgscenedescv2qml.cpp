// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "qssgscenedescv2qml_p.h"
#include "qssgscenedescv2_p.h"
#include "qssgscenedescv2keyframes_p.h"
#include "qssgscenedescv2serialization_p.h"
#include "qssgscenedescv2names_p.h"

#include <QtCore/qdir.h>
#include <QtCore/qeasingcurve.h>
#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qhash.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qjsonvalue.h>
#include <QtCore/qlocale.h>
#include <QtCore/qloggingcategory.h>
#include <QtCore/qmetaobject.h>
#include <QtCore/qmetasequence.h>
#include <QtCore/qpoint.h>
#include <QtCore/qrect.h>
#include <QtCore/qsavefile.h>
#include <QtCore/qset.h>
#include <QtCore/qsize.h>
#include <QtCore/qtextstream.h>
#include <QtCore/private/qtools_p.h>
#include <QtGui/qcolor.h>
#include <QtGui/qfont.h>
#include <QtGui/qmatrix4x4.h>
#include <QtGui/qquaternion.h>
#include <QtGui/qvector2d.h>
#include <QtGui/qvector3d.h>
#include <QtGui/qvector4d.h>

#include <QtQml/private/qqmlmetatype_p.h>
#include <QtQml/private/qqmltype_p.h>
#include <QtQuick3D/private/qquick3dcamera_p.h>
#include <QtQuick3D/private/qquick3dcontentlayer_p.h>
#include <QtQuick3D/private/qquick3dnode_p.h>

#include <algorithm>
#include <memory>

QT_BEGIN_NAMESPACE

using namespace Qt::StringLiterals;

Q_STATIC_LOGGING_CATEGORY(lcSceneDescV2Qml, "qt.quick3d.assetutils.scenedescv2.qml")

namespace QSSGSceneDescV2 {

namespace {

constexpr QLatin1StringView kDefaultModule("QtQuick3D");
// Always imported: the Qt.vector3d(), Qt.quaternion() and color value types
// used for property values are provided by QtQuick, not QtQml.
constexpr QLatin1StringView kQuickModule("QtQuick");
constexpr QLatin1StringView kImporterElement("Loader3D");
// A 2D import is declared inside a plain Node; a non-local one through the
// QtQuick Loader, since Loader3D only loads QtQuick3D objects.
constexpr QLatin1StringView kNodeElement("Node");
constexpr QLatin1StringView kItemLoaderElement("Loader");
// An asset file (see isAssetSource()) is loaded the way a live tree does it,
// through the asset importers.
constexpr QLatin1StringView kAssetLoaderElement("RuntimeLoader");
constexpr QLatin1StringView kAssetLoaderModule("QtQuick3D.AssetUtils");

// Whether a declared property can have this name: QML wants it to start in
// lower case, and refuses the ECMAScript keywords and reserved words, along
// with a few names of its own.
bool isQmlPropertyName(QByteArrayView name)
{
    static constexpr QByteArrayView reserved[] = {
        "as", "break", "case", "catch", "class", "const", "continue", "debugger", "default", "delete",
        "do", "else", "enum", "eval", "export", "extends", "false", "finally", "for", "function", "if",
        "implements", "import", "in", "instanceof", "interface", "let", "new", "null", "package",
        "pragma", "private", "protected", "public", "return", "static", "super", "switch", "this",
        "throw", "true", "try", "typeof", "undefined", "var", "void", "while", "with"
    };
    if (!isQmlIdentifier(name) || QtMiscUtils::isAsciiUpper(name.front()))
        return false;
    return std::find(std::begin(reserved), std::end(reserved), name) == std::end(reserved);
}

QQmlType qmlTypeForElement(const QByteArray &typeName)
{
    const QString name = QString::fromUtf8(typeName);
    return QQmlMetaType::qmlType(QHashedStringRef(name.constData(), name.size()),
                                 QHashedStringRef(), QTypeRevision());
}

// How an importer is declared: a local .qml file named like a type is used
// as an element, an asset file goes through a RuntimeLoader and anything else
// through a Loader3D. A 2D import is a Node holding the element, as in the
// live tree. A resource importer cannot use a loader, which is a node.
struct ImportInfo
{
    QString element;
    QString directoryImport; // empty when no import statement is needed
    bool asLoader = false;
    bool isAsset = false;
};

ImportInfo importInfoFor(const Object &object, const QUrl &baseUrl)
{
    ImportInfo info;
    const QUrl source = object.importSource();
    if (source.isLocalFile()) {
        const QFileInfo fileInfo(source.toLocalFile());
        const QString baseName = fileInfo.completeBaseName();
        // The name becomes the element as written, so it has to be a type
        // name and nothing more.
        if (fileInfo.suffix().compare(QLatin1StringView("qml"), Qt::CaseInsensitive) == 0
            && !baseName.isEmpty() && baseName.at(0).isUpper() && isQmlIdentifier(baseName.toUtf8())) {
            info.element = baseName;
            const QString dir = fileInfo.absolutePath();
            if (baseUrl.isLocalFile()) {
                const QString relative = QDir(baseUrl.toLocalFile()).relativeFilePath(dir);
                if (!relative.isEmpty() && relative != QLatin1StringView("."))
                    info.directoryImport = relative;
            } else {
                info.directoryImport = dir;
            }
            return info;
        }
    }
    const bool isNode = object.kind() == Object::Kind::Importer;
    if (isNode && isAssetSource(source)) {
        info.element = QString(kAssetLoaderElement);
        info.asLoader = true;
        info.isAsset = true;
        return info;
    }
    const bool item2d = isNode && static_cast<const Node &>(object).imports2D();
    info.element = QString(item2d ? kItemLoaderElement : kImporterElement);
    info.asLoader = true;
    return info;
}

QString number(double value)
{
    if (qIsNaN(value) || qIsInf(value))
        return QStringLiteral("0");
    return QLocale::c().toString(value, 'g', QLocale::FloatingPointShortest);
}

// The shortest form that reads back as the same float; the double the
// float widens to would print digits the float does not have.
QString number(float value)
{
    if (qIsNaN(value) || qIsInf(value))
        return QStringLiteral("0");
    const QLocale c = QLocale::c();
    for (int precision = 1; precision < 9; ++precision) {
        // As the double of those digits, so that 220 does not come out as 2.2e+02
        const double digits = c.toDouble(c.toString(value, 'g', precision));
        if (float(digits) == value)
            return c.toString(digits, 'g', QLocale::FloatingPointShortest);
    }
    return c.toString(value, 'g', 9);
}

QString quoted(const QString &text)
{
    QString result;
    result.reserve(text.size() + 2);
    result += u'"';
    for (const QChar ch : text) {
        switch (ch.unicode()) {
        case u'"':
            result += QLatin1StringView("\\\"");
            break;
        case u'\\':
            result += QLatin1StringView("\\\\");
            break;
        case u'\n':
            result += QLatin1StringView("\\n");
            break;
        case u'\r':
            result += QLatin1StringView("\\r");
            break;
        case u'\t':
            result += QLatin1StringView("\\t");
            break;
        default:
            result += ch;
            break;
        }
    }
    result += u'"';
    return result;
}

QString call(QLatin1StringView function, const QStringList &args)
{
    return function + u'(' + args.join(QLatin1StringView(", ")) + u')';
}

// Qt.font() with the family, the size and whatever else differs from a plain
// font, so the result does not depend on the platform's default font.
QString fontToQml(const QFont &font)
{
    QStringList fields;
    if (!font.family().isEmpty())
        fields.append(QLatin1StringView("family: ") + quoted(font.family()));
    if (!font.styleName().isEmpty())
        fields.append(QLatin1StringView("styleName: ") + quoted(font.styleName()));
    if (font.pixelSize() > 0)
        fields.append(QLatin1StringView("pixelSize: ") + QString::number(font.pixelSize()));
    else if (font.pointSizeF() > 0)
        fields.append(QLatin1StringView("pointSize: ") + number(font.pointSizeF()));
    if (font.weight() != QFont::Normal)
        fields.append(QLatin1StringView("weight: ") + QString::number(font.weight()));
    if (font.italic())
        fields.append(QStringLiteral("italic: true"));
    if (font.underline())
        fields.append(QStringLiteral("underline: true"));
    if (font.overline())
        fields.append(QStringLiteral("overline: true"));
    if (font.strikeOut())
        fields.append(QStringLiteral("strikeout: true"));
    if (!font.kerning())
        fields.append(QStringLiteral("kerning: false"));
    if (font.capitalization() != QFont::MixedCase)
        fields.append(QLatin1StringView("capitalization: ") + QString::number(int(font.capitalization())));
    // Qt.font() takes the letter spacing as absolute only
    if (font.letterSpacingType() == QFont::AbsoluteSpacing) {
        if (font.letterSpacing() != 0)
            fields.append(QLatin1StringView("letterSpacing: ") + number(font.letterSpacing()));
    } else if (font.letterSpacing() != 0 && font.letterSpacing() != 100) {
        // 0 is what a default font has, and means no change like 100 does.
        qCWarning(lcSceneDescV2Qml, "Cannot write a percentage letter spacing of %s for font '%s'",
                  qPrintable(number(font.letterSpacing())), qPrintable(font.family()));
    }
    if (font.wordSpacing() != 0)
        fields.append(QLatin1StringView("wordSpacing: ") + number(font.wordSpacing()));
    if (font.hintingPreference() != QFont::PreferDefaultHinting)
        fields.append(QLatin1StringView("hintingPreference: ") + QString::number(int(font.hintingPreference())));
    if (font.styleStrategy() & QFont::PreferNoShaping)
        fields.append(QStringLiteral("preferShaping: false"));
    if (font.styleStrategy() & QFont::ContextFontMerging)
        fields.append(QStringLiteral("contextFontMerging: true"));
    const auto tagMap = [](const QList<QFont::Tag> &tags, auto value) {
        QStringList entries;
        for (const QFont::Tag &tag : tags)
            entries.append(quoted(QString::fromLatin1(tag.toString())) + QLatin1StringView(": ") + value(tag));
        return QLatin1StringView("{ ") + entries.join(QLatin1StringView(", ")) + QLatin1StringView(" }");
    };
    if (const QList<QFont::Tag> tags = font.featureTags(); !tags.isEmpty()) {
        fields.append(QLatin1StringView("features: ")
                      + tagMap(tags, [&font](QFont::Tag tag) { return QString::number(font.featureValue(tag)); }));
    }
    if (const QList<QFont::Tag> tags = font.variableAxisTags(); !tags.isEmpty()) {
        fields.append(QLatin1StringView("variableAxes: ")
                      + tagMap(tags, [&font](QFont::Tag tag) { return number(font.variableAxisValue(tag)); }));
    }
    return QLatin1StringView("Qt.font({ ") + fields.join(QLatin1StringView(", ")) + QLatin1StringView(" })");
}

class Writer
{
public:
    Writer(const Component &component, QTextStream &stream, const QmlExportOptions &options)
        : m_component(component), m_out(stream), m_options(options)
    {
    }

    bool write();

private:
    void collect(const Object &object);
    void collectNode(const Node &node);
    void assignId(const Object &object);
    void noteModule(const Object &object);

    void writeObject(const Object &object, QLatin1StringView suffix = {}, bool documentRoot = false,
                     const QString &prefix = QString());
    void writeNode(const Node &node);
    void writeImporterHeader(const Node &node);
    void writeProperties(const Object &object, const QByteArray &skip = {});
    QString declaredType(const Property &property) const;
    void writeValue(const Property &property, const QString &text);
    void writeNodeDeclarations(const Node &node);
    bool isDocumentRoot(const Node &node) const;
    bool isDefaultValue(const Object &object, const Property &property) const;
    const Node *variantsOwner(const Node &model) const;
    QString variantMaterialsToQml(const Node &model, const Node &owner) const;
    QString referencesToQml(const QStringList &ids) const;
    void writeChildObjects(const Node &node);
    void writeOwnedObjects(const Object &object);
    void writeTemplates(const Object &object);
    void writeKeyframes(const KeyframeGroup &group);
    void writeEasing(const QString &prefix, const QEasingCurve &curve, QStringList *inlineParts = nullptr);
    bool skipProperty(const Object &object, const Property &property) const;
    QString keyframeFileFor(const KeyframeGroup &group);

    // Formats a property value as a QML expression. Returns false if the value
    // cannot be expressed, in which case the property is skipped.
    bool valueToQml(const Object &object, const Property &property, QString &out) const;
    bool enumToQml(const Object &object, const Property &property, QString &out) const;
    QString urlToQml(const QUrl &url) const;
    QString payloadFileFor(const QString &name) const;
    QString referenceToQml(const QByteArray &id) const;

    QString indent() const { return QString(m_depth * 4, u' '); }
    QTextStream &line() { return m_out << indent(); }

    const Component &m_component;
    QTextStream &m_out;
    const QmlExportOptions &m_options;

    QHash<const Object *, QString> m_qmlIds;
    QSet<QString> m_usedIds;
    QSet<QString> m_modules;
    QSet<QString> m_directoryImports;
    QSet<QString> m_keyframeFiles;
    mutable QHash<QString, QString> m_payloadFiles;
    mutable QHash<QByteArray, QVariantMap> m_defaults;
    int m_depth = 0;
};

bool Writer::write()
{
    if (m_component.roots().empty() && m_component.resources().empty()) {
        qCWarning(lcSceneDescV2Qml, "Nothing to export: the scene description is empty");
        return false;
    }

    // First pass: ids and imports for every object in the document.
    for (const Resource *resource : m_component.resources())
        collect(*resource);
    if (m_options.writeCustomObjects) {
        for (const Object *custom : m_component.customObjects())
            collect(*custom);
    }
    for (const Node *root : m_component.roots())
        collectNode(*root);

    // The document's root element, chosen before anything is written so a
    // failure leaves no partial text. A description of resources only, such
    // as a material, has one of them hold the others, which land in its
    // default property: one whose default property is data takes anything,
    // but not every type's is (a Timeline's holds keyframe groups, an
    // InstanceList's instances), so prefer such a resource and otherwise
    // wrap them in a Node unless there is just the one.
    const Resource *resourceRoot = nullptr;
    bool wrapRoots = m_component.roots().size() > 1;
    if (m_component.roots().empty()) {
        std::vector<const Resource *> declarable;
        for (const Resource *r : m_component.resources()) {
            const bool declared = r->kind() == Object::Kind::ResourceImporter
                    ? !importInfoFor(*r, m_options.baseUrl).asLoader
                    : isQmlIdentifier(r->typeName());
            if (declared)
                declarable.push_back(r);
        }
        if (declarable.empty()) {
            qCWarning(lcSceneDescV2Qml, "Nothing to export: no resource can be declared as the root element");
            return false;
        }
        const auto holder = std::find_if(declarable.cbegin(), declarable.cend(), [](const Resource *r) {
            const QMetaObject *mo = r->metaObject();
            const int index = mo ? mo->indexOfClassInfo("DefaultProperty") : -1;
            return index >= 0 && qstrcmp(mo->classInfo(index).value(), "data") == 0;
        });
        if (holder != declarable.cend()) {
            resourceRoot = *holder;
        } else if (m_component.resources().size() == 1) {
            resourceRoot = declarable.front();
        } else {
            wrapRoots = true;
            m_modules.insert(QString(kDefaultModule));
        }
    }

    if (m_options.writeHeaderComment) {
        m_out << "// Generated by the Qt Quick 3D scene description exporter.\n"
              << "// This file is written from the editable scene description; edits\n"
              << "// made here are not read back into it.\n\n";
    }

    m_modules.insert(QString(kQuickModule));
    QStringList modules(m_modules.cbegin(), m_modules.cend());
    modules.sort();
    // Keep the two main modules first, in the conventional order.
    if (modules.removeOne(kDefaultModule))
        modules.prepend(QString(kDefaultModule));
    if (modules.removeOne(kQuickModule))
        modules.prepend(QString(kQuickModule));
    for (const QString &module : modules)
        m_out << "import " << module << '\n';
    QStringList directories(m_directoryImports.cbegin(), m_directoryImports.cend());
    directories.sort();
    for (const QString &directory : directories)
        m_out << "import " << quoted(directory) << '\n';
    m_out << '\n';

    if (resourceRoot) {
        writeObject(*resourceRoot, {}, true);
    } else if (wrapRoots) {
        // Several roots, or resources no one of which can hold the others:
        // wrap them in a plain Node so the document has a single root element.
        // Resources go into the wrapper.
        QString wrapperId = QStringLiteral("scene");
        int n = 1;
        while (m_usedIds.contains(wrapperId))
            wrapperId = QStringLiteral("scene%1").arg(++n);

        m_out << "Node {\n";
        ++m_depth;
        line() << "id: " << wrapperId << '\n';
        for (const Resource *resource : m_component.resources()) {
            m_out << '\n';
            writeObject(*resource);
        }
        if (m_options.writeCustomObjects) {
            for (const Object *custom : m_component.customObjects()) {
                m_out << '\n';
                writeObject(*custom);
            }
        }
        for (const Node *root : m_component.roots()) {
            m_out << '\n';
            writeNode(*root);
        }
        --m_depth;
        m_out << "}\n";
    } else {
        writeNode(*m_component.roots().front());
    }

    return m_out.status() == QTextStream::Ok;
}

void Writer::collect(const Object &object)
{
    assignId(object);
    object.forEachOwned([this](Object *owned) {
        assignId(*owned);
        noteModule(*owned);
        for (const QByteArray &name : owned->templateNames())
            collectNode(*owned->templateRoot(name));
    });
    for (const QByteArray &name : object.templateNames())
        collectNode(*object.templateRoot(name));
    if (object.kind() == Object::Kind::ResourceImporter) {
        // Declared as its component element; it has no module of its own.
        const ImportInfo info = importInfoFor(object, m_options.baseUrl);
        if (!info.asLoader && !info.directoryImport.isEmpty())
            m_directoryImports.insert(info.directoryImport);
        return;
    }
    noteModule(object);
}

void Writer::collectNode(const Node &node)
{
    if (node.kind() == Object::Kind::Importer) {
        assignId(node);
        // The importer's own type comes from its document, its owned objects
        // are written like anyone else's.
        node.forEachOwned([this](Object *owned) {
            assignId(*owned);
            noteModule(*owned);
        });
        for (const QByteArray &name : node.templateNames())
            collectNode(*node.templateRoot(name));
        const ImportInfo info = importInfoFor(node, m_options.baseUrl);
        // Loader3D and the Node around a 2D import come from QtQuick3D; the
        // QtQuick Loader is covered by the always-present QtQuick import.
        if (info.isAsset)
            m_modules.insert(QString(kAssetLoaderModule));
        else if (node.imports2D() || (info.asLoader && !node.imports2D()))
            m_modules.insert(QString(kDefaultModule));
        if (!info.asLoader && !info.directoryImport.isEmpty())
            m_directoryImports.insert(info.directoryImport);
    } else {
        collect(node);
    }
    for (const std::unique_ptr<Node> &child : node.children())
        collectNode(*child);
}

void Writer::assignId(const Object &object)
{
    if (object.id().isEmpty())
        return;
    QString base = qmlId(QString::fromUtf8(object.id()));
    QString candidate = base;
    int n = 1;
    while (m_usedIds.contains(candidate))
        candidate = base + QString::number(++n);
    m_usedIds.insert(candidate);
    m_qmlIds.insert(&object, candidate);
}

void Writer::noteModule(const Object &object)
{
    // Prefer the module recorded in the description; fall back to looking the
    // element name up in the registered types, then to QtQuick3D.
    if (!object.module().isEmpty()) {
        if (isDottedQmlIdentifier(object.module())) {
            m_modules.insert(QString::fromUtf8(object.module()));
        } else {
            qCWarning(lcSceneDescV2Qml, "Skipping module '%s' of '%s': not a module URI",
                      object.module().constData(), object.id().constData());
        }
        return;
    }
    // Resolving the type registers its module's types when that has not
    // happened yet (see Factory).
    object.metaObject();
    const QQmlType type = qmlTypeForElement(object.typeName());
    if (type.isValid() && !type.module().isEmpty())
        m_modules.insert(type.module());
    else
        m_modules.insert(QString(kDefaultModule));
}

void Writer::writeObject(const Object &object, QLatin1StringView suffix, bool documentRoot, const QString &prefix)
{
    QString element = QString::fromUtf8(object.typeName());
    if (object.kind() == Object::Kind::ResourceImporter) {
        const ImportInfo info = importInfoFor(object, m_options.baseUrl);
        if (info.asLoader) {
            qCWarning(lcSceneDescV2Qml, "Skipping imported resource '%s': '%s' cannot be declared as an element",
                      object.id().constData(), qPrintable(object.importSource().toString()));
            // Nothing from the document goes into the comment; it is not
            // validated and could end the comment.
            line() << "// skipped an imported resource that cannot be declared as an element\n";
            return;
        }
        element = info.element;
    } else if (!isQmlIdentifier(object.typeName())) {
        qCWarning(lcSceneDescV2Qml, "Skipping '%s': '%s' is not a QML type name", object.id().constData(),
                  object.typeName().constData());
        line() << "// skipped an object without a valid type name\n";
        return;
    }
    line() << prefix << element << " {\n";
    ++m_depth;
    if (const auto it = m_qmlIds.constFind(&object); it != m_qmlIds.cend())
        line() << "id: " << it.value() << '\n';
    if (!object.objectName().isEmpty())
        line() << "objectName: " << quoted(QString::fromUtf8(object.objectName())) << '\n';
    if (object.typeName() == "Timeline") {
        if (const QVariant fps = object.metadata().value(QStringLiteral("fps")); fps.isValid())
            line() << "property real framesPerSecond: " << number(fps.toDouble()) << '\n';
    }
    writeProperties(object);
    writeTemplates(object);
    writeOwnedObjects(object);
    if (const auto *group = dynamic_cast<const KeyframeGroup *>(&object))
        writeKeyframes(*group);
    if (documentRoot) {
        for (const Resource *resource : m_component.resources()) {
            if (resource == &object)
                continue;
            m_out << '\n';
            writeObject(*resource);
        }
        if (m_options.writeCustomObjects) {
            for (const Object *custom : m_component.customObjects()) {
                m_out << '\n';
                writeObject(*custom);
            }
        }
    }
    --m_depth;
    line() << "}" << suffix << '\n';
}

void Writer::writeOwnedObjects(const Object &object)
{
    // The type's default property takes its objects as plain child elements,
    // like a Timeline's keyframe groups; any other list is assigned.
    QByteArray defaultProperty;
    if (const QMetaObject *mo = object.metaObject()) {
        const int index = mo->indexOfClassInfo("DefaultProperty");
        if (index >= 0)
            defaultProperty = mo->classInfo(index).value();
    }
    for (const QByteArray &listProperty : object.ownedListNames()) {
        const Object::OwnedList &owned = object.ownedObjects(listProperty);
        if (owned.empty())
            continue;
        if (m_options.manualTimelines && object.typeName() == "Timeline" && listProperty == "animations")
            continue;
        if (!isQmlIdentifier(listProperty)) {
            qCWarning(lcSceneDescV2Qml, "Skipping list '%s' on '%s': not a property name",
                      listProperty.constData(), object.id().constData());
            continue;
        }
        if (listProperty == defaultProperty) {
            for (const std::unique_ptr<Object> &child : owned) {
                m_out << '\n';
                writeObject(*child);
            }
            continue;
        }
        // An object property holds one inline object.
        if (const QMetaObject *mo = object.metaObject()) {
            const int index = mo->indexOfProperty(listProperty.constData());
            if (index >= 0 && (mo->property(index).metaType().flags() & QMetaType::PointerToQObject)) {
                writeObject(*owned.front(), QLatin1StringView(), false,
                            QString::fromUtf8(listProperty) + QLatin1StringView(": "));
                continue;
            }
        }
        line() << listProperty << ": [\n";
        ++m_depth;
        for (size_t i = 0; i < owned.size(); ++i)
            writeObject(*owned[i], i + 1 < owned.size() ? QLatin1StringView(",") : QLatin1StringView());
        --m_depth;
        line() << "]\n";
    }
}

// A template is an inline Component around its node tree; ids outside it
// are in scope inside, so its references read as anywhere else.
void Writer::writeTemplates(const Object &object)
{
    for (const QByteArray &name : object.templateNames()) {
        const Node *root = object.templateRoot(name);
        if (!root)
            continue;
        line() << name << ": Component {\n";
        ++m_depth;
        writeNode(*root);
        --m_depth;
        line() << "}\n";
    }
}

void Writer::writeEasing(const QString &prefix, const QEasingCurve &input, QStringList *inlineParts)
{
    const QEasingCurve curve = normalizedEasing(input);
    const QEasingCurve defaults(curve.type());
    QStringList parts;
    if (curve.type() == QEasingCurve::BezierSpline) {
        // Assigning the curve sets the type as well.
        QStringList points;
        for (const QPointF &point : curve.toCubicSpline())
            points << number(point.x()) << number(point.y());
        parts << prefix + QLatin1StringView(".bezierCurve: [") + points.join(QLatin1StringView(", ")) + u']';
    } else {
        if (curve.type() != QEasingCurve::Linear) {
            parts << prefix + QLatin1StringView(".type: Easing.")
                            + QLatin1StringView(QMetaEnum::fromType<QEasingCurve::Type>().valueToKey(curve.type()));
        }
        if (curve.amplitude() != defaults.amplitude())
            parts << prefix + QLatin1StringView(".amplitude: ") + number(curve.amplitude());
        if (curve.period() != defaults.period())
            parts << prefix + QLatin1StringView(".period: ") + number(curve.period());
        if (curve.overshoot() != defaults.overshoot())
            parts << prefix + QLatin1StringView(".overshoot: ") + number(curve.overshoot());
    }
    if (inlineParts) {
        *inlineParts << parts;
        return;
    }
    for (const QString &part : std::as_const(parts))
        line() << part << '\n';
}

QString Writer::keyframeFileFor(const KeyframeGroup &group)
{
    const int threshold = m_options.keyframeFileThreshold;
    if (threshold < 0 || group.keyCount() <= threshold || !m_options.baseUrl.isLocalFile() || !group.isPackable())
        return QString();

    // animations/<timeline>_<group index>_<property>.qad
    QString owner = QStringLiteral("timeline");
    size_t index = 0;
    if (const Object *timeline = group.owner()) {
        if (const auto it = m_qmlIds.constFind(timeline); it != m_qmlIds.cend())
            owner = it.value();
        else if (!timeline->objectName().isEmpty())
            owner = qmlId(QString::fromUtf8(timeline->objectName()));
        index = timeline->indexOfOwned(&group);
    }
    QString property = QString::fromUtf8(group.targetProperty());
    property.replace(u'.', u'_');
    QString relative = QStringLiteral("animations/%1_%2_%3.qad").arg(owner).arg(index).arg(property);
    for (int n = 2; m_keyframeFiles.contains(relative); ++n)
        relative = QStringLiteral("animations/%1_%2_%3_%4.qad").arg(owner).arg(index).arg(property).arg(n);

    const QDir baseDir(m_options.baseUrl.toLocalFile());
    const QString path = baseDir.filePath(relative);
    if (!baseDir.mkpath(QFileInfo(path).absolutePath())) {
        qCWarning(lcSceneDescV2Qml, "Cannot create the directory for '%s'", qPrintable(path));
        return QString();
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(group.packedKeyframeData()) < 0) {
        qCWarning(lcSceneDescV2Qml, "Cannot write keyframe file '%s': %s", qPrintable(path),
                  qPrintable(file.errorString()));
        return QString();
    }
    m_keyframeFiles.insert(relative);
    if (m_options.writtenFiles)
        m_options.writtenFiles->append(path);
    return relative;
}

void Writer::writeKeyframes(const KeyframeGroup &group)
{
    if (group.keyCount() == 0)
        return;
    const QString file = keyframeFileFor(group);
    if (!file.isEmpty()) {
        line() << "keyframeSource: " << quoted(file) << '\n';
        return;
    }
    for (const Keyframe &key : group.expandedKeys()) {
        QString value;
        if (!valueToQml(group, Property(QByteArrayLiteral("value"), key.value), value)) {
            qCWarning(lcSceneDescV2Qml, "Skipping a key of '%s': its value has no QML representation",
                      group.targetProperty().constData());
            continue;
        }
        QStringList parts{ QLatin1StringView("frame: ") + number(key.frame), QLatin1StringView("value: ") + value };
        writeEasing(QStringLiteral("easing"), key.easing, &parts);
        line() << "Keyframe { " << parts.join(QLatin1StringView("; ")) << " }\n";
    }
}

bool Writer::skipProperty(const Object &object, const Property &property) const
{
    const QByteArray name = property.name();
    // The object's own name is written with its id.
    if (name == "objectName" && !object.objectName().isEmpty())
        return true;
    // A group's keys are written from the description; a keyframeSource
    // would load keys on top of them.
    if (name == "keyframeSource" && dynamic_cast<const KeyframeGroup *>(&object)
        && static_cast<const KeyframeGroup &>(object).keyCount() > 0) {
        return true;
    }
    // A timeline's animations target the timeline implicitly.
    if (object.ownerListProperty() == "animations" && (name == "target" || name == "property"))
        return true;
    // A timeline driven by the application is enabled by it.
    if (m_options.manualTimelines && object.typeName() == "Timeline" && name == "enabled")
        return true;
    return false;
}

void Writer::writeNode(const Node &node)
{
    const bool isImporter = node.kind() == Object::Kind::Importer;
    const bool is2D = isImporter && node.imports2D();
    if (!isImporter && !isQmlIdentifier(node.typeName())) {
        qCWarning(lcSceneDescV2Qml, "Skipping '%s': '%s' is not a QML type name", node.id().constData(),
                  node.typeName().constData());
        line() << "// skipped a node without a valid type name\n";
        return;
    }
    if (isImporter && !is2D) {
        writeImporterHeader(node);
    } else {
        // A 2D import is a Node holding the item, so its header is a Node's.
        line() << (is2D ? QString(kNodeElement) : QString::fromUtf8(node.typeName())) << " {\n";
        ++m_depth;
    }
    if (const auto it = m_qmlIds.constFind(&node); it != m_qmlIds.cend())
        line() << "id: " << it.value() << '\n';
    if (!node.objectName().isEmpty())
        line() << "objectName: " << quoted(QString::fromUtf8(node.objectName())) << '\n';
    if (isImporter && !is2D && importInfoFor(node, m_options.baseUrl).asLoader) {
        // An asset carried as payloads needs the files it refers to as well.
        const QUrl source = node.importSource();
        if (Component::isPayloadUrl(source)) {
            for (const QString &payload : m_component.payloadFolder(Component::payloadName(source)))
                payloadFileFor(payload);
        }
        if (!node.importOptions().isEmpty() && isAssetSource(source)) {
            qCWarning(lcSceneDescV2Qml, "The import options of '%s' are not exported; RuntimeLoader has none",
                      node.id().constData());
        }
        line() << "source: " << urlToQml(node.importSource()) << '\n';
    }
    writeNodeDeclarations(node);
    const Node *owner = variantsOwner(node);
    writeProperties(node, owner ? QByteArrayLiteral("materials") : QByteArray());
    if (owner)
        line() << "materials: " << variantMaterialsToQml(node, *owner) << '\n';
    writeTemplates(node);
    writeOwnedObjects(node);
    writeChildObjects(node);
    if (is2D) {
        const ImportInfo info = importInfoFor(node, m_options.baseUrl);
        m_out << '\n';
        line() << info.element << " {\n";
        if (info.asLoader) {
            ++m_depth;
            line() << "source: " << urlToQml(node.importSource()) << '\n';
            --m_depth;
        }
        line() << "}\n";
    }
    for (const std::unique_ptr<Node> &child : node.children()) {
        m_out << '\n';
        writeNode(*child);
    }
    --m_depth;
    line() << "}\n";
}

void Writer::writeImporterHeader(const Node &node)
{
    const ImportInfo info = importInfoFor(node, m_options.baseUrl);
    line() << info.element << " {\n";
    ++m_depth;
}

void Writer::writeChildObjects(const Node &node)
{
    // Resources and custom objects are declared inside the document root so
    // their ids are in scope for the whole node tree.
    const bool isDocumentRoot = m_component.roots().size() == 1 && m_component.roots().front() == &node;
    if (!isDocumentRoot)
        return;
    for (const Resource *resource : m_component.resources()) {
        m_out << '\n';
        writeObject(*resource);
    }
    if (!m_options.writeCustomObjects)
        return;
    for (const Object *custom : m_component.customObjects()) {
        m_out << '\n';
        writeObject(*custom);
    }
}

bool Writer::isDocumentRoot(const Node &node) const
{
    return m_component.roots().size() == 1 && m_component.roots().front() == &node;
}

void Writer::writeNodeDeclarations(const Node &node)
{
    // A camera's layers are the ones it renders, not ones it belongs to.
    const QMetaObject *mo = node.metaObject();
    const QString rootId = m_component.roots().size() == 1 ? m_qmlIds.value(m_component.roots().front())
                                                           : QString();
    if (m_options.bindLayersToRoot && !rootId.isEmpty() && !isDocumentRoot(node) && !node.property("layers")
        && mo && mo->inherits(&QQuick3DNode::staticMetaObject)
        && !mo->inherits(&QQuick3DCamera::staticMetaObject)) {
        line() << "layers: " << rootId << ".layers\n";
    }

    const QStringList variants = node.metadata().value(QStringLiteral("materialVariants")).toStringList();
    if (!variants.isEmpty()) {
        QStringList names;
        for (const QString &variant : variants)
            names.append(quoted(variant));
        line() << "property string materialVariant: \"\"\n";
        line() << "readonly property list<string> materialVariants: [" << names.join(QLatin1StringView(", "))
               << "]\n";
    }

    if (m_options.manualTimelines && isDocumentRoot(node)) {
        QStringList entries;
        QStringList ids;
        for (const Resource *resource : m_component.resources()) {
            const QString id = m_qmlIds.value(resource);
            if (resource->typeName() != "Timeline" || id.isEmpty())
                continue;
            const QString name = resource->objectName().isEmpty() ? id : QString::fromUtf8(resource->objectName());
            entries.append(quoted(name) + QLatin1StringView(": ") + id);
            ids.append(id);
        }
        if (!ids.isEmpty()) {
            line() << "property var timelineMap: ({ " << entries.join(QLatin1StringView(", ")) << " })\n";
            line() << "property var timelineList: [" << ids.join(QLatin1StringView(", ")) << "]\n";
        }
    }
}

// The nearest node declaring the variants a model's variant materials
// select from.
const Node *Writer::variantsOwner(const Node &model) const
{
    if (model.metadata().value(QStringLiteral("variantMaterials")).toMap().isEmpty())
        return nullptr;
    for (const Node *node = model.parent(); node; node = node->parent()) {
        if (!node->metadata().value(QStringLiteral("materialVariants")).toStringList().isEmpty())
            return m_qmlIds.contains(node) ? node : nullptr;
    }
    return nullptr;
}

QString Writer::referencesToQml(const QStringList &ids) const
{
    QStringList refs;
    for (const QString &id : ids) {
        const QString ref = referenceToQml(id.toUtf8());
        if (ref != QLatin1StringView("null"))
            refs.append(ref);
    }
    return u'[' + refs.join(QLatin1StringView(", ")) + u']';
}

// A ternary chain over the owner's variants, ending in the model's own
// materials for any other name.
QString Writer::variantMaterialsToQml(const Node &model, const Node &owner) const
{
    const QString ownerId = m_qmlIds.value(&owner);
    const QVariantMap materials = model.metadata().value(QStringLiteral("variantMaterials")).toMap();
    QString expression;
    for (const QString &variant : owner.metadata().value(QStringLiteral("materialVariants")).toStringList()) {
        if (const auto it = materials.constFind(variant); it != materials.cend()) {
            expression += ownerId + QLatin1StringView(".materialVariant === ") + quoted(variant)
                    + QLatin1StringView(" ? ") + referencesToQml(it.value().toStringList())
                    + QLatin1StringView(" : ");
        }
    }
    QStringList defaults;
    if (const Property *property = model.property("materials")) {
        for (const QByteArray &id : property->value().value<QByteArrayList>())
            defaults.append(QString::fromUtf8(id));
    }
    return expression + referencesToQml(defaults);
}

bool Writer::isDefaultValue(const Object &object, const Property &property) const
{
    if (property.flags() & (Property::IsObjectRef | Property::IsObjectRefList))
        return false;
    const QByteArray key = object.module() + ' ' + object.typeName();
    auto it = m_defaults.find(key);
    if (it == m_defaults.end()) {
        QVariantMap defaults;
        if (const std::unique_ptr<QObject> instance { Factory::create(object.typeName(), nullptr, object.module()) }) {
            const QMetaObject *mo = instance->metaObject();
            for (int i = 0; i < mo->propertyCount(); ++i) {
                const QMetaProperty mp = mo->property(i);
                if (mp.isReadable())
                    defaults.insert(QString::fromLatin1(mp.name()), mp.read(instance.get()));
            }
        }
        it = m_defaults.insert(key, defaults);
    }
    const QVariant defaultValue = it->value(QString::fromUtf8(property.name()));
    const QVariant &value = property.value();
    if (!defaultValue.isValid() || !value.isValid())
        return false;
    if (property.flags().testFlag(Property::IsEnumFlag)
        || (defaultValue.metaType().flags() & (QMetaType::IsEnumeration | QMetaType::IsUnsignedEnumeration))) {
        bool valueOk = false;
        bool defaultOk = false;
        return value.toInt(&valueOk) == defaultValue.toInt(&defaultOk) && valueOk && defaultOk;
    }
    if (value.metaType() == defaultValue.metaType())
        return value == defaultValue;
    QVariant converted = value;
    return converted.convert(defaultValue.metaType()) && converted == defaultValue;
}

void Writer::writeValue(const Property &property, const QString &text)
{
    using Components = QmlExportOptions::ValueComponents;
    const QVariant &value = property.value();
    QList<std::pair<QLatin1StringView, QString>> components;
    if (m_options.valueComponents != Components::Whole
        && !(property.flags() & (Property::IsObjectRef | Property::IsObjectRefList))) {
        switch (value.metaType().id()) {
        case QMetaType::QVector2D: {
            const QVector2D v = value.value<QVector2D>();
            components = { { "x"_L1, number(v.x()) }, { "y"_L1, number(v.y()) } };
            break;
        }
        case QMetaType::QVector3D: {
            const QVector3D v = value.value<QVector3D>();
            components = { { "x"_L1, number(v.x()) }, { "y"_L1, number(v.y()) }, { "z"_L1, number(v.z()) } };
            break;
        }
        case QMetaType::QVector4D: {
            const QVector4D v = value.value<QVector4D>();
            components = { { "x"_L1, number(v.x()) }, { "y"_L1, number(v.y()) }, { "z"_L1, number(v.z()) },
                           { "w"_L1, number(v.w()) } };
            break;
        }
        case QMetaType::QQuaternion:
            if (m_options.valueComponents == Components::Expanded) {
                const QQuaternion q = value.value<QQuaternion>();
                components = { { "x"_L1, number(q.x()) }, { "y"_L1, number(q.y()) }, { "z"_L1, number(q.z()) },
                               { "scalar"_L1, number(q.scalar()) } };
            }
            break;
        default:
            break;
        }
    }
    if (components.isEmpty()) {
        line() << property.name() << ": " << text << '\n';
        return;
    }
    for (const auto &[component, componentValue] : std::as_const(components))
        line() << property.name() << '.' << component << ": " << componentValue << '\n';
}

// The QML type of a property the object declares itself
QString Writer::declaredType(const Property &property) const
{
    if (property.flags().testFlag(Property::IsObjectRef)) {
        const Object *target = m_component.objectById(property.value().toByteArray());
        if (!target)
            return QStringLiteral("QtObject");
        // An imported object is of its document's type, if it has one.
        if (target->kind() == Object::Kind::Importer || target->kind() == Object::Kind::ResourceImporter) {
            const ImportInfo info = importInfoFor(*target, m_options.baseUrl);
            return info.asLoader ? QStringLiteral("QtObject") : info.element;
        }
        return QString::fromUtf8(target->typeName());
    }
    if (property.flags().testFlag(Property::IsObjectRefList))
        return QStringLiteral("list<QtObject>");
    if (property.flags().testFlag(Property::IsEnumFlag))
        return QStringLiteral("int");
    if (property.flags().testFlag(Property::IsUrl))
        return QStringLiteral("url");
    switch (property.value().metaType().id()) {
    case QMetaType::Bool:
        return QStringLiteral("bool");
    case QMetaType::Int:
    case QMetaType::Short:
    case QMetaType::Long:
    case QMetaType::LongLong:
    case QMetaType::UInt:
    case QMetaType::UShort:
    case QMetaType::ULong:
    case QMetaType::ULongLong:
        return QStringLiteral("int");
    case QMetaType::Float:
    case QMetaType::Double:
        return QStringLiteral("real");
    case QMetaType::QString:
    case QMetaType::QByteArray:
        return QStringLiteral("string");
    case QMetaType::QUrl:
        return QStringLiteral("url");
    case QMetaType::QColor:
        return QStringLiteral("color");
    case QMetaType::QVector2D:
        return QStringLiteral("vector2d");
    case QMetaType::QVector3D:
        return QStringLiteral("vector3d");
    case QMetaType::QVector4D:
        return QStringLiteral("vector4d");
    case QMetaType::QQuaternion:
        return QStringLiteral("quaternion");
    case QMetaType::QMatrix4x4:
        return QStringLiteral("matrix4x4");
    case QMetaType::QSize:
    case QMetaType::QSizeF:
        return QStringLiteral("size");
    case QMetaType::QPoint:
    case QMetaType::QPointF:
        return QStringLiteral("point");
    case QMetaType::QRect:
    case QMetaType::QRectF:
        return QStringLiteral("rect");
    case QMetaType::QFont:
        return QStringLiteral("font");
    default:
        return QStringLiteral("var");
    }
}

void Writer::writeProperties(const Object &object, const QByteArray &skip)
{
    // A declared property the type already has (a uniform named like one of
    // CustomMaterial's own, say) is the type's: the live object assigns it,
    // and redeclaring it would make the QML differ from that.
    const QMetaObject *mo = object.metaObject();
    const auto declares = [mo](const Property &property) {
        return property.flags().testFlag(Property::IsDeclared)
                && !(mo && mo->indexOfProperty(property.name().constData()) >= 0);
    };

    // Declarations first, as is usual in QML
    for (const Property &property : object.properties()) {
        if (!declares(property) || property.name() == skip)
            continue;
        if (!isQmlPropertyName(property.name())) {
            qCWarning(lcSceneDescV2Qml, "Skipping declared property '%s' on '%s': not a QML property name",
                      property.name().constData(), object.id().constData());
            continue;
        }
        QString value;
        if (!valueToQml(object, property, value)) {
            qCWarning(lcSceneDescV2Qml, "Skipping declared property '%s' on '%s': no QML representation",
                      property.name().constData(), object.id().constData());
            continue;
        }
        line() << "property " << declaredType(property) << ' ' << property.name() << ": " << value << '\n';
    }

    for (const Property &property : object.properties()) {
        if (property.name() == skip || declares(property))
            continue;
        if (!isDottedQmlIdentifier(property.name())) {
            qCWarning(lcSceneDescV2Qml, "Skipping property '%s' on '%s': not a property name",
                      property.name().constData(), object.id().constData());
            continue;
        }
        // When the type is known, drop what QML could not assign: properties
        // the type does not have, and read-only ones (a description can carry
        // both, e.g. mirrored from a live object). List properties are assigned
        // through QQmlListProperty and report as non-writable, so they pass.
        if (mo) {
            const int index = mo->indexOfProperty(property.name().constData());
            if (index < 0) {
                qCWarning(lcSceneDescV2Qml, "Skipping unknown property '%s' on %s '%s'",
                          property.name().constData(), object.typeName().constData(),
                          object.id().constData());
                continue;
            }
            const QMetaProperty mp = mo->property(index);
            const bool isList = property.flags().testFlag(Property::IsObjectRefList)
                    || QByteArrayView(mp.typeName()).startsWith("QQmlListProperty");
            if (!isList && !mp.isWritable()) {
                qCWarning(lcSceneDescV2Qml, "Skipping read-only property '%s' on '%s'",
                          property.name().constData(), object.id().constData());
                continue;
            }
        }
        if (skipProperty(object, property))
            continue;
        if (m_options.omitDefaultValues && isDefaultValue(object, property))
            continue;
        if (property.value().metaType().id() == QMetaType::QEasingCurve) {
            // A grouped property: one line per parameter.
            writeEasing(QString::fromUtf8(property.name()), property.value().value<QEasingCurve>());
            continue;
        }
        QString value;
        if (!valueToQml(object, property, value)) {
            qCDebug(lcSceneDescV2Qml, "Skipping property '%s' on '%s': no QML representation",
                    property.name().constData(), object.id().constData());
            continue;
        }
        writeValue(property, value);
    }
}

QString Writer::referenceToQml(const QByteArray &id) const
{
    if (id.isEmpty())
        return QStringLiteral("null");
    const Object *target = m_component.objectById(id);
    if (!target)
        return QStringLiteral("null");
    const auto it = m_qmlIds.constFind(target);
    return it != m_qmlIds.cend() ? it.value() : QStringLiteral("null");
}

// Writes a payload to its name under the export directory, once per export.
// Returns the relative path, or an empty string when it cannot be written.
QString Writer::payloadFileFor(const QString &name) const
{
    if (const auto it = m_payloadFiles.constFind(name); it != m_payloadFiles.cend())
        return it.value();
    QString relative;
    if (!m_component.hasPayload(name)) {
        qCWarning(lcSceneDescV2Qml, "The document has no payload '%s'", qPrintable(name));
    } else if (!m_options.baseUrl.isLocalFile()) {
        qCWarning(lcSceneDescV2Qml, "Payload '%s' needs a local baseUrl to be written", qPrintable(name));
    } else {
        const QString path = QDir(m_options.baseUrl.toLocalFile()).filePath(name);
        const QByteArray data = m_component.payload(name);
        QFile file(path);
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !file.open(QIODevice::WriteOnly)
            || file.write(data) != data.size()) {
            qCWarning(lcSceneDescV2Qml, "Cannot write payload file '%s': %s", qPrintable(path),
                      qPrintable(file.errorString()));
        } else {
            relative = name;
            if (m_options.writtenFiles)
                m_options.writtenFiles->append(path);
        }
    }
    m_payloadFiles.insert(name, relative);
    return relative;
}

QString Writer::urlToQml(const QUrl &url) const
{
    if (Component::isPayloadUrl(url)) {
        const QString file = payloadFileFor(Component::payloadName(url));
        return quoted(file.isEmpty() ? url.toString() : file);
    }
    if (url.isLocalFile() && m_options.baseUrl.isLocalFile()) {
        const QDir base(m_options.baseUrl.toLocalFile());
        return quoted(base.relativeFilePath(url.toLocalFile()));
    }
    return quoted(url.toString());
}

bool Writer::enumToQml(const Object &object, const Property &property, QString &out) const
{
    const QVariant &value = property.value();
    bool ok = false;
    const int intValue = value.toInt(&ok);
    if (!ok)
        return false;

    const QMetaObject *mo = object.metaObject();
    const int index = mo ? mo->indexOfProperty(property.name().constData()) : -1;
    if (index < 0) {
        out = QString::number(intValue);
        return true;
    }

    const QMetaProperty mp = mo->property(index);
    if (!mp.isEnumType()) {
        out = QString::number(intValue);
        return true;
    }

    const QMetaEnum me = mp.enumerator();
    const QByteArray keys = me.isFlag() ? me.valueToKeys(intValue) : QByteArray(me.valueToKey(intValue));
    if (keys.isEmpty()) {
        out = QString::number(intValue);
        return true;
    }

    // Scope the keys with the QML element that declares the enum, falling back
    // to the object's own element (enums are inherited in QML). Qt namespace
    // enums are reachable through the Qt object.
    QString scope;
    const QMetaObject *declaring = me.enclosingMetaObject();
    if (declaring == &Qt::staticMetaObject) {
        scope = QStringLiteral("Qt");
    } else if (declaring) {
        const QQmlType type = QQmlMetaType::qmlType(declaring);
        if (type.isValid() && !type.elementName().isEmpty())
            scope = type.elementName();
    }
    if (scope.isEmpty())
        scope = QString::fromUtf8(object.typeName());

    QStringList parts;
    for (const QByteArray &key : keys.split('|'))
        parts.append(scope + u'.' + QString::fromUtf8(key.trimmed()));
    out = parts.join(QLatin1StringView(" | "));
    return true;
}

// Node.layers is an int holding ContentLayer flags. Written with the flag
// names it stays readable, and the aggregates come out as themselves
// (LayerAll, LayerNone). Bits the enum does not name fall back to the number.
static bool layersToQml(int mask, QString &out)
{
    const QMetaObject &mo = QQuick3DContentLayer::staticMetaObject;
    const QMetaEnum me = mo.enumerator(mo.indexOfEnumerator("LayerFlags"));
    const QByteArray keys = me.valueToKeys(mask);
    if (keys.isEmpty()) {
        out = QString::number(mask);
        return true;
    }
    QStringList parts;
    for (const QByteArray &key : keys.split('|'))
        parts.append(QStringLiteral("ContentLayer.") + QString::fromUtf8(key.trimmed()));
    out = parts.join(QLatin1StringView(" | "));
    return true;
}

static bool isNodeLayers(const Object &object, const Property &property)
{
    if (property.name() != QByteArrayView("layers") || property.value().metaType().id() != QMetaType::Int)
        return false;
    const QMetaObject *mo = object.metaObject();
    return mo && mo->inherits(&QQuick3DNode::staticMetaObject);
}

bool Writer::valueToQml(const Object &object, const Property &property, QString &out) const
{
    const QVariant &value = property.value();
    const Property::Flags flags = property.flags();

    if (flags.testFlag(Property::IsObjectRef)) {
        out = referenceToQml(value.toByteArray());
        return true;
    }

    if (flags.testFlag(Property::IsObjectRefList)) {
        QStringList refs;
        for (const QByteArray &id : value.value<QByteArrayList>()) {
            const QString ref = referenceToQml(id);
            if (ref != QLatin1StringView("null"))
                refs.append(ref);
        }
        out = u'[' + refs.join(QLatin1StringView(", ")) + u']';
        return true;
    }

    if (!value.isValid())
        return false;

    if (isNodeLayers(object, property))
        return layersToQml(value.toInt(), out);

    if (flags.testFlag(Property::IsEnumFlag)
        || (value.metaType().flags() & (QMetaType::IsEnumeration | QMetaType::IsUnsignedEnumeration))) {
        return enumToQml(object, property, out);
    }

    if (flags.testFlag(Property::IsUrl) || value.metaType().id() == QMetaType::QUrl) {
        out = urlToQml(value.toUrl());
        return true;
    }

    if (property.name() == "loops" && value.toInt() < 0) {
        // Animation.Infinite, for the animation types that have loops (which
        // read back any negative count as -1).
        for (const QMetaObject *mo = object.metaObject(); mo; mo = mo->superClass()) {
            if (qstrcmp(mo->className(), "QQuickAbstractAnimation") == 0) {
                out = QStringLiteral("Animation.Infinite");
                return true;
            }
        }
    }

    switch (value.metaType().id()) {
    case QMetaType::Bool:
        out = value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
        return true;
    case QMetaType::Int:
    case QMetaType::Short:
    case QMetaType::Long:
    case QMetaType::LongLong:
        out = QString::number(value.toLongLong());
        return true;
    case QMetaType::UInt:
    case QMetaType::UShort:
    case QMetaType::ULong:
    case QMetaType::ULongLong:
        out = QString::number(value.toULongLong());
        return true;
    case QMetaType::Float:
        out = number(value.toFloat());
        return true;
    case QMetaType::Double:
        out = number(value.toDouble());
        return true;
    case QMetaType::QString:
        out = quoted(value.toString());
        return true;
    case QMetaType::QByteArray:
        out = quoted(QString::fromUtf8(value.toByteArray()));
        return true;
    case QMetaType::QColor: {
        // A color literal has 8 bits per channel; finer colors (an asset's
        // linear factors converted to sRGB, say) keep their precision.
        const QColor color = value.value<QColor>();
        if (!color.isValid() || QColor::fromRgba(color.rgba()) == color.toRgb()) {
            out = quoted(color.name(QColor::HexArgb));
        } else {
            out = call(QLatin1StringView("Qt.rgba"), { number(color.redF()), number(color.greenF()),
                                                       number(color.blueF()), number(color.alphaF()) });
        }
        return true;
    }
    case QMetaType::QVector2D: {
        const QVector2D v = value.value<QVector2D>();
        out = call(QLatin1StringView("Qt.vector2d"), { number(v.x()), number(v.y()) });
        return true;
    }
    case QMetaType::QVector3D: {
        const QVector3D v = value.value<QVector3D>();
        out = call(QLatin1StringView("Qt.vector3d"), { number(v.x()), number(v.y()), number(v.z()) });
        return true;
    }
    case QMetaType::QVector4D: {
        const QVector4D v = value.value<QVector4D>();
        out = call(QLatin1StringView("Qt.vector4d"),
                   { number(v.x()), number(v.y()), number(v.z()), number(v.w()) });
        return true;
    }
    case QMetaType::QQuaternion: {
        const QQuaternion q = value.value<QQuaternion>();
        out = call(QLatin1StringView("Qt.quaternion"),
                   { number(q.scalar()), number(q.x()), number(q.y()), number(q.z()) });
        return true;
    }
    case QMetaType::QMatrix4x4: {
        const QMatrix4x4 m = value.value<QMatrix4x4>();
        QStringList args;
        // Qt.matrix4x4() takes the values in row-major order.
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col)
                args.append(number(m(row, col)));
        }
        out = call(QLatin1StringView("Qt.matrix4x4"), args);
        return true;
    }
    case QMetaType::QSize: {
        const QSize s = value.toSize();
        out = call(QLatin1StringView("Qt.size"), { QString::number(s.width()), QString::number(s.height()) });
        return true;
    }
    case QMetaType::QSizeF: {
        const QSizeF s = value.toSizeF();
        out = call(QLatin1StringView("Qt.size"), { number(s.width()), number(s.height()) });
        return true;
    }
    case QMetaType::QPoint: {
        const QPoint p = value.toPoint();
        out = call(QLatin1StringView("Qt.point"), { QString::number(p.x()), QString::number(p.y()) });
        return true;
    }
    case QMetaType::QPointF: {
        const QPointF p = value.toPointF();
        out = call(QLatin1StringView("Qt.point"), { number(p.x()), number(p.y()) });
        return true;
    }
    case QMetaType::QRect: {
        const QRect r = value.toRect();
        out = call(QLatin1StringView("Qt.rect"),
                   { QString::number(r.x()), QString::number(r.y()), QString::number(r.width()),
                     QString::number(r.height()) });
        return true;
    }
    case QMetaType::QRectF: {
        const QRectF r = value.toRectF();
        out = call(QLatin1StringView("Qt.rect"),
                   { number(r.x()), number(r.y()), number(r.width()), number(r.height()) });
        return true;
    }
    case QMetaType::QFont:
        out = fontToQml(value.value<QFont>());
        return true;
    default:
        break;
    }

    // A list of values, such as a ProceduralMesh's positions or indexes: an
    // array of what each element is written as on its own.
    if (value.canConvert<QMetaSequence::Iterable>()) {
        QStringList items;
        for (const QVariant &element : value.value<QMetaSequence::Iterable>()) {
            QString item;
            if (!valueToQml(object, Property(property.name(), element), item))
                return false;
            items.append(item);
        }
        out = u'[' + items.join(QLatin1StringView(", ")) + u']';
        return true;
    }

    // Last resort: anything with a string form is written as a string literal.
    // This matches the CBOR writer's fallback for unknown types.
    if (value.canConvert<QString>()) {
        qCWarning(lcSceneDescV2Qml, "Property '%s' of type '%s' written as a string literal",
                  property.name().constData(), value.metaType().name());
        out = quoted(value.toString());
        return true;
    }
    return false;
}

} // namespace

bool writeQml(const Component &component, QTextStream &stream, const QmlExportOptions &options)
{
    Writer writer(component, stream, options);
    return writer.write();
}

bool writeQml(const Component &component, QIODevice *device, const QmlExportOptions &options)
{
    if (!device)
        return false;
    QTextStream stream(device);
    return writeQml(component, stream, options);
}

QString writeAssetQml(const Component &component, const QString &sourceFile, const QDir &savePath,
                      const QJsonObject &optionsObject, QStringList *generatedFiles)
{
    // Options come wrapped in an "options" object (balsam) or flat, as
    // {"value": ...} objects or plain values.
    QJsonObject options = optionsObject;
    if (const auto it = options.constFind(QLatin1StringView("options")); it != options.constEnd())
        options = it->toObject();
    const auto option = [&options](QLatin1StringView name) {
        const QJsonValue value = options.value(name);
        return (value.isObject() ? value.toObject().value(QLatin1StringView("value")) : value).toBool();
    };

    QmlExportOptions qmlOptions;
    qmlOptions.baseUrl = QUrl::fromLocalFile(savePath.absolutePath() + u'/');
    qmlOptions.writeHeaderComment = false;
    qmlOptions.omitDefaultValues = true;
    qmlOptions.bindLayersToRoot = true;
    qmlOptions.keyframeFileThreshold = option("useBinaryKeyframes"_L1) ? 1 : -1;
    qmlOptions.manualTimelines = option("manualAnimations"_L1);
    if (option("designStudioWorkarounds"_L1))
        qmlOptions.valueComponents = QmlExportOptions::ValueComponents::ExpandedExceptQuaternions;
    else if (option("expandValueComponents"_L1))
        qmlOptions.valueComponents = QmlExportOptions::ValueComponents::Expanded;

    const QString fileName = savePath.absoluteFilePath(
            qmlComponentName(QFileInfo(sourceFile).completeBaseName()) + ".qml"_L1);
    // A failed export leaves what was there before, not a partial file.
    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly))
        return "Could not write to file: "_L1 + fileName;
    if (!writeQml(component, &file, qmlOptions)) {
        file.cancelWriting();
        return "Nothing to write to "_L1 + fileName;
    }
    if (!file.commit())
        return "Could not write to file: "_L1 + fileName;
    if (generatedFiles)
        generatedFiles->append(fileName);
    return QString();
}

QString toQml(const Component &component, const QmlExportOptions &options)
{
    QString result;
    QTextStream stream(&result);
    if (!writeQml(component, stream, options))
        return QString();
    stream.flush();
    return result;
}

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE
