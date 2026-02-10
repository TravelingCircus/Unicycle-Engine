#pragma once

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>
#include <SDL3/SDL_vulkan.h>
#include "glm.hpp"

#include "Common.h"
#include "Platform.h"
#include "ResourceSystem.h"

#define FRAMES_IN_FLIGHT 3

#define MAX_DRAWN_ENTITIES 1024

#define MAX_TEXTURE_COUNT 1024
#define MAX_TEXTURE_SIZE (4096*4096*4*8)
#define MAX_MESH_VERTICES 65536
#define MAX_MESH_COUNT 256
typedef u16 VertexIndex;

#define VK_ASSERT(VkCall) Assert(VkCall == VK_SUCCESS) //TODO(nashek): implement

typedef u64 ResourceId;

struct GeometryVertex
{
	glm::vec3 Position;
	glm::vec2 UV;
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