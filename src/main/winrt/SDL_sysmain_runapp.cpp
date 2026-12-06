/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2024 Sam Lantinga <slouken@libsdl.org>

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

#include "../../core/winrt/SDL_winrtapp_common.h"
#include "../../core/winrt/SDL_winrtapp_direct3d.h"
#include "../../core/winrt/SDL_winrtapp_xaml.h"

#include <wrl.h>

extern "C"
int SDL_RunApp(int argc, char **argv, SDL_main_func mainFunction, void * xamlBackgroundPanel)
{
    if (xamlBackgroundPanel) {
        // Copy argv since main() may run after SDL_RunApp() returns.
        // Use HeapAlloc() since the SDL allocator can change.
        char **xaml_argv = NULL;
        if (argv) {
            size_t argdata_size = 0;
            for (int i = 0; i < argc; ++i) {
                argdata_size += SDL_strlen(argv[i]) + 1;
            }

            xaml_argv = (char **)HeapAlloc(GetProcessHeap(), 0, (argc + 1) * sizeof(*argv) + argdata_size);
            if (!xaml_argv) {
                SDL_OutOfMemory();
                return -1;
            }

            char *argdata = (char *)(xaml_argv + argc + 1);
            for (int i = 0; i < argc; ++i) {
                const size_t len = SDL_strlen(argv[i]) + 1;
                SDL_memcpy(argdata, argv[i], len);
                xaml_argv[i] = argdata;
                argdata += len;
            }
            xaml_argv[argc] = NULL;
        }

        if (!SDL_WinRTInitXAMLApp(mainFunction, xamlBackgroundPanel)) {
            if (xaml_argv) {
                HeapFree(GetProcessHeap(), 0, xaml_argv);
            }
            return -1;
        }

        // The XAML app thread isn't started until after we return.
        WINRT_SDLAppArgc = argc;
        WINRT_SDLAppArgv = xaml_argv;
    } else {
        if (FAILED(Windows::Foundation::Initialize(RO_INIT_MULTITHREADED))) {
            return -1;
        }

        WINRT_SDLAppArgc = argc;
        WINRT_SDLAppArgv = argv;
        if (!SDL_WinRTInitNonXAMLApp(mainFunction)) {
            return -1;
        }
    }
    return 0;
}

