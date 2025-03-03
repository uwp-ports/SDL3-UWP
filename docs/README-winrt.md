# WinRT

This port allows SDL applications to run on Microsoft's platforms that require
use of "Windows Runtime", aka. "WinRT", APIs.  Microsoft may, in some cases,
refer to them as either "Windows Store", or for Windows 10 and later, "UWP"
apps.

In the past, SDL has supported Windows RT 8.x, Windows Phone, etc, but in
modern times this port is focused on UWP apps, which run on Windows 10 and 11,
and modern Xbox consoles (Xbox One and Xbox Series X|S).


## Requirements

* Microsoft Visual C++ (aka Visual Studio) 2026, with the v145 toolset.
  - The free "Community" edition may be used, so long as the "Universal
    Windows Platform development" workload is installed, along with its
    optional "C++ (v145) Universal Windows Platform tools" component.  The
    "Desktop development with C++" workload on its own is not enough to build
    WinRT apps.
- A Windows SDK. The projects use the latest installed SDK by default.
- Windows 10 version 1709 (build 16299) or newer. This is the minimum version set in SDL's projects and test app manifests.
* Developer Mode, enabled on the Windows machine or Xbox console that apps
  will be deployed to.
* A valid Microsoft account - This requirement is not imposed by SDL, but
  rather by Microsoft's Visual C++ toolchain and the Xbox Dev Mode activation
  process.  This is required to launch or debug apps.


## Building SDL

SDL/WinRT can be built either with Visual Studio, or with CMake.

### Visual Studio

Open `VisualC-WinRT/SDL.sln`.  It has the following projects:

* `SDL3` (`VisualC-WinRT/SDL/SDL.vcxproj`) - SDL itself, which builds
  `SDL3.dll`.
* `SDL3_test` (`VisualC-WinRT/SDL_test/SDL_test.vcxproj`) - the SDL test
  library.
* UWP app projects for some of SDL's test programs, under `tests` (in
  `VisualC-WinRT/tests/`).  These can be run straight from Visual Studio, and
  can be copied to start a new app.

Only x64 builds are set up, in Debug and Release.  To delete build output and
.user files, run `clean.sh` from the `VisualC-WinRT` directory.

### CMake

Set CMAKE_SYSTEM_NAME to WindowsStore and use one of the Visual Studio
generators, for example:

```sh
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DCMAKE_SYSTEM_NAME=WindowsStore -DCMAKE_SYSTEM_VERSION=10.0
cmake --build build --config Release
```

If `SDL_TESTS` or `SDL_EXAMPLES` is turned on, the tests and examples get
built as UWP apps, with `test/uwp/Package.appxmanifest.in` as their manifest.

SDL defaults `CMAKE_VS_WINDOWS_TARGET_PLATFORM_MIN_VERSION` to `10.0.16299.0` if not set. This requires CMake 3.27 or newer. Older versions use the SDK version as the minimum.


## Status

Here is a rough list of what works, and what doesn't:

* What works:
  * compilation via Visual C++ 2026.
  * compile-time platform detection for SDL programs.  The C/C++ #define,
    `SDL_PLATFORM_WINRT`, will be set to 1 (by SDL) when compiling for WinRT.
  * GPU-accelerated 2D rendering, via SDL_Renderer, using either Direct3D 11
    or Direct3D 12.
  * OpenGL, via WGL.  The app has to ship its own `opengl32.dll` (Mesa, for
    example), which SDL loads at runtime.
  * software rendering, via either SDL_Surface (optionally in conjunction with
    SDL_GetWindowSurface() and SDL_UpdateWindowSurface()) or via the
    SDL_Renderer APIs
  * threads
  * timers (via SDL_GetTicks(), SDL_AddTimer(), SDL_GetPerformanceCounter(),
    SDL_GetPerformanceFrequency(), etc.)
  * file I/O via SDL_IOStream
  * mouse input
  * audio, via SDL's WASAPI backend (if you want to record, your app must
    have "Microphone" capabilities enabled in its manifest, and the user must
    not have blocked access. Otherwise, recording devices will fail to work,
    presenting as a device disconnect shortly after opening it.)
  * .DLL file loading.  Libraries *MUST* be packaged inside applications.  Loading
    anything outside of the app is not supported.
  * system path retrieval via SDL's filesystem APIs, as well as WinRT-specific
    paths via SDL_GetWinRTFSPath()
  * game controllers.  Support is provided via the SDL_Joystick and
    SDL_Gamepad APIs, and is backed by Microsoft's Windows.Gaming.Input API.
    Please note, however, that Windows limits game-controller support in UWP
    apps to, "Xbox compatible controllers" (many controllers that work in
    Win32 apps, do not work in UWP, due to restrictions in UWP itself.)
  * multi-touch input
  * app events.  SDL_EVENT_WILL_ENTER_* and SDL_EVENT_DID_ENTER_* events get
    sent out as appropriate.
  * window events
  * using Direct3D 11.x APIs outside of SDL.  Non-XAML / Direct3D-only apps can
    choose to render content directly via Direct3D, using SDL to manage the
    internal WinRT window, as well as input and audio.  (Use
    the window properties to get the WinRT 'CoreWindow', and pass it into
    IDXGIFactory2::CreateSwapChainForCoreWindow() as appropriate.)

* What partially works:
  * keyboard input.  Most of WinRT's documented virtual keys are supported, as
    well as many keys with documented hardware scancodes.  Converting
    SDL_Scancodes to or from SDL_Keycodes may not work, due to missing APIs
    (MapVirtualKey()) in Microsoft's Windows Store / UWP APIs.
  * SDL_main.  WinRT uses a different signature for each app's main() function
    and requires it to be implemented in C++, so SDL_main.h must be #include'd
    in a C++ source file, that also must be compiled with /ZW.
  * file dialogs.  SDL_ShowOpenFileDialog() can be used to pick a single file,
    but filters, multiple selection, and the save and folder dialogs are not
    supported yet.

* What doesn't work:
  * compilation with anything other than Visual C++
  * programmatically-created custom cursors.  These don't appear to be supported
    by WinRT.  Different OS-provided cursors can, however, be created via
    SDL_CreateSystemCursor()
  * SDL_WarpMouseInWindow() or SDL_WarpMouseGlobal().  This are not currently
    supported by WinRT itself.
  * joysticks and game controllers that are not supported by
    Windows.Gaming.Input, or are not supported within UWP apps (many
    controllers that work in Win32, do not work in UWP, due to restrictions in
    UWP itself).
  * more than one window
  * cameras, sensors, haptics, and SDL's process API
  * HIDAPI (UWP apps don't have access to it)
  * probably anything else that's not listed as supported


## Xbox

A few things work differently when running on an Xbox One or Xbox Series
X|S:

* The B button on a controller sends a back-button event, and Xbox suspends
  the app if nothing handles it.  Because of this, SDL handles the event by
  default on Xbox.  Set `SDL_HINT_WINRT_HANDLE_BACK_BUTTON` to "0" to turn
  that off.  Apps get SDL_SCANCODE_AC_BACK key events for the button either
  way.
* Window and display sizes match the resolution the console is sending to the
  TV (from its HDMI display mode), up to the highest resolution that console
  model supports.
* If the app is started through protocol activation with a `launchOnExit`
  query parameter, like RetroPass does, SDL launches that URI after the app's
  main function returns, so the user ends up back in the frontend.


## Setup, High-Level Steps

The steps for setting up a project for an SDL/WinRT app looks like the
following, at a high-level:

1. create a new Visual C++ project for a UWP app (or copy one of the projects
   in `VisualC-WinRT/tests/`).
2. remove most of the files from the project.
3. make your app's project directly reference SDL/WinRT's own Visual C++
   project file, via use of Visual C++'s "References" dialog.  This will setup
   the linker, and will copy SDL's .dll files to your app's final output.
4. adjust your app's build settings, at minimum, telling it where to find SDL's
   header files.
5. add files that contains a WinRT-appropriate main function, along with some
   data to make sure mouse-cursor-hiding (via SDL_HideCursor() calls)
   work properly.
6. add SDL-specific app code.
7. build and run your app.


## Setup, Detailed Steps

### 1. Create a new project

Create a new project using one of Visual C++'s templates for a plain, non-XAML,
C++ UWP app (XAML support for SDL/WinRT is not yet ready for use).  If you
don't see one of these templates, in Visual C++'s 'Create a new project'
dialog, try using the search box to look for one.  Newer versions of Visual
Studio may not come with the C++/CX templates at all.  In that case, copy one
of the projects in `VisualC-WinRT/tests/` instead.  Those are already set up
the way the following steps describe, so you can skip ahead to step 6.


### 2. Remove unneeded files from the project

In the new project, delete any file that has one of the following extensions:

- .cpp
- .h
- .hlsl
- .xaml

When you are done, you should be left with a few files, each of which will be a
necessary part of your app's project.  These files will consist of:

- an .appxmanifest file, which contains metadata on your WinRT app.  This is
  similar to an Info.plist file on iOS, or an AndroidManifest.xml on Android.
- a few .png files, one of which is a splash screen (displayed when your app
  launches), others are app icons.
- a .pfx file, used for code signing purposes, if the template created one.


### 3. Add references to SDL's project files

SDL/WinRT can be built in multiple variations, such as Debug and Release
configurations.  WinRT and Visual C++ do not currently provide a means
for combining multiple variations of one library into a single file.
Furthermore, it does not provide an easy means for copying pre-built .dll files
into your app's final output (via Post-Build steps, for example).  It does,
however, provide a system whereby an app can reference the MSVC projects of
libraries such that, when the app is built:

1. each library gets built for the appropriate CPU architecture(s) and WinRT
   platform(s).
2. each library's output, such as .dll files, get copied to the app's build
   output.

To set this up for SDL/WinRT, you'll need to run through the following steps:

1. open up the Solution Explorer inside Visual C++ (under the "View" menu, then
   "Solution Explorer")
2. right click on your app's solution.
3. navigate to "Add", then to "Existing Project..."
4. find SDL/WinRT's Visual C++ project file and open it.  It is
   `VisualC-WinRT/SDL/SDL.vcxproj`.
5. once the project has been added, right-click on your app's project and
   select "Add", then "Reference..."
6. in the dialog that appears, select "Projects"
7. check the box next to SDL3
8. click OK to close the dialog
9. SDL3 will now show up under your app's "References".

Your project is now linked to SDL's project, insofar that when the app is
built, SDL will be built as well, with its build output getting included with
your app.


### 4. Adjust Your App's Build Settings

Some build settings need to be changed in your app's project.  This guide will
outline the following:

- making sure that the compiler knows where to find SDL's header files
- **Optional for C++, but NECESSARY for compiling C code:** telling the
  compiler not to use Microsoft's C++ extensions for WinRT development.
- **Optional:** telling the compiler not generate errors due to missing
  precompiled header files.

To change these settings:

1. right-click on the project
2. choose "Properties"
3. in the drop-down box next to "Configuration", choose, "All Configurations"
4. in the drop-down box next to "Platform", choose, "All Platforms"
5. in the left-hand list, expand the "C/C++" section
   **Note:** If you don't see this section, you may have to add a .c or .cpp
   Source file to the Project first.
6. select "General"
7. edit the "Additional Include Directories" setting, and add a path to SDL's
   "include" directory
8. **Optional: to enable compilation of C code:** change the setting for
   "Consume Windows Runtime Extension" from "Yes (/ZW)" to "No".  If you're
   working with a completely C++ based project, this step can usually be
   omitted.
9. **Optional: to disable precompiled headers (which can produce
   'pch.h'-related build errors, if setup incorrectly:** in the left-hand
   list, select "Precompiled Headers", then change the setting for "Precompiled
   Header" from "Use (/Yu)" to "Not Using Precompiled Headers".
10. close the dialog, saving settings, by clicking the "OK" button


### 5. Add a WinRT-appropriate main function, and a blank-cursor image, to the app.

A few files should be included directly in your app's MSVC project, specifically:
1. a WinRT-appropriate main function (which is different than main() functions on
   other platforms)
2. a Win32-style cursor resource, used by SDL_HideCursor() to hide the mouse cursor
   (if and when the app needs to do so).  *If this cursor resource is not
   included, mouse-position reporting may fail if and when the cursor is
   hidden, due to possible bugs/design-oddities in Windows itself.*

To include these files for C/C++ projects:

1. right-click on your project (again, in Visual C++'s Solution Explorer),
   navigate to "Add", then choose "Existing Item...".
2. navigate to the directory containing SDL's source code, then into its
   subdirectory, 'src/main/winrt/'.  Select, then add, the following files:
   - `SDL3-WinRTResources.rc`
   - `SDL3-WinRTResource_BlankCursor.cur`
3. For the next step you need a C++ source file.
   - If your standard main() function is implemented in a **C++** source file,
     use that file.
   - If your standard main() function is implemented in a **plain C** source file,
     create an empty .cpp source file (e.g. `main.cpp`) that only contains the line
     `#include <SDL3/SDL_main.h>` and use that file instead.
4. Right click on the C++ source file from step 3 (as listed in your project),
   then click on "Properties...".
5. in the drop-down box next to "Configuration", choose, "All Configurations"
6. in the drop-down box next to "Platform", choose, "All Platforms"
7. in the left-hand list, click on "C/C++"
8. change the setting for "Consume Windows Runtime Extension" to "Yes (/ZW)".
9. click the OK button.  This will close the dialog.

**NOTE: C++/CX compilation is currently required in at least one file of your
app's project.  This is to make sure that Visual C++'s linker builds a 'Windows
Metadata' file (.winmd) for your app.  Not doing so can lead to build errors.**

For non-C++ projects, you will need to call SDL_RunApp from your language's
main function, and generate SDL3-WinRTResources.res manually by using `rc` via
the Developer Command Prompt and including it as a <Win32Resource> within the
first <PropertyGroup> block in your Visual Studio project file.

### 6. Add app code and assets

At this point, you can add in SDL-specific source code.  Be sure to include a
C-style main function (ie: `int main(int argc, char *argv[])`), or use
SDL_MAIN_USE_CALLBACKS, as on other platforms.  From there you should be able
to create a single `SDL_Window` (WinRT apps can only have one window, at
present), as well as an `SDL_Renderer`.  Direct3D will be used to draw content.
Events are received via SDL's usual event functions (`SDL_PollEvent`, etc.)  If
you have a set of existing source files and assets, you can start adding them
to the project now.  If not, or if you would like to make sure that you're
setup correctly, some short and simple sample code is provided below.


#### 6.A. ... when creating a new app

If you are creating a new app (rather than porting an existing SDL-based app),
or if you would just like a simple app to test SDL/WinRT with before trying to
get existing code working, some working SDL/WinRT code is provided below.  To
set this up:

1. right click on your app's project
2. select Add, then New Item.  An "Add New Item" dialog will show up.
3. from the left-hand list, choose "Visual C++"
4. from the middle/main list, choose "C++ File (.cpp)"
5. near the bottom of the dialog, next to "Name:", type in a name for your
source file, such as, "main.cpp".
6. click on the Add button.  This will close the dialog, add the new file to
your project, and open the file in Visual C++'s text editor.
7. Copy and paste the following code into the new file, then save it.

```c
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

int main(int argc, char **argv)
{
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    SDL_Event evt;
    bool keep_going = true;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return 1;
    } else if (!SDL_CreateWindowAndRenderer("Hello SDL", 0, 0, SDL_WINDOW_FULLSCREEN, &window, &renderer)) {
        return 1;
    }

    while (keep_going) {
        while (SDL_PollEvent(&evt)) {
            if (evt.type == SDL_EVENT_QUIT) {
                keep_going = false;
            } else if ((evt.type == SDL_EVENT_KEY_DOWN) && (evt.key.key == SDLK_ESCAPE)) {
                keep_going = false;
            }
        }

        SDL_SetRenderDrawColor(renderer, 0, 255, 0, 255);
        SDL_RenderClear(renderer);
        SDL_RenderPresent(renderer);
    }

    SDL_Quit();
    return 0;
}
```

#### 6.B. Adding code and assets

If you have existing code and assets that you'd like to add, you should be able
to add them now.  The process for adding a set of files is as such.

1. right click on the app's project
2. select Add, then click on "Existing Item..."
3. open any source, header, or asset files as appropriate.  Support for C and
C++ is available.

Do note that WinRT only supports a subset of the APIs that are available to
Win32-based apps.  Many portions of the Win32 API and the C runtime are not
available.

A list of unsupported C runtime functions can be found at
<https://learn.microsoft.com/en-us/cpp/cppcx/crt-functions-not-supported-in-universal-windows-platform-apps>

General information on using the C runtime in WinRT can be found at
<https://learn.microsoft.com/en-us/cpp/porting/how-to-use-existing-cpp-code-in-a-universal-windows-platform-app>

A list of supported Win32 APIs for UWP apps can be found at
<https://learn.microsoft.com/en-us/uwp/win32-and-com/win32-and-com-for-uwp-apps>


### 7. Build and run your app

Your app project should now be setup, and you should be ready to build your app.
To run it on the local machine, make sure the drop-down menu in Visual C++'s
toolbar that lists debug targets says, "Local Machine", then open the Debug
menu and choose "Start Debugging".  This will build your app, deploy it, then
run it.  If your app uses a fullscreen window, press the Windows key to switch
out of it.


#### 7.A. Running apps on Xbox

To build and run the app on an Xbox One or Xbox Series X|S console, you'll
need to:

- put the console in Developer Mode, using the "Xbox Dev Mode" app from the
  Microsoft Store.  This needs a Microsoft account that is registered as a
  developer in Partner Center.
- change a few options on the development machine, to make sure Visual C++
  knows how to find the console (on the network).

To setup Visual C++ to launch your app on an Xbox:

1. make sure the console is in Dev Mode, and that it's on the same IP network
   as your development machine.  The console's IP address is shown in the
   "Dev Home" app.
2. from Visual C++'s toolbar, make sure the platform is set to "x64".
3. make sure Visual C++ knows the IP address of the console.  To do this:
    1. open the app project's properties
    2. select "Debugging"
    3. set "Debugger to launch" to "Remote Machine"
    4. next to "Machine Name", enter the IP address of the console
    5. set "Authentication Type" to "Universal (Unencrypted Protocol)"
    6. click "OK"
4. build and run the app (from Visual C++).  The first time you do this, Visual
   C++ asks for a PIN to pair with the console.  Select "Pair with Visual
   Studio" in Dev Home to get one.


## Troubleshooting

### Build fails with message, "error LNK2038: mismatch detected for 'vccorlib_lib_should_be_specified_before_msvcrt_lib_to_linker'"

Try adding the following to your linker flags.  In MSVC, this can be done by
right-clicking on the app project, navigating to Configuration Properties ->
Linker -> Command Line, then adding them to the Additional Options
section.

For Release builds / MSVC-Configurations, add:

```
/nodefaultlib:vccorlib /nodefaultlib:msvcrt vccorlib.lib msvcrt.lib
```

For Debug builds / MSVC-Configurations, add:

```
/nodefaultlib:vccorlibd /nodefaultlib:msvcrtd vccorlibd.lib msvcrtd.lib
```


### Mouse-motion events fail to get sent, or SDL_GetMouseState() fails to return updated values

This may be caused by a bug in Windows itself, whereby hiding the mouse
cursor can cause mouse-position reporting to fail.

SDL provides a workaround for this, but it requires that an app links to a
set of Win32-style cursor image-resource files.  A copy of suitable resource
files can be found in `src/main/winrt/`.  Adding them to an app's Visual C++
project file should be sufficient to get the app to use them.


### SDL's Visual Studio project file fails to open, with message, "The system can't find the file specified."

This can be caused for any one of a few reasons, which Visual Studio can
report, but won't always do so in an up-front manner.

To help determine why this error comes up:

1. open a copy of Visual Studio without opening a project file.  This can be
   accomplished via Windows' Start Menu, among other means.
2. show Visual Studio's Output window.  This can be done by going to VS'
   menu bar, then to View, and then to Output.
3. try opening the SDL project file directly by going to VS' menu bar, then
   to File, then to Open, then to Project/Solution.  When a File-Open dialog
   appears, open the SDL project (such as the one in SDL's source code, at
   `VisualC-WinRT/SDL/SDL.vcxproj`).
4. after attempting to open SDL's Visual Studio project file, additional error
   information will be output to the Output window.

If Visual Studio reports (via its Output window) that the project:

"could not be loaded because it's missing install components. To fix this launch Visual Studio setup with the following selections:
Microsoft.VisualStudio.ComponentGroup.UWP.VC"

... then you will need to re-launch Visual Studio's installer, and make sure that
the workload for "Universal Windows Platform development" is checked, and that its
optional component, "C++ (v145) Universal Windows Platform tools" is also checked.
While you are there, also make sure that a Windows SDK is checked.  After making sure these items are checked as-appropriate,
install them.

Once you install these components, try re-launching Visual Studio, and re-opening
the SDL project file.  If you still get the error dialog, try using the Output
window, again, seeing what Visual Studio says about it.


### Game controllers / joysticks aren't working!

Windows only permits certain game controllers and joysticks to work within
WinRT / UWP apps.  Even if a game controller or joystick works in a Win32
app, that device is not guaranteed to work inside a WinRT / UWP app.

According to Microsoft, "Xbox compatible controllers" should work inside
UWP apps, potentially with more working in the future.  This includes, but
may not be limited to, Microsoft-made Xbox controllers and USB adapters.
(Source: https://social.msdn.microsoft.com/Forums/en-US/9064838b-e8c3-4c18-8a83-19bf0dfe150d/xinput-fails-to-detect-game-controllers?forum=wpdevelop)


### The app is suspended when the B button is pressed on Xbox

The B button sends a back-button event, and Xbox suspends apps that don't
handle it.  SDL handles it on Xbox by default, so check that your app isn't
setting `SDL_HINT_WINRT_HANDLE_BACK_BUTTON` to "0".
