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

#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.UI.Core.h>

#include "SDL_winrtdialog.h"

using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Storage;
using namespace winrt::Windows::Storage::Pickers;
using namespace winrt::Windows::UI::Core;

void WINRT_ShowFileOpenPicker(winrtArgs *args)
{
    SDL_AtomicInt complete;
    IAsyncAction dispatched{ nullptr };

    SDL_SetAtomicInt(&complete, 0);

    // Every path below calls this exactly once.
    auto finish = [args, &complete](const char * const *files) {
        args->callback(args->userdata, files, -1);
        SDL_SetAtomicInt(&complete, 1);
    };

    try {
        // The picker has to be created on the UI thread.
        CoreDispatcher dispatcher = CoreApplication::MainView().CoreWindow().Dispatcher();
        dispatched = dispatcher.RunAsync(CoreDispatcherPriority::Normal, [finish]() {
            try {
                FileOpenPicker picker;
                picker.SuggestedStartLocation(PickerLocationId::ComputerFolder);
                picker.FileTypeFilter().Append(L"*");

                picker.PickSingleFileAsync().Completed([finish](IAsyncOperation<StorageFile> const &operation, AsyncStatus status) {
                    if (status != AsyncStatus::Completed) {
                        SDL_SetError("FileOpenPicker::PickSingleFileAsync failed");
                        finish(NULL);
                        return;
                    }
                    StorageFile file{ nullptr };
                    std::string path;
                    try {
                        file = operation.GetResults();
                        if (file) {
                            path = winrt::to_string(file.Path());
                        }
                    } catch (...) {
                        SDL_SetError("FileOpenPicker failed: %s", winrt::to_string(winrt::to_message()).c_str());
                        finish(NULL);
                        return;
                    }
                    if (file) {
                        const char * const results[] = { path.c_str(), NULL };
                        finish(results);
                    } else {
                        // The user canceled the picker.
                        const char * const results[] = { NULL };
                        finish(results);
                    }
                });
            } catch (...) {
                SDL_SetError("FileOpenPicker failed: %s", winrt::to_string(winrt::to_message()).c_str());
                finish(NULL);
            }
        });
    } catch (...) {
        SDL_SetError("Couldn't dispatch FileOpenPicker: %s", winrt::to_string(winrt::to_message()).c_str());
        finish(NULL);
        return;
    }

    while (!SDL_GetAtomicInt(&complete)) {
        // The handler catches all exceptions, so it never ran if dispatch failed.
        const AsyncStatus status = dispatched.Status();
        if (status == AsyncStatus::Canceled || status == AsyncStatus::Error) {
            SDL_SetError("Couldn't dispatch FileOpenPicker");
            finish(NULL);
            break;
        }
        SDL_Delay(100);
    }
}
