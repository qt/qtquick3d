// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Half-size squares, one per INSTANCE_INDEX, left to right.
//
// This is an unshaded material, so nothing is generated around MAIN() and the
// shader has to write POSITION itself -- assigning VERTEX would have no effect.
void MAIN()
{
    vec3 pos = VERTEX * 0.5;
    pos.x += (float(INSTANCE_INDEX) - 1.0) * 120.0;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(pos, 1.0);
}
