// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

void MAIN()
{
    FRAGCOLOR = vec4(texture(cube, normalize(vec3(INPUT_UV * 2.0 - 1.0, 1.0))).rgb, 1.0);
}
