/*
 *  Copyright (C) 2026 Dominic Battré
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "KontaktNkiLoader.h"

#if JUCE_WINDOWS

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <vector>

namespace standalonevst
{

namespace
{

struct ChildHwndCollector
{
    std::vector<HWND> hwnds;
};

BOOL CALLBACK enumChildProc (HWND hwnd, LPARAM lParam)
{
    if (IsWindowVisible (hwnd))
    {
        auto* collector = reinterpret_cast<ChildHwndCollector*> (lParam);
        collector->hwnds.push_back (hwnd);
    }
    return TRUE;
}

IDataObject* createShellDataObjectForFile (const juce::File& file)
{
    const std::wstring widePath = file.getFullPathName().toWideCharPointer();
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW (widePath.c_str());
    if (pidl == nullptr)
        return nullptr;

    PCUITEMID_CHILD childPidl = ILFindLastID (pidl);
    PIDLIST_ABSOLUTE parentPidl = ILClone (pidl);
    IDataObject* dataObject = nullptr;

    if (parentPidl != nullptr)
    {
        ILRemoveLastID (parentPidl);
        SHCreateDataObject (parentPidl, 1, &childPidl, nullptr, IID_PPV_ARGS (&dataObject));
        ILFree (parentPidl);
    }

    ILFree (pidl);
    return dataObject;
}

bool tryOleDropOnHwnd (HWND hwnd, const juce::File& nkiFile, POINT screenCenter)
{
    auto* dropTarget = static_cast<IDropTarget*> (GetPropW (hwnd, L"OleDropTargetInterface"));
    if (dropTarget == nullptr)
        return false;

    IDataObject* dataObj = createShellDataObjectForFile (nkiFile);
    if (dataObj == nullptr)
        return false;

    POINTL ptl { screenCenter.x, screenCenter.y };
    DWORD effect = DROPEFFECT_COPY | DROPEFFECT_LINK;
    const HRESULT enterHr = dropTarget->DragEnter (dataObj, MK_LBUTTON, ptl, &effect);

    bool dropped = false;
    if (SUCCEEDED (enterHr) && effect != DROPEFFECT_NONE)
    {
        DWORD dropEffect = effect;
        dropTarget->Drop (dataObj, MK_LBUTTON, ptl, &dropEffect);
        dropped = true;
    }
    else
    {
        dropTarget->DragLeave();
    }

    dataObj->Release();
    return dropped;
}

bool tryWmDropFilesOnHwnd (HWND hwnd, const juce::File& nkiFile, POINT clientCenter)
{
    const auto exStyle = GetWindowLongPtrW (hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_ACCEPTFILES) == 0)
        return false;

    const std::wstring widePath = nkiFile.getFullPathName().toWideCharPointer();
    const size_t pathBytes = (widePath.size() + 2) * sizeof (wchar_t);  // double null-terminated
    const size_t totalBytes = sizeof (DROPFILES) + pathBytes;

    HGLOBAL hMem = GlobalAlloc (GHND, totalBytes);
    if (hMem == nullptr)
        return false;

    auto* df = static_cast<DROPFILES*> (GlobalLock (hMem));
    if (df == nullptr)
    {
        GlobalFree (hMem);
        return false;
    }

    df->pFiles = sizeof (DROPFILES);
    df->pt = clientCenter;
    df->fNC = FALSE;
    df->fWide = TRUE;

    auto* dest = reinterpret_cast<wchar_t*> (reinterpret_cast<BYTE*> (df) + sizeof (DROPFILES));
    std::memcpy (dest, widePath.c_str(), (widePath.size() + 1) * sizeof (wchar_t));
    dest[widePath.size() + 1] = L'\0';

    GlobalUnlock (hMem);

    if (! PostMessageW (hwnd, WM_DROPFILES, reinterpret_cast<WPARAM> (hMem), 0))
    {
        GlobalFree (hMem);
        return false;
    }

    return true;
}

}  // namespace

void KontaktNkiLoader::startLoading (juce::Component* editorComponent,
                                     const juce::File& nkiFile,
                                     CompletionCallback onComplete)
{
    cancel();

    targetEditor = editorComponent;
    pendingNkiFile = nkiFile;
    completionCallback = std::move (onComplete);
    attemptsRemaining = 35;

    startTimer (600);
}

void KontaktNkiLoader::cancel()
{
    stopTimer();
    targetEditor = nullptr;
    pendingNkiFile = juce::File();
    completionCallback = nullptr;
    attemptsRemaining = 0;
}

void KontaktNkiLoader::timerCallback()
{
    // Stop timer before attempting the drop so large Kontakt libraries that
    // pump a nested modal progress loop cannot re-enter timerCallback().
    stopTimer();

    if (isDropping)
        return;

    if (targetEditor == nullptr || ! pendingNkiFile.existsAsFile())
    {
        auto cb = std::move (completionCallback);
        cancel();
        if (cb)
            cb (false, "Kontakt editor closed before NKI could be loaded.");
        return;
    }

    const juce::ScopedValueSetter<bool> dropGuard (isDropping, true);

    if (trySyntheticDrop (targetEditor.getComponent(), pendingNkiFile))
    {
        auto cb = std::move (completionCallback);
        cancel();
        if (cb)
            cb (true, {});
        return;
    }

    --attemptsRemaining;
    if (attemptsRemaining <= 0)
    {
        auto cb = std::move (completionCallback);
        cancel();
        if (cb)
            cb (false, "Timed out waiting for Kontakt to accept the .nki drag-and-drop.");
        return;
    }

    startTimer (300);
}

bool KontaktNkiLoader::trySyntheticDrop (juce::Component* editorComponent,
                                         const juce::File& nkiFile)
{
    if (editorComponent == nullptr || ! editorComponent->isShowing())
        return false;

    auto* peer = editorComponent->getPeer();
    if (peer == nullptr)
        return false;

    HWND rootHwnd = static_cast<HWND> (peer->getNativeHandle());
    if (rootHwnd == nullptr || ! IsWindowVisible (rootHwnd))
        return false;

    const auto editorScreen = editorComponent->getScreenBounds();
    const double scale = peer->getPlatformScaleFactor();
    const RECT editorRect {
        static_cast<LONG> (std::round (editorScreen.getX() * scale)),
        static_cast<LONG> (std::round (editorScreen.getY() * scale)),
        static_cast<LONG> (std::round (editorScreen.getRight() * scale)),
        static_cast<LONG> (std::round (editorScreen.getBottom() * scale))
    };

    ChildHwndCollector collector;
    EnumChildWindows (rootHwnd, enumChildProc, reinterpret_cast<LPARAM> (&collector));

    // Test deepest child windows first (reverse order of EnumChildWindows).
    for (auto it = collector.hwnds.rbegin(); it != collector.hwnds.rend(); ++it)
    {
        HWND child = *it;
        RECT childRect {};
        if (! GetWindowRect (child, &childRect))
            continue;

        const LONG cx = (childRect.left + childRect.right) / 2;
        const LONG cy = (childRect.top + childRect.bottom) / 2;
        if (cx < editorRect.left || cx > editorRect.right
            || cy < editorRect.top || cy > editorRect.bottom)
        {
            continue;
        }

        const POINT screenCenter { cx, cy };
        if (tryOleDropOnHwnd (child, nkiFile, screenCenter))
            return true;

        POINT clientCenter = screenCenter;
        ScreenToClient (child, &clientCenter);
        if (tryWmDropFilesOnHwnd (child, nkiFile, clientCenter))
            return true;
    }

    return false;
}

}  // namespace standalonevst

#endif
