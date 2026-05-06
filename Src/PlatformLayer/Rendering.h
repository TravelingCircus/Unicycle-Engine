#pragma once

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>
#include <SDL3/SDL_vulkan.h>
#include "imgui_impl_vulkan.h"
#include "glm.hpp"
#include "gtc/quaternion.hpp"

#include "Common.h"
#include "Platform.h"
#include "Entity.h"
#include "Assets.h"
#include "Utils.h"

#define FRAMES_IN_FLIGHT 3

#define MAX_DRAWS_OPAQUE 1024
#define MAX_DRAWS_TRANSPARENT 512
#define MAX_DRAWS_TOTAL (MAX_DRAWS_OPAQUE + MAX_DRAWS_TRANSPARENT)

#define MAX_TEXTURE_COUNT 1024
#define MAX_TEXTURE_SIZE (4096*4096*4*8)
#define MAX_MESH_VERTICES 65536
#define MAX_MESH_COUNT 256

#define MAX_DEBUG_LINES_PER_FRAME 1024

#define VK_ASSERT(VkCall) Assert(VkCall == VK_SUCCESS)

#define VK_DEBUG_NAME(targetObject, name) {VkDebugUtilsObjectNameInfoEXT nameInfo{};	\
nameInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;					\
nameInfo.objectType = VK_OBJECT_TYPE_BUFFER;						  					\
nameInfo.objectHandle = (uint64_t)targetObject;							  				\
nameInfo.pObjectName = name;							  								\
funcVkSetDebugUtilsObjectNameEXT (_device, &nameInfo);}

enum RenderStage
{
	RenderStage_Opaque = 0,
	RenderStage_AfterOpaque = 1,
	RenderStage_Transparent = 2,
	RenderStage_AfterTransparent = 3
};

struct RenderPacket
{
	Mesh* Mesh;
	Material* Material;
	EntityHandle EntityHandle;
	glm::mat4 Transform;
};

struct IdPickBuffer
{
	u32* MappedBuffer;
	VkDeviceMemory Memory;
	VkBuffer Buffer;
};

struct Camera
{
	glm::vec3 Position;
	glm::quat Orientation;
	f32 FovDegrees;
	Rect Viewport;
};

void Renderer_Init(SDL_Window* window);
void Renderer_EnqueueDraw(RenderPacket* packets, u32 packetCount, RenderStage stage); // NOTE(nashik): packets are copied on renderer's side
void Renderer_RenderFrame(Camera* camera);
void Renderer_Dispose();

void Renderer_UploadTexture(Texture* texture, u8* pixels, u64 pixelsSize, bool createImTextureRef = false);
void Renderer_UploadMesh(Mesh* mesh, GeometryVertex* vertices, u64 vertexCount, VertexIndex* indices, u64 indexCount);

const static glm::vec3 white = glm::vec3(1.0f, 1.0f, 1.0f);
const static glm::vec3 red   = glm::vec3(1.0f, 0.0f, 0.0f);
const static glm::vec3 green = glm::vec3(0.0f, 1.0f, 0.0f);
const static glm::vec3 blue  = glm::vec3(0.0f, 0.0f, 1.0f);
void Debug_Line(glm::vec3 positionA, glm::vec3 positionB, glm::vec3 color = green);

u32 Renderer_PickBufferValue();
RenderPacket* Renderer_PackPrefabRenderPackets(EntityHandle prefabId, glm::mat4* worldTRS, Memory::Arena* arena, u32* outCount);

Ray Camera_MousePixelPositionToWorldRay(Camera* camera, glm::vec2 mouse);