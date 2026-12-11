#pragma once

#include "../PCH.h"

namespace cdaw::FileAssociation
{
    /** Registers .cdaw files with this exe for the current user, so double-clicking a project opens
        CDAW and the file manager shows the CDAW icon. Windows: HKCU, no admin rights needed. Linux: a
        desktop entry, MIME type and icons under ~/.local/share. (macOS gets it from the app bundle.)

        A build from the build/ folder only claims the association when none exists or the
        registered exe is gone, so a development build doesn't take it from the published one. */
    void registerIfNeeded();
}
