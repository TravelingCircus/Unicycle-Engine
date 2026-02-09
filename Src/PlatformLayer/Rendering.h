#pragma once

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>
#include <SDL3/SDL_vulkan.h>

#include "Common.h"
#include "test.h"

#define FRAMES_IN_FLIGHT 3

#define MAX_DRAWN_ENTITIES 1024

#define MAX_TEXTURE_COUNT 1024
#define MAX_TEXTURE_SIZE (4096*4096*4*8)
#define MAX_MESH_VERTICES 65536
#define MAX_MESH_COUNT 256
typedef u16 VertexIndex;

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
	VkDeviceMemory Memory;
};

struct GeometryVertex
{
	glm::vec3 Position;
	glm::vec2 UV;
};

struct Mesh
{
	ResourceId Id;

	u64 VertexOffset;
	u64 VertexSize;
	u64 IndexOffset;
	u64 IndexSize;
};

struct RenderPacket
{
	Mesh* mesh;
	glm::mat4 transform;
	u32 AlbedoTexIndex;
};

void Init(SDL_Window* window);
void RenderFrame(RenderPacket* packets, u64 packetCount);
void Dispose();

void UploadTexture(Texture* texture, u8* pixels, u64 pixelsSize);
void UploadMesh(Mesh* mesh, GeometryVertex* vertices, u64 vertexCount, VertexIndex* indices, u64 indexCount);