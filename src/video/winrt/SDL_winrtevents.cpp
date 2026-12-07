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

#ifdef SDL_VIDEO_DRIVER_WINRT

/*
 * Windows includes:
 */
#include <Windows.h>
using namespace Windows::UI::Core;
using Windows::UI::Core::CoreCursor;

/*
 * SDL includes:
 */
#include "SDL_winrtevents_c.h"
#include "SDL_winrtvideo_cpp.h"
#include "../../core/winrt/SDL_winrtapp_common.h"
#include "../../core/winrt/SDL_winrtapp_direct3d.h"
#include "../../core/winrt/SDL_winrtapp_xaml.h"

extern "C" {
#include "../../thread/SDL_systhread.h"
#include "../SDL_sysvideo.h"
#include "../../events/SDL_events_c.h"
#include "../../main/SDL_main_callbacks.h"
}

// Forward declarations
static void WINRT_YieldXAMLThread();

// Global event management

void WINRT_PumpEvents(void)
{
    if (SDL_WinRTGlobalApp) {
        SDL_WinRTGlobalApp->PumpEvents();
    } else if (WINRT_XAMLWasEnabled) {
        WINRT_YieldXAMLThread();
    }
}

static void CALLBACK WINRT_WakeupCallback(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WAIT wait, TP_WAIT_RESULT result)
{
    WINRT_SendWakeupEvent((SDL_VideoDevice *)context, NULL);
}

void WINRT_InitEvents(SDL_VideoDevice *_this)
{
    SDL_VideoData *data = _this->internal;

    if (!SDL_WinRTGlobalApp) {
        return;
    }

    CoreDispatcher ^ dispatcher = CoreWindow::GetForCurrentThread()->Dispatcher;
    data->dispatcher = reinterpret_cast<IUnknown *>(dispatcher);
    data->dispatcher->AddRef();

    data->wakeup_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_MANUAL_RESET | CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (data->wakeup_timer) {
        data->wakeup_wait = CreateThreadpoolWait(WINRT_WakeupCallback, _this, NULL);
    }
}

void WINRT_QuitEvents(SDL_VideoDevice *_this)
{
    SDL_VideoData *data = _this->internal;

    if (data->wakeup_wait) {
        CloseThreadpoolWait(data->wakeup_wait);
        data->wakeup_wait = NULL;
    }
    if (data->wakeup_timer) {
        CloseHandle(data->wakeup_timer);
        data->wakeup_timer = NULL;
    }
    if (data->dispatcher) {
        data->dispatcher->Release();
        data->dispatcher = NULL;
    }
}

int WINRT_WaitEventTimeout(SDL_VideoDevice *_this, Sint64 timeoutNS)
{
    SDL_VideoData *data = _this->internal;
    int result;

    if (!data->wakeup_wait) {
        // Fall back to polling
        return -1;
    }

    if (timeoutNS >= 0) {
        LARGE_INTEGER due_time;
        due_time.QuadPart = -((LONGLONG)timeoutNS / 100);
        if (!SetWaitableTimerEx(data->wakeup_timer, &due_time, 0, NULL, NULL, NULL, 0)) {
            return -1;
        }
        SetThreadpoolWait(data->wakeup_wait, data->wakeup_timer, NULL);
    }

    // Check for pending events even if the timer expired
    result = SDL_WinRTGlobalApp->WaitForEvents() ? 1 : -1;

    if (timeoutNS >= 0) {
        SetThreadpoolWait(data->wakeup_wait, NULL, NULL);
        WaitForThreadpoolWaitCallbacks(data->wakeup_wait, TRUE);
    }
    return result;
}

void WINRT_SendWakeupEvent(SDL_VideoDevice *_this, SDL_Window *window)
{
    SDL_VideoData *data = _this->internal;

    if (data->dispatcher) {
        CoreDispatcher ^ dispatcher = reinterpret_cast<CoreDispatcher ^>(data->dispatcher);
        dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([]() {}));
    }
}

// XAML Thread management

enum SDL_XAMLAppThreadState
{
    ThreadState_NotLaunched = 0,
    ThreadState_Running,
    ThreadState_Yielding
};

static SDL_XAMLAppThreadState _threadState = ThreadState_NotLaunched;
static SDL_Thread *_XAMLThread = nullptr;
static SDL_Mutex *_mutex = nullptr;
static SDL_Condition *_cond = nullptr;

static void WINRT_YieldXAMLThread()
{
    SDL_LockMutex(_mutex);
    SDL_assert(_threadState == ThreadState_Running);
    _threadState = ThreadState_Yielding;
    SDL_UnlockMutex(_mutex);

    SDL_SignalCondition(_cond);

    SDL_LockMutex(_mutex);
    while (_threadState != ThreadState_Running) {
        SDL_WaitCondition(_cond, _mutex);
    }
    SDL_UnlockMutex(_mutex);
}

static int WINRT_XAMLThreadMain(void *userdata)
{
    const int result = SDL_CallMainFunction(WINRT_SDLAppArgc, WINRT_SDLAppArgv, WINRT_SDLAppEntryPoint);

    // This was allocated by SDL_RunApp()
    if (WINRT_SDLAppArgv) {
        HeapFree(GetProcessHeap(), 0, WINRT_SDLAppArgv);
        WINRT_SDLAppArgv = NULL;
    }
    return result;
}

void WINRT_CycleXAMLThread(void)
{
    switch (_threadState) {
    case ThreadState_NotLaunched:
    {
        _cond = SDL_CreateCondition();

        _mutex = SDL_CreateMutex();
        _threadState = ThreadState_Running;
        _XAMLThread = SDL_CreateThread(WINRT_XAMLThreadMain, "SDL/XAML App Thread", nullptr);

        SDL_LockMutex(_mutex);
        while (_threadState != ThreadState_Yielding) {
            SDL_WaitCondition(_cond, _mutex);
        }
        SDL_UnlockMutex(_mutex);

        break;
    }

    case ThreadState_Running:
    {
        SDL_assert(false);
        break;
    }

    case ThreadState_Yielding:
    {
        SDL_LockMutex(_mutex);
        SDL_assert(_threadState == ThreadState_Yielding);
        _threadState = ThreadState_Running;
        SDL_UnlockMutex(_mutex);

        SDL_SignalCondition(_cond);

        SDL_LockMutex(_mutex);
        while (_threadState != ThreadState_Yielding) {
            SDL_WaitCondition(_cond, _mutex);
        }
        SDL_UnlockMutex(_mutex);
    }
    }
}

#endif // SDL_VIDEO_DRIVER_WINRT
