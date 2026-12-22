/* the names of SDL3 that engine/pc/input.cpp takes, over SDL2, for a build
 * whose system brings SDL2 alone. a button's name is SDL3's, by its place,
 * and SDL2's is taken too */
#ifndef ENGINE_GLES_SDL3_SDL_H
#define ENGINE_GLES_SDL3_SDL_H

#include <SDL2/SDL.h>

typedef SDL_GameController SDL_Gamepad;
typedef SDL_GameControllerButton SDL_GamepadButton;
typedef SDL_GameControllerAxis SDL_GamepadAxis;

#define SDL_GAMEPAD_BUTTON_INVALID SDL_CONTROLLER_BUTTON_INVALID
#define SDL_GAMEPAD_BUTTON_SOUTH SDL_CONTROLLER_BUTTON_A
#define SDL_GAMEPAD_BUTTON_EAST SDL_CONTROLLER_BUTTON_B
#define SDL_GAMEPAD_BUTTON_WEST SDL_CONTROLLER_BUTTON_X
#define SDL_GAMEPAD_BUTTON_NORTH SDL_CONTROLLER_BUTTON_Y
#define SDL_GAMEPAD_BUTTON_START SDL_CONTROLLER_BUTTON_START
#define SDL_GAMEPAD_BUTTON_DPAD_UP SDL_CONTROLLER_BUTTON_DPAD_UP
#define SDL_GAMEPAD_BUTTON_DPAD_DOWN SDL_CONTROLLER_BUTTON_DPAD_DOWN
#define SDL_GAMEPAD_BUTTON_DPAD_LEFT SDL_CONTROLLER_BUTTON_DPAD_LEFT
#define SDL_GAMEPAD_BUTTON_DPAD_RIGHT SDL_CONTROLLER_BUTTON_DPAD_RIGHT
#define SDL_GAMEPAD_AXIS_INVALID SDL_CONTROLLER_AXIS_INVALID
#define SDL_GAMEPAD_AXIS_LEFTX SDL_CONTROLLER_AXIS_LEFTX
#define SDL_GAMEPAD_AXIS_LEFTY SDL_CONTROLLER_AXIS_LEFTY
#define SDL_GAMEPAD_AXIS_RIGHTX SDL_CONTROLLER_AXIS_RIGHTX
#define SDL_GAMEPAD_AXIS_RIGHTY SDL_CONTROLLER_AXIS_RIGHTY
#define SDL_GAMEPAD_AXIS_LEFT_TRIGGER SDL_CONTROLLER_AXIS_TRIGGERLEFT
#define SDL_GAMEPAD_AXIS_RIGHT_TRIGGER SDL_CONTROLLER_AXIS_TRIGGERRIGHT
#define SDL_EVENT_GAMEPAD_ADDED SDL_CONTROLLERDEVICEADDED
#define SDL_EVENT_GAMEPAD_REMOVED SDL_CONTROLLERDEVICEREMOVED
/* the event's member. as in SDL3, which opens a pad an event adds, or names
 * one an event removes */
#define gdevice cdevice
#define SDL_OpenGamepad SDL_GameControllerOpen
#define SDL_CloseGamepad SDL_GameControllerClose
#define SDL_GetGamepadAxis SDL_GameControllerGetAxis
#define SDL_GetGamepadButton SDL_GameControllerGetButton
#define SDL_RumbleGamepad SDL_GameControllerRumble
#define SDL_GetGamepadAxisFromString SDL_GameControllerGetAxisFromString

inline SDL_JoystickID SDL_GetGamepadID(SDL_Gamepad *pad)
{
    return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad));
}

inline SDL_GamepadButton SDL_GetGamepadButtonFromString(const char *name)
{
    static const struct {
        const char *name;
        SDL_GamepadButton button;
    } places[] = {{"south", SDL_CONTROLLER_BUTTON_A},
                  {"east", SDL_CONTROLLER_BUTTON_B},
                  {"west", SDL_CONTROLLER_BUTTON_X},
                  {"north", SDL_CONTROLLER_BUTTON_Y}};

    for (const auto &place : places) {
        if (SDL_strcasecmp(name, place.name) == 0) {
            return place.button;
        }
    }
    return SDL_GameControllerGetButtonFromString(name);
}

/* whether a pad shakes, the one property input.cpp reads. SDL2 refuses to
 * stop a pad that can't */
#define SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN ""
inline SDL_Gamepad *SDL_GetGamepadProperties(SDL_Gamepad *pad)
{
    return pad;
}
inline bool SDL_GetBooleanProperty(SDL_Gamepad *pad, const char *, bool)
{
    return SDL_GameControllerRumble(pad, 0, 0, 0) == 0;
}

#endif
