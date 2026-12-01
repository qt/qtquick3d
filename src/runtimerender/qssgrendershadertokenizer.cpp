// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "qssgrendershadertokenizer_p.h"

QT_BEGIN_NAMESPACE

void QSSGShaderTokenizer::initialize(const char *input)
{
    stream = input;
    pos = input;
    identifier = input;
}

QSSGShaderTokenizer::Token QSSGShaderTokenizer::next()
{
    while (*pos) {
        char c = *pos++;
        switch (c) {
        case '/':
            if (*pos == '/') {
                // '//' comment
                ++pos;
                while (*pos && *pos != '\n') ++pos;
                return Token_Comment;
            } else if (*pos == '*') {
                // /* */ comment
                ++pos;
                while (*pos && (*pos != '*' || pos[1] != '/')) ++pos;
                if (*pos) pos += 2;
                return Token_Comment;
            }
            return Token_Unspecified;

        case ';': return Token_SemiColon;
        case '{': return Token_OpenBrace;
        case '}': return Token_CloseBrace;
        case '(': return Token_OpenParen;
        case ')': return Token_CloseParen;
        case '[': return Token_OpenBraket;
        case ']': return Token_CloseBraket;

        case ' ':
        case '\t':
        case '\n':
        case '\r':
        case '\f':
        case '\v': break;
        default:
            // Identifier...
            if ((c >= 'a' && c <= 'z' ) || (c >= 'A' && c <= 'Z' ) || c == '_') {
                identifier = pos - 1;
                while (*pos && ((*pos >= 'a' && *pos <= 'z')
                                     || (*pos >= 'A' && *pos <= 'Z')
                                     || *pos == '_'
                                     || (*pos >= '0' && *pos <= '9'))) {
                    ++pos;
                }
                return Token_Identifier;
            } else if (c >= '0' && c <= '9') {
                // Consume suffixes, hex digits and signed exponents too (1.5, 3u,
                // 0x10, 1e-5), so that they are not split into a value and an
                // identifier. In hex, 0x1e-5 is a subtraction.
                identifier = pos - 1;
                const bool hex = c == '0' && (*pos == 'x' || *pos == 'X');
                while (*pos && (*pos == '.' || *pos == '_'
                                || (*pos >= '0' && *pos <= '9')
                                || (*pos >= 'a' && *pos <= 'z')
                                || (*pos >= 'A' && *pos <= 'Z'))) {
                    if (!hex && (*pos == 'e' || *pos == 'E') && (pos[1] == '+' || pos[1] == '-'))
                        ++pos;
                    ++pos;
                }
                return Token_Value;
            } else {
                return Token_Unspecified;
            }
        }
    }

    return Token_EOF;
}

QT_END_NAMESPACE
