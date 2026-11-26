// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

void MAIN()
{
    // Instances with a custom data x of 1 are drawn 960 units to the left of where they
    // are, so that an instance outside of the view is drawn inside of it unless it is culled.
    vec4 pos = INSTANCE_MODEL_MATRIX * vec4(VERTEX, 1.0);
    pos.x -= INSTANCE_DATA.x * 960.0;
    POSITION = VIEWPROJECTION_MATRIX * pos;
}
