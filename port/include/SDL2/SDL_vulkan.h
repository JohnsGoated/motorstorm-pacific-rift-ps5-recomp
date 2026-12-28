#ifndef PS5_SDL_VULKAN_H
#define PS5_SDL_VULKAN_H
#include "SDL.h"
#ifndef VULKAN_H_
#include <vulkan/vulkan.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
SDL_bool SDL_Vulkan_GetInstanceExtensions(SDL_Window*, unsigned*, const char**); SDL_bool SDL_Vulkan_CreateSurface(SDL_Window*, VkInstance, VkSurfaceKHR*); void SDL_Vulkan_GetDrawableSize(SDL_Window*, int*, int*);
#ifdef __cplusplus
}
#endif
#endif
