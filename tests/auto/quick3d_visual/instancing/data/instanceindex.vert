// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

VARYING vec3 vColor;

void MAIN()
{
    // Red, green, blue and white for the rows 0 to 3 of the instance table.
    int row = INSTANCE_INDEX;
    vColor = vec3(row == 0 || row == 3 ? 1.0 : 0.0,
                  row == 1 || row == 3 ? 1.0 : 0.0,
                  row == 2 || row == 3 ? 1.0 : 0.0);
    POSITION = INSTANCE_MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
