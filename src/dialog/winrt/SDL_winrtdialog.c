/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#include "SDL_internal.h"

#include "../SDL_dialog.h"
#include "SDL_winrtdialog.h"

static int winrt_file_dialog_thread(void *ptr)
{
    winrtArgs *args = (winrtArgs *)ptr;
    WINRT_ShowFileOpenPicker(args);
    SDL_free(args);
    return 0;
}

// Only single file selection is supported for now. Filters and other properties are ignored.
void SDL_SYS_ShowFileDialogWithProperties(SDL_FileDialogType type, SDL_DialogFileCallback callback, void *userdata, SDL_PropertiesID props)
{
    winrtArgs *args;
    SDL_Thread *thread;

    if (type != SDL_FILEDIALOG_OPENFILE) {
        SDL_Unsupported();
        callback(userdata, NULL, -1);
        return;
    }

    args = (winrtArgs *)SDL_malloc(sizeof(*args));
    if (args == NULL) {
        callback(userdata, NULL, -1);
        return;
    }

    args->callback = callback;
    args->userdata = userdata;

    thread = SDL_CreateThread(winrt_file_dialog_thread, "SDL_WinRT_BasicPicker", (void *)args);
    if (thread == NULL) {
        SDL_free(args);
        callback(userdata, NULL, -1);
        return;
    }
    SDL_DetachThread(thread);
}
