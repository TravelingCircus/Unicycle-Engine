#pragma once

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>
#include <SDL3/SDL_vulkan.h>

#include "Common.h"
#include "test.h"

#define FRAMES_IN_FLIGHT 3

#define MAX_TEXTURE_COUNT 1024
#define MAX_TEXTURE_SIZE 4096*4096*4*8

#define VK_ASSERT(VkCall) VkCall //TODO(nashek): implement

typedef u64 ResourceId;

struct Texture
{
	ResourceId Id;
	VkFormat Format;
	u32 Width;
	u32 Height;

	u64 GlobalArrayIndex;
	VkImage Image;
	VkImageView View;
};

struct GeometryVertex
{
	glm::vec3 Position;
	glm::vec2 UV;
};

struct Sampler
{
	u32 foo;
};

void Init(SDL_Window* window);
void Dispose();

void UploadTexture(Texture* texture, u8* pixels, u64 pixelsSize);