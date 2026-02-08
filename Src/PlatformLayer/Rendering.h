#pragma once

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>
#include <SDL3/SDL_vulkan.h>

#include "Common.h"
#include "test.h"

#define FRAMES_IN_FLIGHT 3

#define MAX_TEXTURE_COUNT 1024

#define VK_ASSERT(VkCall) VkCall

typedef u64 ResourceId;

struct Texture
{
	ResourceId Id;

	u64 GlobalArrayIndex;

	VkFormat Format;
	VkImage image;
	VkImageView view;
	u32 Width;
	u32 Height;
};

struct GeometryVertex
{
	glm::vec3 Position;
	glm::vec2 UV;
};

struct GlobalTextureArray
{
	GpuArena GpuImageArena;
	VkDescriptorSetAllocateInfo
};

struct Sampler
{
	u32 foo;
};

struct GpuArena
{
	VkDeviceMemory Memory;
	VkBuffer Buffer;

	VkDeviceAddress Base;
	u64 Size;
	u64 Allocated;
};

void Init();
void Dispose();

void UploadTexture(Texture* texture, u8* bytes, u64 size);