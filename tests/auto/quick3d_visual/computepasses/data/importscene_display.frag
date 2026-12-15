// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Shows the bits in mark[slot]: black for none, red for bit 1, green for
// bit 2, yellow for both.
STORAGE_BUFFER(marks, volatile readonly) {
    uint mark[];
}

void MAIN()
{
    uint m = mark[slot];
    FRAGCOLOR = vec4((m & 1u) != 0u ? 1.0 : 0.0, (m & 2u) != 0u ? 1.0 : 0.0, 0.0, 1.0);
}
