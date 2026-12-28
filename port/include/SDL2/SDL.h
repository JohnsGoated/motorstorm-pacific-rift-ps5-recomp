/* The small part of SDL2's interface that ps3recomp and the port use, for the PS5: one full-screen "window" (the TV), the first user's controller,
 * the main sound output. Written for this port (ps5_sdl.c holds the code); names and values follow SDL2's public interface so the callers stay unchanged. */
#ifndef PS5_SDL_H
#define PS5_SDL_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint8_t Uint8; typedef int16_t Sint16; typedef uint16_t Uint16; typedef int32_t Sint32; typedef uint32_t Uint32; typedef uint64_t Uint64;
typedef enum { SDL_FALSE = 0, SDL_TRUE = 1 } SDL_bool;
typedef struct SDL_Window SDL_Window; typedef struct { int x, y, w, h; } SDL_Rect;
typedef struct { Uint32 format; int w, h, refresh_rate; void* driverdata; } SDL_DisplayMode;
#define SDL_INIT_AUDIO 0x10u
#define SDL_INIT_VIDEO 0x20u
#define SDL_INIT_JOYSTICK 0x200u
#define SDL_INIT_GAMECONTROLLER 0x2000u
#define SDL_WINDOW_FULLSCREEN 0x1u
#define SDL_WINDOW_SHOWN 0x4u
#define SDL_WINDOW_RESIZABLE 0x20u
#define SDL_WINDOW_MAXIMIZED 0x80u
#define SDL_WINDOW_FULLSCREEN_DESKTOP 0x1001u
#define SDL_WINDOW_ALLOW_HIGHDPI 0x2000u
#define SDL_WINDOW_VULKAN 0x10000000u
#define SDL_WINDOWPOS_CENTERED 0x2FFF0000
#define SDL_WINDOWPOS_CENTERED_DISPLAY(x) (0x2FFF0000 | (x))
#define SDL_HINT_VIDEODRIVER "SDL_VIDEODRIVER"
#define SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS "SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS"
#define SDL_TICKS_PASSED(a, b) ((Sint32)((b) - (a)) <= 0)
enum { SDL_QUIT = 0x100, SDL_WINDOWEVENT = 0x200, SDL_KEYDOWN = 0x300, SDL_KEYUP = 0x301, SDL_MOUSEMOTION = 0x400, SDL_JOYAXISMOTION = 0x600, SDL_JOYDEVICEADDED = 0x605, SDL_JOYDEVICEREMOVED = 0x606,
       SDL_CONTROLLERDEVICEADDED = 0x653, SDL_CONTROLLERDEVICEREMOVED = 0x654 };
enum { SDLK_RETURN = 13, SDLK_ESCAPE = 27, SDLK_F10 = 0x40000043, SDLK_F11 = 0x40000044 };
#define KMOD_ALT 0x300
typedef Sint32 SDL_JoystickID; typedef Sint32 SDL_Keycode; typedef struct { Uint8 data[16]; } SDL_JoystickGUID;
typedef struct { Sint32 scancode; SDL_Keycode sym; Uint16 mod; Uint32 unused; } SDL_Keysym;
typedef struct { Uint32 type, timestamp, windowID; Uint8 state, repeat, p2, p3; SDL_Keysym keysym; } SDL_KeyboardEvent;
typedef struct { Uint32 type, timestamp, windowID; Uint8 event, p1, p2, p3; Sint32 data1, data2; } SDL_WindowEvent;
typedef union { Uint32 type; SDL_KeyboardEvent key; SDL_WindowEvent window; Uint8 padding[56]; } SDL_Event;
typedef enum { SDL_ADDEVENT, SDL_PEEKEVENT, SDL_GETEVENT } SDL_eventaction;
int SDL_InitSubSystem(Uint32); void SDL_QuitSubSystem(Uint32); Uint32 SDL_WasInit(Uint32); const char* SDL_GetError(void); int SDL_SetHint(const char*, const char*);
Uint32 SDL_GetTicks(void); void SDL_Delay(Uint32);
int SDL_PollEvent(SDL_Event*); int SDL_PeepEvents(SDL_Event*, int, SDL_eventaction, Uint32, Uint32);
SDL_Window* SDL_CreateWindow(const char*, int, int, int, int, Uint32); void SDL_DestroyWindow(SDL_Window*); void SDL_GetWindowSize(SDL_Window*, int*, int*); void SDL_SetWindowSize(SDL_Window*, int, int);
void SDL_SetWindowPosition(SDL_Window*, int, int); int SDL_SetWindowFullscreen(SDL_Window*, Uint32); Uint32 SDL_GetWindowFlags(SDL_Window*); void SDL_RestoreWindow(SDL_Window*); int SDL_GetWindowDisplayIndex(SDL_Window*);
int SDL_GetNumVideoDisplays(void); int SDL_GetDisplayUsableBounds(int, SDL_Rect*); const char* SDL_GetCurrentVideoDriver(void); const char* SDL_GetDisplayName(int); int SDL_GetCurrentDisplayMode(int, SDL_DisplayMode*);
typedef struct SDL_GameController SDL_GameController;
typedef enum { SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY, SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_CONTROLLER_AXIS_MAX } SDL_GameControllerAxis;
typedef enum { SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_GUIDE, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK,
               SDL_CONTROLLER_BUTTON_RIGHTSTICK, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_MAX } SDL_GameControllerButton;
int SDL_NumJoysticks(void); SDL_bool SDL_IsGameController(int); SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int); SDL_JoystickGUID SDL_JoystickGetDeviceGUID(int); void SDL_LockJoysticks(void); void SDL_UnlockJoysticks(void);
SDL_GameController* SDL_GameControllerOpen(int); SDL_GameController* SDL_GameControllerFromInstanceID(SDL_JoystickID); void SDL_GameControllerClose(SDL_GameController*); SDL_bool SDL_GameControllerGetAttached(SDL_GameController*); const char* SDL_GameControllerName(SDL_GameController*);
void SDL_GameControllerUpdate(void); Uint8 SDL_GameControllerGetButton(SDL_GameController*, SDL_GameControllerButton); Sint16 SDL_GameControllerGetAxis(SDL_GameController*, SDL_GameControllerAxis); SDL_bool SDL_GameControllerHasRumble(SDL_GameController*); int SDL_GameControllerRumble(SDL_GameController*, Uint16, Uint16, Uint32);
typedef Uint32 SDL_AudioDeviceID; typedef Uint16 SDL_AudioFormat; typedef void (*SDL_AudioCallback)(void*, Uint8*, int);
#define AUDIO_F32SYS 0x8120
typedef struct { int freq; SDL_AudioFormat format; Uint8 channels, silence; Uint16 samples, padding; Uint32 size; SDL_AudioCallback callback; void* userdata; } SDL_AudioSpec;
SDL_AudioDeviceID SDL_OpenAudioDevice(const char*, int, const SDL_AudioSpec*, SDL_AudioSpec*, int); void SDL_CloseAudioDevice(SDL_AudioDeviceID); void SDL_PauseAudioDevice(SDL_AudioDeviceID, int); int SDL_QueueAudio(SDL_AudioDeviceID, const void*, Uint32); Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID);
#ifndef SDL_zero
#define SDL_zero(x) __builtin_memset(&(x), 0, sizeof(x))
#endif
#define SDL_memset __builtin_memset
#ifdef __cplusplus
}
#endif
#endif
