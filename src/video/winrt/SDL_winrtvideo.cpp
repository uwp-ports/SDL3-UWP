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

/* WinRT SDL video driver implementation

   Initial work on this was done by David Ludwig (dludwig@pobox.com), and
   was based off of SDL's "dummy" video driver.
 */

// Standard C++11 includes
#include <sstream>
#include <string>

// Windows includes
#include <agile.h>
#include <dxgi.h>
#include <dxgi1_2.h>
#include <windows.graphics.display.h>
#include <windows.system.display.h>
#include <windows.graphics.display.core.h>
#include <gamingdeviceinformation.h>
using namespace Windows::ApplicationModel::Core;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Display;
using namespace Windows::UI::Core;
using namespace Windows::UI::ViewManagement;

// [re]declare Windows GUIDs locally, to limit the amount of external lib(s) SDL has to link to
static const GUID SDL_IID_IDisplayRequest = { 0xe5732044, 0xf49f, 0x4b60, { 0x8d, 0xd4, 0x5e, 0x7e, 0x3a, 0x63, 0x2a, 0xc0 } };
static const GUID SDL_IID_IDXGIFactory2 = { 0x50c83a1c, 0xe072, 0x4c48, { 0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0 } };

// SDL includes
extern "C" {
#include "../../core/windows/SDL_windows.h"
#include "../../events/SDL_events_c.h"
#include "../../render/SDL_sysrender.h"
#include "../SDL_pixels_c.h"
#include "../SDL_sysvideo.h"
#include "../windows/SDL_windowsopengl.h"
#include "../windows/SDL_windowsopengles.h"
#include "SDL_winrtmessagebox.h"
}

#include "../../core/winrt/SDL_winrtapp_direct3d.h"
#include "../../core/winrt/SDL_winrtapp_xaml.h"
#include "SDL_winrtevents_c.h"
#include "SDL_winrtgamebar_cpp.h"
#include "SDL_winrtmouse_c.h"
#include "SDL_winrtvideo_cpp.h"

// Initialization/Query functions
static bool WINRT_VideoInit(SDL_VideoDevice *_this);
static bool WINRT_InitModes(SDL_VideoDevice *_this);
static bool WINRT_SetDisplayMode(SDL_VideoDevice *_this, SDL_VideoDisplay *display, SDL_DisplayMode *mode);
static void WINRT_VideoQuit(SDL_VideoDevice *_this);

// Window functions
static bool WINRT_CreateWindow(SDL_VideoDevice *_this, SDL_Window *window, SDL_PropertiesID create_props);
static void WINRT_SetWindowSize(SDL_VideoDevice *_this, SDL_Window *window);
static SDL_FullscreenResult WINRT_SetWindowFullscreen(SDL_VideoDevice *_this, SDL_Window *window, SDL_VideoDisplay *display, SDL_FullscreenOp fullscreen);
static void WINRT_DestroyWindow(SDL_VideoDevice *_this, SDL_Window *window);

// Misc functions
static ABI::Windows::System::Display::IDisplayRequest *WINRT_CreateDisplayRequest(SDL_VideoDevice *_this);
extern bool WINRT_SuspendScreenSaver(SDL_VideoDevice *_this);

// SDL-internal globals:
SDL_Window *WINRT_GlobalSDLWindow = NULL;

static int WINRT_CachedOutputWidth;
static int WINRT_CachedOutputHeight;
static bool WINRT_CachedOutputValid;

static void WINRT_GetGamingDeviceMaxResolution(Uint32 *max_w, Uint32 *max_h)
{
    GAMING_DEVICE_MODEL_INFORMATION info;
    SDL_zero(info);
    if (FAILED(GetGamingDeviceModelInformation(&info))) {
        *max_w = 1920;
        *max_h = 1080;
        return;
    }
    if (info.vendorId != GAMING_DEVICE_VENDOR_ID_MICROSOFT) {
        *max_w = 3840;
        *max_h = 2160;
        return;
    }

    *max_w = 1920;
    *max_h = 1080;
    switch (info.deviceId) {
    case GAMING_DEVICE_DEVICE_ID_XBOX_ONE:
    case GAMING_DEVICE_DEVICE_ID_XBOX_ONE_S:
        break;
    // Xbox Series S supports 4K output, but creating a 4K swap chain crashes the app.
    case GAMING_DEVICE_DEVICE_ID_XBOX_SERIES_S:
        *max_w = 2560;
        *max_h = 1440;
        break;
    case GAMING_DEVICE_DEVICE_ID_XBOX_ONE_X:
    case GAMING_DEVICE_DEVICE_ID_XBOX_ONE_X_DEVKIT:
    case GAMING_DEVICE_DEVICE_ID_XBOX_SERIES_X:
    case GAMING_DEVICE_DEVICE_ID_XBOX_SERIES_X_DEVKIT:
        *max_w = 3840;
        *max_h = 2160;
        break;
    default:
        break;
    }
}

static void WINRT_ResolveOutputSize(void)
{
    WINRT_CachedOutputValid = false;

    if (SDL_GetWinRTDeviceFamily() != SDL_WINRT_DEVICEFAMILY_XBOX) {
        return;
    }

    Uint32 max_w = 1920;
    Uint32 max_h = 1080;
    WINRT_GetGamingDeviceMaxResolution(&max_w, &max_h);

    Uint32 display_w = 0;
    Uint32 display_h = 0;

    try {
        Windows::Graphics::Display::Core::HdmiDisplayInformation ^ hdi =
            Windows::Graphics::Display::Core::HdmiDisplayInformation::GetForCurrentView();
        if (hdi != nullptr) {
            Windows::Graphics::Display::Core::HdmiDisplayMode ^ mode = hdi->GetCurrentDisplayMode();
            if (mode != nullptr) {
                display_w = (Uint32)mode->ResolutionWidthInRawPixels;
                display_h = (Uint32)mode->ResolutionHeightInRawPixels;
            }
        }
    } catch (...) {
    }

    if (display_w > 0 && display_h > 0) {
        WINRT_CachedOutputWidth = (int)SDL_min(display_w, max_w);
        WINRT_CachedOutputHeight = (int)SDL_min(display_h, max_h);
        SDL_LogDebug(SDL_LOG_CATEGORY_VIDEO, "WinRT: Using display resolution: %dx%d", WINRT_CachedOutputWidth, WINRT_CachedOutputHeight);
    } else {
        WINRT_CachedOutputWidth = (int)max_w;
        WINRT_CachedOutputHeight = (int)max_h;
        SDL_LogDebug(SDL_LOG_CATEGORY_VIDEO, "WinRT: Using device maximum resolution: %dx%d", WINRT_CachedOutputWidth, WINRT_CachedOutputHeight);
    }
    WINRT_CachedOutputValid = true;
}

static void WINRT_ApplyOutputSizeToDisplay(SDL_VideoDisplay *display)
{
    if (!WINRT_CachedOutputValid) {
        return;
    }
    const int ow = WINRT_CachedOutputWidth;
    const int oh = WINRT_CachedOutputHeight;
    display->desktop_mode.w = ow;
    display->desktop_mode.h = oh;
    for (int i = 0; i < display->num_fullscreen_modes; ++i) {
        SDL_DisplayMode *m = &display->fullscreen_modes[i];
        m->w = SDL_min(m->w, ow);
        m->h = SDL_min(m->h, oh);
    }
}

extern "C" bool WINRT_TVOutputSizeOverridesActive(void)
{
    return WINRT_CachedOutputValid;
}

extern "C" void WINRT_TVOutputOverrideGetWindowSize(int *w, int *h)
{
    *w = (int)SDL_lroundf(WINRT_PHYSICAL_PIXELS_TO_DIPS((float)WINRT_CachedOutputWidth));
    *h = (int)SDL_lroundf(WINRT_PHYSICAL_PIXELS_TO_DIPS((float)WINRT_CachedOutputHeight));
}

static void WINRT_GetWindowSizeInPixels(SDL_VideoDevice *_this, SDL_Window *window, int *w, int *h)
{
    if (WINRT_CachedOutputValid) {
        *w = WINRT_CachedOutputWidth;
        *h = WINRT_CachedOutputHeight;
    } else {
        *w = window->w;
        *h = window->h;
    }
}

// WinRT driver bootstrap functions

static void WINRT_DeleteDevice(SDL_VideoDevice *device)
{
    if (device->internal) {
        SDL_free(device->internal);
    }

    SDL_free(device);
}

static SDL_VideoDevice *WINRT_CreateDevice(void)
{
    SDL_VideoDevice *device;
    SDL_VideoData *data;

    // Initialize all variables that we clean on shutdown
    device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(SDL_VideoDevice));
    if (!device) {
        return NULL;
    }

    data = (SDL_VideoData *)SDL_calloc(1, sizeof(SDL_VideoData));
    if (!data) {
        SDL_free(device);
        return NULL;
    }
    device->internal = data;

    // Set the function pointers
    device->VideoInit = WINRT_VideoInit;
    device->VideoQuit = WINRT_VideoQuit;
    device->CreateSDLWindow = WINRT_CreateWindow;
    device->SetWindowSize = WINRT_SetWindowSize;
    device->GetWindowSizeInPixels = WINRT_GetWindowSizeInPixels;
    device->SetWindowFullscreen = WINRT_SetWindowFullscreen;
    device->DestroyWindow = WINRT_DestroyWindow;
    device->SetDisplayMode = WINRT_SetDisplayMode;
    device->WaitEventTimeout = WINRT_WaitEventTimeout;
    device->SendWakeupEvent = WINRT_SendWakeupEvent;
    device->SuspendScreenSaver = WINRT_SuspendScreenSaver;

    device->HasScreenKeyboardSupport = WINRT_HasScreenKeyboardSupport;
    device->ShowScreenKeyboard = WINRT_ShowScreenKeyboard;
    device->HideScreenKeyboard = WINRT_HideScreenKeyboard;

    WINTRT_InitialiseInputPaneEvents(device);

#ifdef SDL_VIDEO_OPENGL_WGL
    device->GL_LoadLibrary = WIN_GL_LoadLibrary;
    device->GL_GetProcAddress = WIN_GL_GetProcAddress;
    device->GL_UnloadLibrary = WIN_GL_UnloadLibrary;
    device->GL_CreateContext = WIN_GL_CreateContext;
    device->GL_MakeCurrent = WIN_GL_MakeCurrent;
    device->GL_SetSwapInterval = WIN_GL_SetSwapInterval;
    device->GL_GetSwapInterval = WIN_GL_GetSwapInterval;
    device->GL_SwapWindow = WIN_GL_SwapWindow;
    device->GL_DestroyContext = WIN_GL_DestroyContext;
    device->GL_GetEGLSurface = NULL;
#endif
#ifdef SDL_VIDEO_OPENGL_EGL
#ifdef SDL_VIDEO_OPENGL_WGL
    if (SDL_GetHintBoolean(SDL_HINT_VIDEO_FORCE_EGL, false)) {
#endif
        // Use EGL based functions
        device->GL_LoadLibrary = WIN_GLES_LoadLibrary;
        device->GL_GetProcAddress = WIN_GLES_GetProcAddress;
        device->GL_UnloadLibrary = WIN_GLES_UnloadLibrary;
        device->GL_CreateContext = WIN_GLES_CreateContext;
        device->GL_MakeCurrent = WIN_GLES_MakeCurrent;
        device->GL_SetSwapInterval = WIN_GLES_SetSwapInterval;
        device->GL_GetSwapInterval = WIN_GLES_GetSwapInterval;
        device->GL_SwapWindow = WIN_GLES_SwapWindow;
        device->GL_DestroyContext = WIN_GLES_DestroyContext;
        device->GL_GetEGLSurface = WIN_GLES_GetEGLSurface;
#ifdef SDL_VIDEO_OPENGL_WGL
    }
#endif
#endif
    device->free = WINRT_DeleteDevice;

    return device;
}

VideoBootStrap WINRT_bootstrap = {
    "winrt", "SDL WinRT video driver",
    WINRT_CreateDevice,
    WINRT_ShowMessageBox
};

static void SDLCALL WINRT_SetDisplayOrientationsPreference(void *userdata, const char *name, const char *oldValue, const char *newValue)
{
    SDL_assert(SDL_strcmp(name, SDL_HINT_ORIENTATIONS) == 0);

    /* HACK: prevent SDL from altering an app's .appxmanifest-set orientation
     * from being changed on startup, by detecting when SDL_HINT_ORIENTATIONS
     * is getting registered.
     *
     * TODO, WinRT: consider reading in an app's .appxmanifest file, and apply its orientation when 'newValue == NULL'.
     */
    if ((!oldValue) && (!newValue)) {
        return;
    }

    // Start with no orientation flags, then add each in as they're parsed
    // from newValue.
    unsigned int orientationFlags = 0;
    if (newValue) {
        std::istringstream tokenizer(newValue);
        while (!tokenizer.eof()) {
            std::string orientationName;
            std::getline(tokenizer, orientationName, ' ');
            if (orientationName == "LandscapeLeft") {
                orientationFlags |= (unsigned int)DisplayOrientations::LandscapeFlipped;
            } else if (orientationName == "LandscapeRight") {
                orientationFlags |= (unsigned int)DisplayOrientations::Landscape;
            } else if (orientationName == "Portrait") {
                orientationFlags |= (unsigned int)DisplayOrientations::Portrait;
            } else if (orientationName == "PortraitUpsideDown") {
                orientationFlags |= (unsigned int)DisplayOrientations::PortraitFlipped;
            }
        }
    }

    // If no valid orientation flags were specified, use a reasonable set of defaults:
    if (!orientationFlags) {
        // TODO, WinRT: consider seeing if an app's default orientation flags can be found out via some API call(s).
        orientationFlags = (unsigned int)(DisplayOrientations::Landscape |
                                          DisplayOrientations::LandscapeFlipped |
                                          DisplayOrientations::Portrait |
                                          DisplayOrientations::PortraitFlipped);
    }

    // Set the orientation/rotation preferences.  Please note that this does
    // not constitute a 100%-certain lock of a given set of possible
    // orientations.  According to Microsoft's documentation on WinRT [1]
    // when a device is not capable of being rotated, Windows may ignore
    // the orientation preferences, and stick to what the device is capable of
    // displaying.
    //
    // [1] Documentation on the 'InitialRotationPreference' setting for a
    // Windows app's manifest file describes how some orientation/rotation
    // preferences may be ignored.  See
    // http://msdn.microsoft.com/en-us/library/windows/apps/hh700343.aspx
    // for details.  Microsoft's "Display orientation sample" also gives an
    // outline of how Windows treats device rotation
    // (http://code.msdn.microsoft.com/Display-Orientation-Sample-19a58e93).
    WINRT_DISPLAY_PROPERTY(AutoRotationPreferences) = (DisplayOrientations)orientationFlags;
}

bool WINRT_VideoInit(SDL_VideoDevice *_this)
{
    SDL_VideoData *internal = _this->internal;

    WINRT_ResolveOutputSize();

    if (!WINRT_InitModes(_this)) {
        return false;
    }

    // Register the hint, SDL_HINT_ORIENTATIONS, with SDL.
    // TODO, WinRT: see if an app's default orientation can be found out via WinRT API(s), then set the initial value of SDL_HINT_ORIENTATIONS accordingly.
    SDL_AddHintCallback(SDL_HINT_ORIENTATIONS, WINRT_SetDisplayOrientationsPreference, NULL);

    WINRT_InitEvents(_this);
    WINRT_InitMouse(_this);
    WINRT_InitTouch(_this);
    WINRT_InitGameBar(_this);
    if (internal) {
        // Initialize screensaver-disabling support
        internal->displayRequest = WINRT_CreateDisplayRequest(_this);
    }

    // Assume we have a mouse and keyboard
    SDL_AddKeyboard(SDL_DEFAULT_KEYBOARD_ID, NULL);
    SDL_AddMouse(SDL_DEFAULT_MOUSE_ID, NULL);

    return true;
}

extern "C" SDL_PixelFormat D3D11_DXGIFormatToSDLPixelFormat(DXGI_FORMAT dxgiFormat);

static void WINRT_DXGIModeToSDLDisplayMode(const DXGI_MODE_DESC *dxgiMode, SDL_DisplayMode *sdlMode)
{
    SDL_zerop(sdlMode);
    sdlMode->w = dxgiMode->Width;
    sdlMode->h = dxgiMode->Height;
    sdlMode->refresh_rate_numerator = dxgiMode->RefreshRate.Numerator;
    sdlMode->refresh_rate_denominator = dxgiMode->RefreshRate.Denominator;
    sdlMode->format = D3D11_DXGIFormatToSDLPixelFormat(dxgiMode->Format);
}

static bool WINRT_AddDisplaysForOutput(SDL_VideoDevice *_this, IDXGIAdapter1 *dxgiAdapter1, int outputIndex)
{
    HRESULT hr;
    IDXGIOutput *dxgiOutput = NULL;
    DXGI_OUTPUT_DESC dxgiOutputDesc;
    SDL_VideoDisplay display;
    UINT numModes;
    DXGI_MODE_DESC *dxgiModes = NULL;
    bool result = false;
    DXGI_MODE_DESC modeToMatch, closestMatch;

    SDL_zero(display);

    hr = dxgiAdapter1->EnumOutputs(outputIndex, &dxgiOutput);
    if (FAILED(hr)) {
        if (hr != DXGI_ERROR_NOT_FOUND) {
            WIN_SetErrorFromHRESULT(__FUNCTION__ ", IDXGIAdapter1::EnumOutputs failed", hr);
        }
        goto done;
    }

    hr = dxgiOutput->GetDesc(&dxgiOutputDesc);
    if (FAILED(hr)) {
        WIN_SetErrorFromHRESULT(__FUNCTION__ ", IDXGIOutput::GetDesc failed", hr);
        goto done;
    }

    SDL_zero(modeToMatch);
    modeToMatch.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    if (WINRT_TVOutputSizeOverridesActive()) {
        modeToMatch.Width = (UINT)WINRT_CachedOutputWidth;
        modeToMatch.Height = (UINT)WINRT_CachedOutputHeight;
    } else {
        modeToMatch.Width = (UINT)(dxgiOutputDesc.DesktopCoordinates.right - dxgiOutputDesc.DesktopCoordinates.left);
        modeToMatch.Height = (UINT)(dxgiOutputDesc.DesktopCoordinates.bottom - dxgiOutputDesc.DesktopCoordinates.top);
    }
    hr = dxgiOutput->FindClosestMatchingMode(&modeToMatch, &closestMatch, NULL);
    if (hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE) {
        /* DXGI_ERROR_NOT_CURRENTLY_AVAILABLE gets returned by IDXGIOutput::FindClosestMatchingMode
           when running under the Windows Simulator, which uses Remote Desktop (formerly known as Terminal
           Services) under the hood.  According to the MSDN docs for the similar function,
           IDXGIOutput::GetDisplayModeList, DXGI_ERROR_NOT_CURRENTLY_AVAILABLE is returned if and
           when an app is run under a Terminal Services session, hence the assumption.

           In this case, just add an SDL display mode, with approximated values.
        */
        SDL_DisplayMode mode;
        SDL_zero(mode);
        display.name = SDL_strdup("Windows Simulator / Terminal Services Display");
        mode.w = (dxgiOutputDesc.DesktopCoordinates.right - dxgiOutputDesc.DesktopCoordinates.left);
        mode.h = (dxgiOutputDesc.DesktopCoordinates.bottom - dxgiOutputDesc.DesktopCoordinates.top);
        mode.format = D3D11_DXGIFormatToSDLPixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM);
        display.desktop_mode = mode;
    } else if (FAILED(hr)) {
        WIN_SetErrorFromHRESULT(__FUNCTION__ ", IDXGIOutput::FindClosestMatchingMode failed", hr);
        goto done;
    } else {
        display.name = WIN_StringToUTF8W(dxgiOutputDesc.DeviceName);
        WINRT_DXGIModeToSDLDisplayMode(&closestMatch, &display.desktop_mode);

        hr = dxgiOutput->GetDisplayModeList(DXGI_FORMAT_B8G8R8A8_UNORM, 0, &numModes, NULL);
        if (FAILED(hr)) {
            WIN_SetErrorFromHRESULT(__FUNCTION__ ", IDXGIOutput::GetDisplayModeList [get mode list size] failed", hr);
            goto done;
        }

        dxgiModes = (DXGI_MODE_DESC *)SDL_calloc(numModes, sizeof(DXGI_MODE_DESC));
        if (!dxgiModes) {
            goto done;
        }

        hr = dxgiOutput->GetDisplayModeList(DXGI_FORMAT_B8G8R8A8_UNORM, 0, &numModes, dxgiModes);
        if (FAILED(hr)) {
            WIN_SetErrorFromHRESULT(__FUNCTION__ ", IDXGIOutput::GetDisplayModeList [get mode contents] failed", hr);
            goto done;
        }

        for (UINT i = 0; i < numModes; ++i) {
            SDL_DisplayMode sdlMode;
            WINRT_DXGIModeToSDLDisplayMode(&dxgiModes[i], &sdlMode);
            SDL_AddFullscreenDisplayMode(&display, &sdlMode);
        }
    }

    WINRT_ApplyOutputSizeToDisplay(&display);

    if (SDL_AddVideoDisplay(&display, false) == 0) {
        goto done;
    }

    result = true;

done:
    if (dxgiModes) {
        SDL_free(dxgiModes);
    }
    if (dxgiOutput) {
        dxgiOutput->Release();
    }
    if (display.name) {
        SDL_free(display.name);
    }
    return result;
}

static bool WINRT_AddDisplaysForAdapter(SDL_VideoDevice *_this, IDXGIFactory2 *dxgiFactory2, int adapterIndex)
{
    HRESULT hr;
    IDXGIAdapter1 *dxgiAdapter1;

    hr = dxgiFactory2->EnumAdapters1(adapterIndex, &dxgiAdapter1);
    if (FAILED(hr)) {
        if (hr != DXGI_ERROR_NOT_FOUND) {
            WIN_SetErrorFromHRESULT(__FUNCTION__ ", IDXGIFactory1::EnumAdapters1() failed", hr);
        }
        return false;
    }

    for (int outputIndex = 0;; ++outputIndex) {
        if (!WINRT_AddDisplaysForOutput(_this, dxgiAdapter1, outputIndex)) {
            /* HACK: The Windows App Certification Kit 10.0 can fail, when
               running the Store Apps' test, "Direct3D Feature Test".  The
               certification kit's error is:

               "Application App was not running at the end of the test. It likely crashed or was terminated for having become unresponsive."

               This was caused by SDL/WinRT's DXGI failing to report any
               outputs.  Attempts to get the 1st display-output from the
               1st display-adapter can fail, with IDXGIAdapter::EnumOutputs
               returning DXGI_ERROR_NOT_FOUND.  This could be a bug in Windows,
               the Windows App Certification Kit, or possibly in SDL/WinRT's
               display detection code.  Either way, try to detect when this
               happens, and use a hackish means to create a reasonable-as-possible
               'display mode'.  -- DavidL
            */
            if (adapterIndex == 0 && outputIndex == 0) {
                SDL_VideoDisplay display;
                SDL_DisplayMode mode;
                ApplicationView ^ appView = ApplicationView::GetForCurrentView();
                SDL_zero(display);
                SDL_zero(mode);
                display.name = SDL_strdup("DXGI Display-detection Workaround");

                /* HACK: ApplicationView's VisibleBounds property, appeared, via testing, to
                   give a better approximation of display-size, than did CoreWindow's
                   Bounds property, insofar that ApplicationView::VisibleBounds seems like
                   it will, at least some of the time, give the full display size (during the
                   failing test), whereas CoreWindow might not.  -- DavidL
                */

                mode.w = (int)SDL_floorf(appView->VisibleBounds.Width);
                mode.h = (int)SDL_floorf(appView->VisibleBounds.Height);
                mode.pixel_density = WINRT_DISPLAY_PROPERTY(LogicalDpi) / 96.0f;
                mode.format = D3D11_DXGIFormatToSDLPixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM);

                display.desktop_mode = mode;
                WINRT_ApplyOutputSizeToDisplay(&display);
                bool error = (SDL_AddVideoDisplay(&display, false) == 0);
                if (display.name) {
                    SDL_free(display.name);
                }
                if (error) {
                    return SDL_SetError("Failed to apply DXGI Display-detection workaround");
                }
            }

            break;
        }
    }

    dxgiAdapter1->Release();
    return true;
}

bool WINRT_InitModes(SDL_VideoDevice *_this)
{
    /* HACK: Initialize a single display, for whatever screen the app's
         CoreApplicationView is on.
       TODO, WinRT: Try initializing multiple displays, one for each monitor.
         Appropriate WinRT APIs for this seem elusive, though.  -- DavidL
    */

    HRESULT hr;
    IDXGIFactory2 *dxgiFactory2 = NULL;

    hr = CreateDXGIFactory1(SDL_IID_IDXGIFactory2, (void **)&dxgiFactory2);
    if (FAILED(hr)) {
        return WIN_SetErrorFromHRESULT(__FUNCTION__ ", CreateDXGIFactory1() failed", hr);
    }

    for (int adapterIndex = 0;; ++adapterIndex) {
        if (!WINRT_AddDisplaysForAdapter(_this, dxgiFactory2, adapterIndex)) {
            break;
        }
    }

    return true;
}

static bool WINRT_SetDisplayMode(SDL_VideoDevice *_this, SDL_VideoDisplay *display, SDL_DisplayMode *mode)
{
    return true;
}

void WINRT_VideoQuit(SDL_VideoDevice *_this)
{
    SDL_VideoData *internal = _this->internal;
    if (internal && internal->displayRequest) {
        internal->displayRequest->Release();
        internal->displayRequest = NULL;
    }
    WINRT_QuitGameBar(_this);
    WINRT_QuitMouse(_this);
    WINRT_QuitEvents(_this);
}

static const SDL_WindowFlags WINRT_DetectableFlags = SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIDDEN | SDL_WINDOW_MOUSE_FOCUS;

extern "C" SDL_WindowFlags
WINRT_DetectWindowFlags(SDL_Window *window)
{
    SDL_WindowFlags latestFlags = 0;
    SDL_WindowData *data = window->internal;
    bool is_fullscreen = false;

    if (data->appView) {
        is_fullscreen = data->appView->IsFullScreenMode;
    }

    if (data->coreWindow.Get()) {
        if (is_fullscreen) {
            SDL_VideoDisplay *display = SDL_GetVideoDisplayForWindow(window);
            int w = WINRT_DIPS_TO_PHYSICAL_PIXELS(data->coreWindow->Bounds.Width);
            int h = WINRT_DIPS_TO_PHYSICAL_PIXELS(data->coreWindow->Bounds.Height);

            // Rotate the window size.  This is needed to properly calculate
            // fullscreen vs. maximized.
            const DisplayOrientations currentOrientation = WINRT_DISPLAY_PROPERTY(CurrentOrientation);
            switch (currentOrientation) {
            case DisplayOrientations::Portrait:
            case DisplayOrientations::PortraitFlipped:
            {
                int tmp = w;
                w = h;
                h = tmp;
            } break;
            }

            if (display->desktop_mode.w != w || display->desktop_mode.h != h) {
                latestFlags |= SDL_WINDOW_MAXIMIZED;
            } else {
                latestFlags |= SDL_WINDOW_FULLSCREEN;
            }
        }

        if (data->coreWindow->Visible) {
            latestFlags &= ~SDL_WINDOW_HIDDEN;
        } else {
            latestFlags |= SDL_WINDOW_HIDDEN;
        }

        if (data->coreWindow->Visible && data->coreWindow->Bounds.Contains(data->coreWindow->PointerPosition)) {
            latestFlags |= SDL_WINDOW_MOUSE_FOCUS;
        }
    }

    return latestFlags;
}

// TODO, WinRT: consider removing WINRT_UpdateWindowFlags, and just calling WINRT_DetectWindowFlags as-appropriate (with appropriate calls to SDL_SendWindowEvent)
void WINRT_UpdateWindowFlags(SDL_Window *window, SDL_WindowFlags mask)
{
    mask &= WINRT_DetectableFlags;
    if (window) {
        SDL_WindowFlags apply = WINRT_DetectWindowFlags(window);
        window->flags = (window->flags & ~mask) | (apply & mask);
    }
}

#ifdef SDL_VIDEO_OPENGL_WGL
extern "C" HWND WINRT_GetCoreWindowHandle(void)
{
    return (HWND) reinterpret_cast<IUnknown *>(CoreWindow::GetForCurrentThread());
}
#endif

bool WINRT_CreateWindow(SDL_VideoDevice *_this, SDL_Window *window, SDL_PropertiesID create_props)
{
    // Make sure that only one window gets created, at least until multimonitor
    // support is added.
    if (WINRT_GlobalSDLWindow != NULL) {
        return SDL_SetError("WinRT only supports one window");
    }

    if (WINRT_XAMLWasEnabled && (window->flags & SDL_WINDOW_OPENGL)) {
        return SDL_SetError("OpenGL is not supported with XAML");
    }

    SDL_WindowData *data = new SDL_WindowData; // use 'new' here as SDL_WindowData may use WinRT/C++ types
    if (!data) {
        return SDL_OutOfMemory();
    }
    window->internal = data;
    data->sdlWindow = window;
    data->high_surrogate = L'\0';

    /* To note, when XAML support is enabled, access to the CoreWindow will not
       be possible, at least not via the SDL/XAML thread.  Attempts to access it
       from there will throw exceptions.  As such, the SDL_WindowData's
       'coreWindow' field will only be set (to a non-null value) if XAML isn't
       enabled.
    */
    if (!WINRT_XAMLWasEnabled) {
        data->coreWindow = CoreWindow::GetForCurrentThread();
        data->appView = ApplicationView::GetForCurrentView();
    }
    SDL_SetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WINRT_WINDOW_POINTER, reinterpret_cast<IInspectable *>(data->coreWindow.Get()));

    if (WINRT_XAMLWasEnabled) {
        SDL_SetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WINRT_SWAPCHAIN_BACKGROUND_PANEL_POINTER, WINRT_GetSwapChainBackgroundPanelNative());
    }

    // Make note of the requested window flags, before they start getting changed.
    const SDL_WindowFlags requestedFlags = window->flags;

#if defined(SDL_VIDEO_OPENGL_WGL) || defined(SDL_VIDEO_OPENGL_EGL)
    data->hdc = (HDC)data->coreWindow.Get();
#endif

    // Determine as many flags dynamically, as possible.
    window->flags =
        SDL_WINDOW_BORDERLESS |
        SDL_WINDOW_RESIZABLE;

#ifdef SDL_VIDEO_OPENGL_WGL
    // Only set SDL_WINDOW_OPENGL if it was requested.
    if (requestedFlags & SDL_WINDOW_OPENGL) {
        window->flags |= SDL_WINDOW_OPENGL;
    }
#endif

    if (WINRT_XAMLWasEnabled) {
        // TODO, WinRT: set SDL_Window size, maybe position too, from XAML control
        window->x = 0;
        window->y = 0;
        window->flags &= ~SDL_WINDOW_HIDDEN;
        SDL_SetMouseFocus(NULL);    // TODO: detect this
        SDL_SetKeyboardFocus(NULL); // TODO: detect this
        if (WINRT_TVOutputSizeOverridesActive()) {
            WINRT_TVOutputOverrideGetWindowSize(&window->w, &window->h);
        }
    } else {
        /* WinRT 8.x apps seem to live in an environment where the OS controls the
           app's window size, with some apps being fullscreen, depending on
           user choice of various things.  For now, just adapt the SDL_Window to
           whatever Windows set-up as the native-window's geometry.
        */
        window->x = (int)SDL_lroundf(data->coreWindow->Bounds.Left);
        window->y = (int)SDL_lroundf(data->coreWindow->Bounds.Top);

        /* On Windows 10, we occasionally get control over window size.  For windowed
           mode apps, try this.
        */
        bool didSetSize = false;
        if ((requestedFlags & SDL_WINDOW_FULLSCREEN) == 0) {
            const Windows::Foundation::Size size((float)window->w, (float)window->h);
            didSetSize = data->appView->TryResizeView(size);
        }
        if (!didSetSize) {
            /* We either weren't able to set the window size, or a request for
               fullscreen was made.  Get window-size info from the OS.
            */
            window->w = (int)SDL_floorf(data->coreWindow->Bounds.Width);
            window->h = (int)SDL_floorf(data->coreWindow->Bounds.Height);
        }

        if (WINRT_TVOutputSizeOverridesActive()) {
            WINRT_TVOutputOverrideGetWindowSize(&window->w, &window->h);
        }

        WINRT_UpdateWindowFlags(
            window,
            0xffffffff // Update any window flag(s) that WINRT_UpdateWindow can handle
        );

        if (data->coreWindow->ActivationMode != CoreWindowActivationMode::Deactivated) {
            SDL_SetKeyboardFocus(window);
        }
    }

#ifdef SDL_VIDEO_OPENGL_ES2
    if ((requestedFlags & SDL_WINDOW_OPENGL) &&
        (_this->gl_config.profile_mask == SDL_GL_CONTEXT_PROFILE_ES ||
         SDL_GetHintBoolean(SDL_HINT_VIDEO_FORCE_EGL, false))
#ifdef SDL_VIDEO_OPENGL_WGL
        && (!_this->gl_data || WIN_GL_UseEGL(_this))
#endif
    ) {
#ifdef SDL_VIDEO_OPENGL_EGL
        if (!WIN_GLES_SetupWindow(_this, window)) {
            return false;
        }
#else
        return SDL_SetError("Could not create GLES window surface (EGL support not configured)");
#endif
    }
#endif

    /* Make sure the WinRT app's IFramworkView can post events on
       behalf of SDL:
    */
    WINRT_GlobalSDLWindow = window;

    // All done!
    return true;
}

void WINRT_SetWindowSize(SDL_VideoDevice *_this, SDL_Window *window)
{
    SDL_WindowData *data = window->internal;
    const Windows::Foundation::Size size((float)window->floating.w, (float)window->floating.h);
    if (data->appView->TryResizeView(size)) {
        SDL_SendWindowEvent(window, SDL_EVENT_WINDOW_RESIZED, window->floating.w, window->floating.h);
    }
}

SDL_FullscreenResult WINRT_SetWindowFullscreen(SDL_VideoDevice *_this, SDL_Window *window, SDL_VideoDisplay *display, SDL_FullscreenOp fullscreen)
{
    SDL_WindowData *data = window->internal;
    if (data->coreWindow->ActivationMode != CoreWindowActivationMode::Deactivated) {
        if (fullscreen) {
            if (!data->appView->IsFullScreenMode) {
                if (data->appView->TryEnterFullScreenMode()) {
                    return SDL_FULLSCREEN_SUCCEEDED;
                } else {
                    return SDL_FULLSCREEN_FAILED;
                }
            }
        } else {
            if (data->appView->IsFullScreenMode) {
                data->appView->ExitFullScreenMode();
            }
        }
    }

    return SDL_FULLSCREEN_SUCCEEDED;
}

void WINRT_DestroyWindow(SDL_VideoDevice *_this, SDL_Window *window)
{
    SDL_WindowData *data = window->internal;

    if (WINRT_GlobalSDLWindow == window) {
        WINRT_GlobalSDLWindow = NULL;
    }

    if (data) {
        // Delete the internal window data:
        delete data;
        data = NULL;
        window->internal = NULL;
    }
}

static ABI::Windows::System::Display::IDisplayRequest *WINRT_CreateDisplayRequest(SDL_VideoDevice *_this)
{
    // Setup a WinRT DisplayRequest object, usable for enabling/disabling screensaver requests
    const wchar_t *wClassName = L"Windows.System.Display.DisplayRequest";
    HSTRING hClassName;
    IActivationFactory *pActivationFactory = NULL;
    IInspectable *pDisplayRequestRaw = nullptr;
    ABI::Windows::System::Display::IDisplayRequest *pDisplayRequest = nullptr;
    HRESULT hr;

    hr = ::WindowsCreateString(wClassName, (UINT32)SDL_wcslen(wClassName), &hClassName);
    if (FAILED(hr)) {
        goto done;
    }

    hr = Windows::Foundation::GetActivationFactory(hClassName, &pActivationFactory);
    if (FAILED(hr)) {
        goto done;
    }

    hr = pActivationFactory->ActivateInstance(&pDisplayRequestRaw);
    if (FAILED(hr)) {
        goto done;
    }

    hr = pDisplayRequestRaw->QueryInterface(SDL_IID_IDisplayRequest, (void **)&pDisplayRequest);
    if (FAILED(hr)) {
        goto done;
    }

done:
    if (pDisplayRequestRaw) {
        pDisplayRequestRaw->Release();
    }
    if (pActivationFactory) {
        pActivationFactory->Release();
    }
    if (hClassName) {
        ::WindowsDeleteString(hClassName);
    }

    return pDisplayRequest;
}

bool WINRT_SuspendScreenSaver(SDL_VideoDevice *_this)
{
    SDL_VideoData *internal = _this->internal;
    if (internal && internal->displayRequest) {
        ABI::Windows::System::Display::IDisplayRequest *displayRequest = (ABI::Windows::System::Display::IDisplayRequest *)internal->displayRequest;
        if (_this->suspend_screensaver) {
            displayRequest->RequestActive();
        } else {
            displayRequest->RequestRelease();
        }
    }
    return true;
}

#endif // SDL_VIDEO_DRIVER_WINRT
