#pragma once

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>
#include <SDL3/SDL_vulkan.h>
#include "imgui_impl_vulkan.h"
#include "glm.hpp"
#include "gtc/quaternion.hpp"

#include "Common.h"
#include "Platform.h"
#include "ResourceSystem.h"

#define FRAMES_IN_FLIGHT 3

#define MAX_DRAWN_ENTITIES 1024

#define MAX_TEXTURE_COUNT 1024
#define MAX_TEXTURE_SIZE (4096*4096*4*8)
#define MAX_MESH_VERTICES 65536
#define MAX_MESH_COUNT 256

#define VK_ASSERT(VkCall) Assert(VkCall == VK_SUCCESS)

struct RenderPacket
{
	Mesh* mesh;
	glm::mat4 transform;
	Entity* Entity;
	u32 GpuAlbedoTextureIndex;
};

void Renderer_Init(SDL_Window* window);
void RenderFrame(RenderPacket* packets, u64 packetCount, glm::mat4 camera);
void Dispose();

void UploadTexture(Texture* texture, u8* pixels, u64 pixelsSize);
void UploadMesh(Mesh* mesh, GeometryVertex* vertices, u64 vertexCount, VertexIndex* indices, u64 indexCount);