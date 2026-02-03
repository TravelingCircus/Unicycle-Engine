#pragma once

#include <vulkan/vulkan.h>
#include <SDL3/SDL.h>

#include "Common.h"
#include "test.h"

#define MAX_TEXTURE_COUNT = 1024

typedef u64 ResourceId;

enum TextureFormat
{
	TextureFormat_RGBA32
};

struct Texture
{
	ResourceId Id;
	u64 GlobalArrayIndex;

	TextureFormat Format;
	u32 Width;
	u32 Height;
};

struct Material
{
	ResourceId Id;

};

struct Mesh
{

};

struct RenderPacket
{

};

void Init();
void Dispose();

void UploadTexture(Texture* texture, u8* bytes, u64 size);