// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <QtQuick3DRuntimeRender/private/qssgrendershadertokenizer_p.h>

using Token = QSSGShaderTokenizer::Token;

// Short aliases for the enumerators (an unscoped enum nested in the class, so the
// values live in the QSSGShaderTokenizer scope, not under Token).
static constexpr Token Comment = QSSGShaderTokenizer::Token_Comment;
static constexpr Token OpenBrace = QSSGShaderTokenizer::Token_OpenBrace;
static constexpr Token CloseBrace = QSSGShaderTokenizer::Token_CloseBrace;
static constexpr Token OpenParen = QSSGShaderTokenizer::Token_OpenParen;
static constexpr Token CloseParen = QSSGShaderTokenizer::Token_CloseParen;
static constexpr Token SemiColon = QSSGShaderTokenizer::Token_SemiColon;
static constexpr Token Identifier = QSSGShaderTokenizer::Token_Identifier;
static constexpr Token OpenBraket = QSSGShaderTokenizer::Token_OpenBraket;
static constexpr Token CloseBraket = QSSGShaderTokenizer::Token_CloseBraket;
static constexpr Token Value = QSSGShaderTokenizer::Token_Value;
static constexpr Token Unspecified = QSSGShaderTokenizer::Token_Unspecified;

class tst_ShaderTokenizer : public QObject
{
    Q_OBJECT

private:
    struct Lexed {
        Token token;
        QByteArray text; // The matched text, for Token_Identifier and Token_Value only.
    };

    static QList<Lexed> lex(const char *src)
    {
        QSSGShaderTokenizer tok;
        tok.initialize(src);
        QList<Lexed> out;
        for (Token t = tok.next(); t != QSSGShaderTokenizer::Token_EOF; t = tok.next()) {
            QByteArray text;
            if (t == QSSGShaderTokenizer::Token_Identifier || t == QSSGShaderTokenizer::Token_Value)
                text = QByteArray(tok.identifier, tok.pos - tok.identifier);
            out.push_back({ t, text });
        }
        return out;
    }

    static QList<Token> kinds(const char *src)
    {
        QList<Token> out;
        const QList<Lexed> lexed = lex(src);
        out.reserve(lexed.size());
        for (const Lexed &l : lexed)
            out.push_back(l.token);
        return out;
    }

private slots:
    void empty();
    void punctuation();
    void identifiers();
    void identifierBoundaries();
    void identifierText();
    void lineComment();
    void blockComment();
    void braceInsideComment();
    void unterminatedBlockComment();
    void operatorsAreUnspecified();
    void numericLiterals_data();
    void numericLiterals();
    void numericLiteralInExpression();
    void hexMinusIsNotAnExponent();
    void whitespaceIsSkipped();
    void preprocessorLinesAreNotSkipped();
};

void tst_ShaderTokenizer::empty()
{
    QCOMPARE(kinds(""), QList<Token>{});
}

void tst_ShaderTokenizer::punctuation()
{
    QCOMPARE(kinds("(){}[];"),
             (QList<Token>{ OpenParen, CloseParen, OpenBrace, CloseBrace, OpenBraket, CloseBraket, SemiColon }));
}

void tst_ShaderTokenizer::identifiers()
{
    QCOMPARE(kinds("foo bar_baz qux123"),
             (QList<Token>{ Identifier, Identifier, Identifier }));
}

void tst_ShaderTokenizer::identifierBoundaries()
{
    // Underscores and digits are part of an identifier; a dot is not.
    QCOMPARE(kinds("foo_bar"), (QList<Token>{ Identifier }));
    QCOMPARE(kinds("foo.bar"), (QList<Token>{ Identifier, Unspecified, Identifier }));

    // Adjacent punctuation terminates the identifier.
    QCOMPARE(kinds("MAIN()"), (QList<Token>{ Identifier, OpenParen, CloseParen }));
}

void tst_ShaderTokenizer::identifierText()
{
    const QList<Lexed> lexed = lex("foo + barBaz123");
    QCOMPARE(lexed.size(), 3);
    QCOMPARE(lexed.at(0).token, Identifier);
    QCOMPARE(lexed.at(0).text, QByteArray("foo"));
    QCOMPARE(lexed.at(1).token, Unspecified); // '+'
    QCOMPARE(lexed.at(2).token, Identifier);
    QCOMPARE(lexed.at(2).text, QByteArray("barBaz123"));
}

void tst_ShaderTokenizer::lineComment()
{
    QCOMPARE(kinds("a // comment with ; and }\nb"),
             (QList<Token>{ Identifier, Comment, Identifier }));
}

void tst_ShaderTokenizer::blockComment()
{
    QCOMPARE(kinds("a /* multi\nline */ b"),
             (QList<Token>{ Identifier, Comment, Identifier }));
}

void tst_ShaderTokenizer::braceInsideComment()
{
    // Braces, parens and semicolons inside comments must not be tokenized as such.
    const QList<Token> result = kinds("{ /* } ; ) */ }");
    QCOMPARE(result, (QList<Token>{ OpenBrace, Comment, CloseBrace }));
}

void tst_ShaderTokenizer::unterminatedBlockComment()
{
    // An unterminated block comment consumes the rest of the input.
    QCOMPARE(kinds("a /* never closed"),
             (QList<Token>{ Identifier, Comment }));
}

void tst_ShaderTokenizer::operatorsAreUnspecified()
{
    QCOMPARE(kinds("a + b * c, d = e"),
             (QList<Token>{ Identifier, Unspecified, Identifier, Unspecified, Identifier,
                            Unspecified, Identifier, Unspecified, Identifier }));
}

void tst_ShaderTokenizer::numericLiterals_data()
{
    QTest::addColumn<QByteArray>("source");
    QTest::addColumn<QByteArray>("value");

    QTest::newRow("decimal") << QByteArray("42") << QByteArray("42");
    QTest::newRow("unsigned") << QByteArray("3u") << QByteArray("3u");
    QTest::newRow("float") << QByteArray("1.5") << QByteArray("1.5");
    QTest::newRow("floatSuffix") << QByteArray("2.0f") << QByteArray("2.0f");
    QTest::newRow("exponent") << QByteArray("1e5") << QByteArray("1e5");
    QTest::newRow("negativeExponent") << QByteArray("1e-5") << QByteArray("1e-5");
    QTest::newRow("positiveExponentSuffix") << QByteArray("1.5E+3f") << QByteArray("1.5E+3f");
    QTest::newRow("hex") << QByteArray("0xFF") << QByteArray("0xFF");
}

void tst_ShaderTokenizer::numericLiterals()
{
    // A literal is one Token_Value, so its suffix or hex digits do not show up
    // as an identifier.
    QFETCH(QByteArray, source);
    QFETCH(QByteArray, value);

    const QList<Lexed> lexed = lex(source.constData());
    QCOMPARE(lexed.size(), 1);
    QCOMPARE(lexed.at(0).token, Value);
    QCOMPARE(lexed.at(0).text, value);
}

void tst_ShaderTokenizer::numericLiteralInExpression()
{
    const QList<Lexed> lexed = lex("x[2]*0x10u;");
    QCOMPARE(lexed.size(), 7);
    QCOMPARE(lexed.at(0).token, Identifier);
    QCOMPARE(lexed.at(1).token, OpenBraket);
    QCOMPARE(lexed.at(2).token, Value);
    QCOMPARE(lexed.at(2).text, QByteArray("2"));
    QCOMPARE(lexed.at(3).token, CloseBraket);
    QCOMPARE(lexed.at(4).token, Unspecified); // '*'
    QCOMPARE(lexed.at(5).token, Value);
    QCOMPARE(lexed.at(5).text, QByteArray("0x10u"));
    QCOMPARE(lexed.at(6).token, SemiColon);
}

void tst_ShaderTokenizer::hexMinusIsNotAnExponent()
{
    const QList<Lexed> lexed = lex("0x1e-5");
    QCOMPARE(lexed.size(), 3);
    QCOMPARE(lexed.at(0).text, QByteArray("0x1e"));
    QCOMPARE(lexed.at(1).token, Unspecified); // '-'
    QCOMPARE(lexed.at(2).text, QByteArray("5"));
}

void tst_ShaderTokenizer::whitespaceIsSkipped()
{
    QCOMPARE(kinds(" a\tb\nc\r\nd\fe\vf "),
             (QList<Token>{ Identifier, Identifier, Identifier, Identifier, Identifier, Identifier }));
}

void tst_ShaderTokenizer::preprocessorLinesAreNotSkipped()
{
    // Unlike a real GLSL lexer, this tokenizer does not special-case '#': preprocessor
    // lines are tokenized like any other text, so the identifiers on them are still seen.
    QCOMPARE(kinds("#define FOO bar"),
             (QList<Token>{ Unspecified, Identifier, Identifier, Identifier }));
}

QTEST_APPLESS_MAIN(tst_ShaderTokenizer)

#include "tst_shadertokenizer.moc"
