// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

void MAIN()
{
    // The odd rows of the instance table are moved up, so that the picture shows that the index
    // is the row in the table, although the instances are drawn level by level.
    VERTEX.y += float(INSTANCE_INDEX % 2) * 70.0;
    POSITION = INSTANCE_MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
