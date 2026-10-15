// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "qssgscenedescv2names_p.h"

#include <QtCore/qregularexpression.h>

QT_BEGIN_NAMESPACE

namespace QSSGSceneDescV2 {

QString qmlId(const QString &name)
{
    QString idCopy = name;
    // If the id starts with a number...
    if (!idCopy.isEmpty() && idCopy.at(0).isNumber())
        idCopy.prepend(QStringLiteral("node"));

    // sometimes first letter is a # (don't replace with underscore)
    if (idCopy.startsWith(QChar::fromLatin1('#')))
        idCopy.remove(0, 1);

    // Replace all the characters other than ascii letters, numbers or underscore to underscores.
    static QRegularExpression regExp(QStringLiteral("\\W"));
    idCopy.replace(regExp, QStringLiteral("_"));

    // first letter of id can not be upper case
    // to make it look nicer, lower-case the initial run of all-upper-case characters
    if (!idCopy.isEmpty() && idCopy[0].isUpper()) {

        int i = 0;
        int len = idCopy.length();
        while (i < len && idCopy[i].isUpper()) {
            idCopy[i] = idCopy[i].toLower();
            ++i;
        }
    }

    // ### qml keywords as names
    static QSet<QByteArray> keywords {
        "x",
        "y",
        "as",
        "do",
        "if",
        "in",
        "on",
        "of",
        "for",
        "get",
        "int",
        "let",
        "new",
        "set",
        "try",
        "var",
        "top",
        "byte",
        "case",
        "char",
        "else",
        "num",
        "from",
        "goto",
        "null",
        "this",
        "true",
        "void",
        "with",
        "clip",
        "item",
        "flow",
        "font",
        "text",
        "left",
        "data",
        "alias",
        "break",
        "state",
        "scale",
        "color",
        "right",
        "catch",
        "class",
        "const",
        "false",
        "float",
        "layer", // Design Studio doesn't like "layer" as an id
        "short",
        "super",
        "throw",
        "while",
        "yield",
        "border",
        "source",
        "delete",
        "double",
        "export",
        "import",
        "native",
        "public",
        "pragma",
        "return",
        "signal",
        "static",
        "switch",
        "throws",
        "bottom",
        "parent",
        "typeof",
        "boolean",
        "opacity",
        "enabled",
        "anchors",
        "padding",
        "default",
        "extends",
        "finally",
        "package",
        "private",
        "abstract",
        "continue",
        "debugger",
        "function",
        "property",
        "readonly",
        "children",
        "volatile",
        "interface",
        "protected",
        "transient",
        "implements",
        "instanceof",
        "synchronized"
    };
    if (keywords.contains(idCopy.toUtf8())) {
        idCopy += QStringLiteral("_");
    }

    // We may have removed all the characters by now
    if (idCopy.isEmpty())
        idCopy = QStringLiteral("node");

    return idCopy;
}

QString qmlComponentName(const QString &name)
{
    if (name.isEmpty())
        return QStringLiteral("Presentation");
    QString result = qmlId(name);
    if (result[0].isLower())
        result[0] = result[0].toUpper();
    return result;
}

QByteArray ImportNames::id(const QString &name)
{
    QByteArray id = qmlId(name).toUtf8();
    if (id.isEmpty())
        id = QByteArrayLiteral("node");
    QByteArray candidate = id;
    for (int n = 1; m_ids.contains(candidate); ++n)
        candidate = id + QByteArray::number(n);
    m_ids.insert(candidate);
    return candidate;
}

static QString payloadStem(const QString &name)
{
    QString stem = name;
    for (QChar &ch : stem) {
        if (!(ch.isLetterOrNumber() && ch.unicode() < 128) && ch != u'_' && ch != u'-' && ch != u'.')
            ch = u'_';
    }
    while (stem.startsWith(u'.'))
        stem.remove(0, 1);
    if (stem.isEmpty())
        stem = QStringLiteral("data");
    return stem;
}

QString payloadFileName(const QString &base, const QString &suffix)
{
    return suffix.isEmpty() ? payloadStem(base) : payloadStem(base) + u'.' + payloadStem(suffix);
}

QString ImportNames::payload(const QString &folder, const QString &base, const QString &extension)
{
    const QString stem = payloadStem(base);
    // The extension comes from the asset too (a format hint, a MIME type)
    const QString suffix = extension.startsWith(u'.') ? extension.sliced(1) : extension;
    const QString cleanExtension = suffix.isEmpty() ? QString() : u'.' + payloadStem(suffix);
    QString name = folder + stem + cleanExtension;
    for (int n = 1; m_payloads.contains(name.toLower()); ++n)
        name = folder + stem + QString::number(n) + cleanExtension;
    m_payloads.insert(name.toLower());
    return name;
}

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE
