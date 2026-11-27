// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

void MAIN()
{
    // Red where the depth texture has something, black elsewhere.
    vec2 uv = FRAGCOORD.xy / vec2(textureSize(DEPTH_TEXTURE, 0));
    float depth = texture(DEPTH_TEXTURE, uv).r;
    FRAGCOLOR = depth < 1.0 ? vec4(1.0, 0.0, 0.0, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
