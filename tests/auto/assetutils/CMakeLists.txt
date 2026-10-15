# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

add_subdirectory(scenedescv2)
# The assets' animations are QtQuick.Timeline types. The asset importers are
# not tested on Android, as for tst_qquick3dassetimport.
if(TARGET Qt::QuickTimeline AND NOT ANDROID)
    add_subdirectory(scenedescv2import)
endif()
