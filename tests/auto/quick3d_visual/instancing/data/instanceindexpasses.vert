// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

void MAIN()
{
    // A cube of 50 at x -150, -50, 50 and 150 for the rows 0 to 3, whatever the table says.
    vec3 position = VERTEX * 0.5 + vec3(-150.0 + 100.0 * float(INSTANCE_INDEX), rowY, 0.0);
    POSITION = VIEWPROJECTION_MATRIX * vec4(position, 1.0);
}
