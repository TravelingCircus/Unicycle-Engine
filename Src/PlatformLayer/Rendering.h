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
#include "Input.h"

#define FRAMES_IN_FLIGHT 3

#define MAX_LIGHTS 128
#define MAX_SHADOW_CASTERS 64
#define SHADOWMAP_ATLAS_SIZE 4096
#define SPOT_SHADOWMAP_SIZE 1024

#define MAX_TEXTURE_MIPS 12
#define MAX_TEXTURE_COUNT 1024
#define MAX_TEXTURE_SIZE (4096*4096*4)
#define MAX_MESH_VERTICES 65536
#define MAX_MESH_COUNT 256

#define POST_BLUR_LEVELS 6

#define RENDER_TARGET_DELETION_QUEUE_SIZE 64

#define GIZMOS_MAX_MESH_VERTICES 1024
#define GIZMOS_MAX_MESH_INDICES 1024
#define MAX_DEBUG_LINES_PER_FRAME 1024

#define VK_ASSERT(VkCall) Assert(VkCall == VK_SUCCESS)

#ifdef DEBUG														 \
#define VK_DEBUG_NAME(targetObject, name)							 \
{VkDebugUtilsObjectNameInfoEXT nameInfo{};							 \
nameInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT; \
nameInfo.objectType = VK_OBJECT_TYPE_BUFFER;						 \
nameInfo.objectHandle = (uint64_t)(targetObject);					 \
nameInfo.pObjectName = name;							  			 \
funcVkSetDebugUtilsObjectNameEXT (renderer->Core.Device, &nameInfo);} 
#else
#define VK_DEBUG_NAME(targetObject, name) 
#endif

struct RenderPacket
{
	Mesh* Mesh;
	Material* Material;
	u32 ID;
	glm::mat4 Transform;
};

typedef u32 RenderTargetFlags;
enum RenderTargetFlags_ : u32
{
	RenderTargetFlags_None					= 0,
	
	RenderTargetFlags_SwapchainImage		= BIT(0),
	RenderTargetFlags_CreateMips			= BIT(1),
	
	RenderTargetFlags_TransferSource		= BIT(5),
	RenderTargetFlags_TransferDestination	= BIT(6),
	RenderTargetFlags_Sampled				= BIT(7),
	RenderTargetFlags_StorageImage			= BIT(8),

	RenderTargetFlags_RegisterWithImGui		= BIT(15),
};

enum RenderTargetType
{
	RenderTargetType_Color,
	RenderTargetType_Depth,
};

struct RenderTarget
{
	RenderTargetType Type;
	RenderTargetFlags Flags;
	
	VkFormat Format;
	glm::ivec2 Size;
	u32 MipCount;

	u32 DestroyFrame;
	
	RenderTarget* Next;

	struct
	{
		VkImage Image;
		VkImageView ImageViews[MAX_TEXTURE_MIPS];
		VkDeviceMemory Memory;

		VkDescriptorSet ImGuiDescriptorSet;

	}Frames[FRAMES_IN_FLIGHT];
};

struct Camera
{
	glm::vec3 Position;
	glm::quat Orientation;
	f32 FovDegrees;

	Rect Viewport;
	bool RenderToSwapchain;
};

#define RenderList_VALUES() \
	X(Opaque		, 1024)				  \
	X(Transparent	, 512 )				  \
	X(Gizmos        , 256 )				  \
	X(GizmoLines    , 512 )				  \
	X(GizmoLinesFat , 512 )				  \
	X(Outlines		, 1024)				  \
	X(RoomTriangles	, 64  )					

typedef u32 RenderListIndex;
enum RenderListIndex_ : u32
{
#define X(name, maxDraws) RenderListIndex_##name,
	RenderList_VALUES()
#undef X
	RenderListIndex_COUNT,
};

struct RenderList
{
	u32 Capacity;
	u32 Count;
	RenderPacket* Packets;

	u64 DrawCommandOffset;
};

enum SamplerIndex
{
	SamplerIndex_LinearClamp    = 0,
	SamplerIndex_NearestClamp   = 1,
	SamplerIndex_ShadowmapClamp = 2,
};

struct Renderer
{
	struct
	{
		RenderTarget Swapchain;
		RenderTarget Depth;
		RenderTarget IdPick;
		RenderTarget ColorA;
		RenderTarget ColorB;
		RenderTarget PyramidA;
		RenderTarget PyramidB;
		RenderTarget ShadowMap;

		RenderTarget* FrameBufferOutput;

		Pool* DeletePool;
		RenderTarget* DeletionQueue;
	} Targets;

	RenderList RenderLists[RenderListIndex_COUNT];
	u32 PacketCapacity;
	RenderPacket* Packets;

	Light GlobalLight;
	u32 LightCount;
	Light* Lights;

	VkFormat SwapchainFormat;
	VkFormat DepthFormat;
	VkFormat IdPickFormat;
	VkFormat ColorFormat;

	glm::vec3 ClearColor;

	u32 SwapchainSize;

	VkCommandBuffer CommandBuffers[FRAMES_IN_FLIGHT];
	VkFence FrameFences[FRAMES_IN_FLIGHT];
	VkSemaphore ImageAvailableSemaphores[FRAMES_IN_FLIGHT];
	VkSemaphore RenderFinishedSemaphores[FRAMES_IN_FLIGHT];

	glm::vec4 OutlineColor;

	struct
	{
		VkSwapchainKHR VkSwapchain;

		RenderList OpaqueRenderList;
		RenderList TransparentRenderList;
		RenderList GizmoRenderList;
		RenderList OutlineRenderList;

		VkDebugUtilsMessengerEXT DebugMessenger;
		VkInstance VkInstance;
		VkPhysicalDevice PhysicalDevice;
		VkDevice Device;
		i32 QueueFamilyIndex;
		VkQueue Queue;
		VkSurfaceKHR Surface;
		VkCommandPool CommandPool;

		PFN_vkCmdSetColorWriteEnableEXT VkCmdSetColorWriteEnableEXT;

		VkSampler Samplers[3]; // 0=linear_clamp; 1=nearest_clamp; 2=shadowmap_clamp

		VkDescriptorPool PersistentDescriptorPool;
		VkDescriptorSetLayout GlobalDescriptorSetLayout;
		VkDescriptorSet GlobalDescriptorSet;

		VkDescriptorSetLayout GeometryDescriptorSetLayout;
		VkDescriptorSet GeometryDescriptorSet;
		VkPipelineLayout GeometryPipelineLayout;
		VkPipeline OpaquePipeline;
		VkPipeline TransparentPipeline;
		VkPipeline GizmoHandlesPipeline;
		VkPipeline RoomTrianglesPipeline;
		VkPipeline RoomWireframePipeline;
		VkPipeline ShadowMapPipeline;
		VkPipeline DebugLinePipeline;
		VkPipeline SilhuettePipelineFront;
		VkPipeline SilhuettePipelineBack;

		VkDescriptorSetLayout ShadowMapDescriptorSetLayout;
		VkDescriptorSet ShadowMapDescriptorSets[FRAMES_IN_FLIGHT];

		VkDescriptorSetLayout OutlineMergeDescriptorSetLayout;
		VkDescriptorSet OutlineMergeDescriptorSets[FRAMES_IN_FLIGHT];
		VkDescriptorSet OutlineBlurDescriptorSets[FRAMES_IN_FLIGHT];
		VkPipelineLayout OutlineMergePipelineLayout;
		VkPipeline OutlineMergePipeline;
		Material OutlineMaterial;

		VkDescriptorSetLayout BloomPrepassDescriptorSetLayout;
		VkDescriptorSet BloomPrepassDescriptorSets[FRAMES_IN_FLIGHT];
		VkPipelineLayout BloomPrepassPipelineLayout;
		VkPipeline BloomPrepassPipeline;

		VkDescriptorSetLayout BlurDownDescriptorSetLayout;
		VkPipelineLayout BlurDownPipelineLayout;
		VkDescriptorSet BlurDownHorizontalDescriptorSets[FRAMES_IN_FLIGHT];
		VkDescriptorSet BlurDownVerticalDescriptorSets[FRAMES_IN_FLIGHT];
		VkPipeline BlurDownHorizontalPipeline;
		VkPipeline BlurDownVerticalPipeline;

		VkDescriptorSetLayout BlurUpDescriptorSetLayout;
		VkDescriptorSet BlurUpDescriptorSets[FRAMES_IN_FLIGHT];
		VkPipelineLayout BlurUpPipelineLayout;
		VkPipeline BlurUpPipeline;

		VkDescriptorSetLayout UberPostDescriptorSetLayout;
		VkDescriptorSet UberPostDescriptorSets[FRAMES_IN_FLIGHT];
		VkPipelineLayout UberPostPipelineLayout;
		VkPipeline UberPostPipeline;

		struct
		{
			VkDeviceMemory VertexMemory;
			VkBuffer VertexBuffer;
			u64 VertexBufferSize;
			u64 VertexBufferAllocated;

			VkDeviceMemory IndexMemory;
			VkBuffer IndexBuffer;
			u64 IndexBufferSize;
			u64 IndexBufferAllocated;

			u64 StagingBufferSize;
			void* MappedStagingMemory;
			VkDeviceMemory StagingMemory;
			VkBuffer StagingBuffer;
		} GeometryArena;

		struct
		{
			u32 Slots;
			u32 Allocated;

			u64 StagingBufferSize;
			void* MappedStagingMemory;
			VkDeviceMemory StagingMemory;
			VkBuffer StagingBuffer;
		} TextureArena;

		struct
		{
			VkDeviceMemory Memory;
			VkBuffer Buffer;
			void* MappedMemory;
			u64 Stride;
			VkDeviceAddress Offsets[FRAMES_IN_FLIGHT][1 + MAX_SHADOW_CASTERS];
		} UniformBuffer;

		struct
		{
			VkDeviceMemory Memory;
			VkBuffer Buffer;
			u32 PartitionCount;
			u64 PartitionSize;
			VkDrawIndexedIndirectCommand* MappedMemory;
			VkDeviceAddress Offsets[FRAMES_IN_FLIGHT];
		} IndirectBuffer;

		struct
		{
			u32 PartitionCount;
			u64 PartitionSize;
			void* MappedBuffer;
			VkDeviceMemory Memory;
			VkBuffer Buffer;
		} DrawBuffer;

		struct
		{
			void* MappedBuffer;
			VkDeviceMemory Memory;
			VkBuffer Buffer;
			u32 PartitionCount;
			u64 PartitionSize;
			VkDeviceAddress Offsets[FRAMES_IN_FLIGHT];
		} LightArena;

		struct
		{
			void* MappedBuffer;
			VkDeviceMemory Memory;
			VkBuffer Buffer;
			u32 PartitionCount;
			u64 PartitionSize;
			VkDeviceAddress Offsets[FRAMES_IN_FLIGHT];
		} LightIndexArena;

		struct 
		{
			u32* MappedBuffer;
			VkDeviceMemory Memory;
			VkBuffer Buffer;
		} IdPickBuffer;

		struct
		{
			u32 LineCountLeft;
			u32 LineCountRight;
			GeometryVertex* VertexBuffer;
			VertexIndex* IndexBuffer;

			AssetHandle LeftMeshes[FRAMES_IN_FLIGHT];
			AssetHandle RightMeshes[FRAMES_IN_FLIGHT];

		} DebugLineBuffer;

		struct
		{
			u32 VertexCount;
			GeometryVertex* VertexBuffer;
			u32 IndexCount;
			VertexIndex* IndexBuffer;

			AssetHandle Meshes[FRAMES_IN_FLIGHT];

		} GizmoMeshBuffer;

	} Core;

	u64 CurrentFrame;
	u64 CurrentFrameIndex;

	SDL_Window* Window;
};

void Renderer_Init(SDL_Window* window);
void Renderer_EnqueueDraw(RenderPacket* packets, u32 packetCount, RenderListIndex list); // NOTE(nashik): packets are copied on renderer's side
void Renderer_EnqueueOutline(RenderPacket* packets, u32 packetCount);
void Renderer_EnqueueLight(Light* light);
void Renderer_RenderFrame(Camera* camera);
void Renderer_Dispose();

void Renderer_UploadTexture(Texture* texture, u8* pixels, u64 pixelsSize, bool createImTextureRef = false);
void Renderer_UploadMesh(Mesh* mesh, GeometryVertex* vertices, u64 vertexCount, VertexIndex* indices, u64 indexCount);

const static glm::vec4 white = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
const static glm::vec4 red   = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
const static glm::vec4 green = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f);
const static glm::vec4 blue  = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
void Debug_Line(glm::vec3 positionA, glm::vec3 positionB, glm::vec3 color = green);
void Debug_Line(glm::vec3 positionA, glm::vec3 positionB, glm::vec3 color, bool fat);
void Debug_Line(glm::vec3 positionA, glm::vec3 positionB, glm::vec4 colorA, glm::vec4 colorB, u32 id, bool fat);
void Debug_Arrow(glm::vec3 pointA, glm::vec3 pointB, glm::vec3 color, f32 arrowHeadWidth = 0.05f, f32 arrowHeadHeight = 0.1f, bool fat = false, bool bidirectional = false);
void Debug_Cube(glm::vec3 position, glm::quat rotation, glm::vec3 extends, glm::vec4 color);
void Debug_Sphere(glm::vec3 position, glm::quat rotation, f32 radius, glm::vec4 color);
void Debug_Mesh(GeometryVertex* vertices, u32 vertexCount, VertexIndex* indices, u32 indexCount);

u32 Renderer_PickBufferValue();
RenderPacket* Renderer_PackPrefabRenderPackets(EntityHandle prefabHandle, glm::mat4* worldTRS, Arena* arena, u32* outCount);

Ray Camera_MousePixelPositionToWorldRay(Camera* camera, glm::vec2 mouse);