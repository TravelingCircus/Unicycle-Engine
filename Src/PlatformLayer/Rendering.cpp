#include "Rendering.h"
 
struct UniformData
{
	glm::mat4 ProjectionViewMatrix;
	glm::vec3 CameraPositionWorld;
	f32 TimeSeconds;
};
 
struct DrawData
{
	alignas(16) glm::mat4 ModelMat;
	glm::mat4 NormalMat;
	glm::vec4 Colour;
	u32 AlbedoTexIndex;
	u32 NormalMapTexIndex;
	u32 DetailMapTexIndex;
	u32 ID;
	ShaderType ShaderType;
	u32 LightCount;
	u32 FirstLightIndexIndex;
	u32 __padding[1];
};

struct FrameBuffer
{
	RenderTarget* PresentTarget;
	RenderTarget* SceneTarget;
	RenderTarget* ColorB;
	RenderTarget* PyramidA;
	RenderTarget* PyramidB;
	RenderTarget* IdPickTarget;
	RenderTarget* DepthTarget;
	RenderTarget* ShadowMapAtlas;
};

extern GameMemory g_GameMemory;

const char* _instanceExtensions[] =
{
#ifdef VK_VALIDATION_LAYERS
	VK_EXT_DEBUG_UTILS_EXTENSION_NAME,
#endif // DEBUG
	VK_KHR_SURFACE_EXTENSION_NAME,
};

const char* _deviceExtensions[] = 
{
	VK_KHR_SWAPCHAIN_EXTENSION_NAME,
	VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME,
	VK_KHR_SHADER_DRAW_PARAMETERS_EXTENSION_NAME,
	VK_EXT_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_EXTENSION_NAME,
	"VK_KHR_dynamic_rendering",
	VK_EXT_COLOR_WRITE_ENABLE_EXTENSION_NAME,
};

#ifdef VK_VALIDATION_LAYERS
const bool _enableValidationLayers = true;
#else
const bool _enableValidationLayers = false;
#endif

const char* _validationLayers[] =
{
	"VK_LAYER_KHRONOS_validation",
};

static RenderTarget CreateRenderTarget(RenderTargetType type, glm::uvec2 size, VkFormat format, RenderTargetFlags flags);
static void DestroyRenderTarget(RenderTarget* target);
static void ResizeRenderTarget(RenderTarget* target, glm::uvec2 size);

static bool MeshArena_Alloc(u32 vertexCount, u32 indexCount, u64* gpuVertexOffset, u64* gpuIndexOffset);
static bool MeshArena_Upload(u64 gpuVertexOffset, u64 gpuIndexOffset, GeometryVertex* vertices, u64 vertexCount, VertexIndex* indices, u64 indexCount);

static void RecreateSwapchain();
static void DestroySwapchain();

static u32 FindMemoryType(VkPhysicalDevice physicalDevice, u32 memoryTypeBits, VkMemoryPropertyFlags propertyFlags);

static VkCommandBuffer BeginSingleTimeCommands();
static void EndSingleTimeCommands(VkCommandBuffer commandBuffer);

static void TransitionImageLayout(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout, VkImageAspectFlags aspectMask = VK_IMAGE_ASPECT_COLOR_BIT);

#ifdef DEBUG
PFN_vkSetDebugUtilsObjectNameEXT funcVkSetDebugUtilsObjectNameEXT;

VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
	VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
	VkDebugUtilsMessageTypeFlagsEXT messageType,
	const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
	void* pUserData)
{
	const char* severity =
		(messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ? "ERROR" :
		(messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) ? "WARN" :
		(messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT) ? "INFO" :
		"VERBOSE";

	const char* type =
		(messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT) ? "VALIDATION" :
		(messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT) ? "PERF" :
		(messageType & VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT) ? "GENERAL" :
		"UNKNOWN";

	printf(
		"[VULKAN][%s][%s]: %s\n",
		severity,
		type,
		pCallbackData->pMessage
	);

	return VK_FALSE; //NOTE(nashik): VK_TRUE aborts the call that triggered the message
}
#endif

#define VK_BARRIER(name, vkImage, layoutOld, layoutNew, accessOld, accessNew, aspect, baseMip, mipCount)\
	name.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER; \
	name.oldLayout = layoutOld; \
	name.newLayout = layoutNew; \
	name.srcAccessMask = accessOld; \
	name.dstAccessMask = accessNew; \
	name.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; \
	name.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; \
	name.image = vkImage; \
	name.subresourceRange.aspectMask = aspect; \
	name.subresourceRange.baseMipLevel = baseMip; \
	name.subresourceRange.levelCount = mipCount; \
	name.subresourceRange.baseArrayLayer = 0; \
	name.subresourceRange.layerCount = 1; 

void Renderer_Init(SDL_Window* window)
{
	Renderer* renderer = ALLOC(g_GameMemory.PermanentArena, Renderer, 1);
	g_GameMemory.Renderer = renderer;
	*renderer = Renderer{};

	renderer->Window = window;

	// Init Render Lists
	{
#define X(name, capacity) renderer->RenderLists[RenderListIndex_##name].Capacity = capacity; renderer->PacketCapacity += capacity;
		RenderList_VALUES()
#undef X

		renderer->Packets = ALLOC(g_GameMemory.PermanentArena, RenderPacket, renderer->PacketCapacity);
		
		u32 offset = 0;
		for (u32 i = 0; i < RenderListIndex_COUNT; i++)
		{
			RenderList* list = &renderer->RenderLists[i];
			list->Packets = &renderer->Packets[offset];
			offset += list->Capacity;
		}
	}

	renderer->Lights = ALLOC(g_GameMemory.PermanentArena, Light, MAX_LIGHTS);

	renderer->Core.OutlineMaterial.ShaderType = ShaderType_Silhouette;
	renderer->OutlineColor = glm::vec4(1, 0, 0.857f, 1);

	renderer->Targets.DeletePool = Pool_InitAllocator(
		Wrap(AllocatorType_Arena, g_GameMemory.PermanentArena),
		sizeof(RenderTarget), 
		RENDER_TARGET_DELETION_QUEUE_SIZE);
	  
	renderer->IdPickFormat = VK_FORMAT_R32_UINT;
	renderer->ColorFormat = VK_FORMAT_B10G11R11_UFLOAT_PACK32;
	 
	renderer->ClearColor = glm::vec3(0.18f);
	     
#pragma region Vulkan Init (Instance/Device/Queue/Surface/CommandPool/DescriptorPool)
	{
		VkApplicationInfo applicationInfo{};
		applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		applicationInfo.pApplicationName = "Krisa";
		applicationInfo.apiVersion = VK_MAKE_API_VERSION(0, 1, 3, 0);

#ifdef DEBUG
		VkDebugUtilsMessengerCreateInfoEXT debugInfo{};
		debugInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
		debugInfo.messageSeverity =
			VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
			VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
		debugInfo.messageType =
			VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
			VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
			VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
		debugInfo.pfnUserCallback = DebugCallback;
#endif

		u32 sdlExtensionCount = 0;
		const char* const* sdlExtensions = SDL_Vulkan_GetInstanceExtensions(&sdlExtensionCount);
		u32 declaredExtensionCount = sizeof(_instanceExtensions) / sizeof(char*);
		u32 totalExtensionCount = sdlExtensionCount + declaredExtensionCount;
		const char** requiredExtensions = ALLOC(g_GameMemory.FrameArena, const char*, totalExtensionCount);
		memcpy(requiredExtensions, _instanceExtensions, sizeof(char*) * declaredExtensionCount);
		memcpy(requiredExtensions + declaredExtensionCount, sdlExtensions, sizeof(char*) * sdlExtensionCount);
		
		VkInstanceCreateInfo instanceInfo{};
		instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
#ifdef DEBUG
		instanceInfo.pNext = &debugInfo;
#endif
		instanceInfo.pApplicationInfo = &applicationInfo;
		instanceInfo.enabledExtensionCount = totalExtensionCount;
		instanceInfo.ppEnabledExtensionNames = requiredExtensions;
		instanceInfo.enabledLayerCount = sizeof(_validationLayers) / sizeof(char*);
		instanceInfo.ppEnabledLayerNames = _validationLayers;
		VK_ASSERT(vkCreateInstance(&instanceInfo, nullptr, &renderer->Core.VkInstance));

#ifdef DEBUG
		auto vkCreateDebugUtilsMessengerEXT = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(renderer->Core.VkInstance, "vkCreateDebugUtilsMessengerEXT");
		VK_ASSERT(vkCreateDebugUtilsMessengerEXT(renderer->Core.VkInstance, &debugInfo, nullptr, &renderer->Core.DebugMessenger));

		funcVkSetDebugUtilsObjectNameEXT = (PFN_vkSetDebugUtilsObjectNameEXT) vkGetInstanceProcAddr(renderer->Core.VkInstance, "vkSetDebugUtilsObjectNameEXT");
#endif

		u32 physicalDeviceCount = 0;
		VK_ASSERT(vkEnumeratePhysicalDevices(renderer->Core.VkInstance, &physicalDeviceCount, nullptr));
		VkPhysicalDevice* physicalDevices = ALLOC(g_GameMemory.FrameArena, VkPhysicalDevice, physicalDeviceCount);
		VK_ASSERT(vkEnumeratePhysicalDevices(renderer->Core.VkInstance, &physicalDeviceCount, physicalDevices));
		renderer->Core.PhysicalDevice = physicalDevices[0]; //TODO properly select device

		u32 queueFamilyPropertyCount = 0;
		vkGetPhysicalDeviceQueueFamilyProperties(renderer->Core.PhysicalDevice, &queueFamilyPropertyCount, nullptr);
		Assert(queueFamilyPropertyCount > 0);
		VkQueueFamilyProperties* queueFamilyProperties = ALLOC(g_GameMemory.FrameArena, VkQueueFamilyProperties, queueFamilyPropertyCount);
		vkGetPhysicalDeviceQueueFamilyProperties(renderer->Core.PhysicalDevice, &queueFamilyPropertyCount, queueFamilyProperties);

		VkQueueFlags requiredQueueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT | VK_QUEUE_COMPUTE_BIT;
		renderer->Core.QueueFamilyIndex = -1;
		for (u32 i = 0; i < queueFamilyPropertyCount; i++)
		{
			if ((queueFamilyProperties[i].queueFlags & requiredQueueFlags) == requiredQueueFlags)
			{
				renderer->Core.QueueFamilyIndex = i;
				break;
			}
		}
		Assert(renderer->Core.QueueFamilyIndex >= 0);

		f32 queuePriority = 1.0f;
		VkDeviceQueueCreateInfo queueInfo{};
		queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queueInfo.queueFamilyIndex = renderer->Core.QueueFamilyIndex;
		queueInfo.queueCount = 1;
		queueInfo.pQueuePriorities = &queuePriority;

		VkPhysicalDeviceDescriptorIndexingFeatures indexingFeatures{};
		indexingFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
		indexingFeatures.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
		indexingFeatures.descriptorBindingStorageBufferUpdateAfterBind = VK_TRUE;
		indexingFeatures.descriptorBindingUniformBufferUpdateAfterBind = VK_TRUE;
		indexingFeatures.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
		indexingFeatures.shaderStorageImageArrayNonUniformIndexing = VK_TRUE;
		indexingFeatures.descriptorBindingPartiallyBound = VK_TRUE;
		indexingFeatures.runtimeDescriptorArray = VK_TRUE;

		VkPhysicalDeviceVulkan13Features v13features{};
		v13features.pNext = &indexingFeatures;
		v13features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
		v13features.dynamicRendering = VK_TRUE;

		VkPhysicalDeviceDynamicRenderingUnusedAttachmentsFeaturesEXT unusedAttachmentFeatures{};
		unusedAttachmentFeatures.pNext = &v13features;
		unusedAttachmentFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_FEATURES_EXT;
		unusedAttachmentFeatures.dynamicRenderingUnusedAttachments = VK_TRUE;

		VkPhysicalDeviceColorWriteEnableFeaturesEXT colorWriteFeatures{};
		colorWriteFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COLOR_WRITE_ENABLE_FEATURES_EXT;
		colorWriteFeatures.pNext = &unusedAttachmentFeatures;
		colorWriteFeatures.colorWriteEnable = true;

		VkPhysicalDeviceFeatures2 enabledFeatures{};
		enabledFeatures.pNext = &colorWriteFeatures;
		enabledFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
		enabledFeatures.features.samplerAnisotropy = VK_TRUE;
		enabledFeatures.features.multiDrawIndirect = VK_TRUE;
		enabledFeatures.features.independentBlend = VK_TRUE;
		enabledFeatures.features.wideLines = VK_TRUE;
		enabledFeatures.features.fillModeNonSolid = VK_TRUE;

		VkDeviceCreateInfo deviceInfo{};
		deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
		deviceInfo.pNext = &enabledFeatures;
		deviceInfo.enabledExtensionCount = (sizeof(_deviceExtensions)/sizeof(char*));
		deviceInfo.ppEnabledExtensionNames = _deviceExtensions;
		deviceInfo.queueCreateInfoCount = 1;
		deviceInfo.pEnabledFeatures = nullptr;
		deviceInfo.pQueueCreateInfos = &queueInfo;
		VK_ASSERT(vkCreateDevice(renderer->Core.PhysicalDevice, &deviceInfo, nullptr, &renderer->Core.Device));

		vkGetDeviceQueue(renderer->Core.Device, renderer->Core.QueueFamilyIndex, 0, &renderer->Core.Queue);

		renderer->Core.VkCmdSetColorWriteEnableEXT = (PFN_vkCmdSetColorWriteEnableEXT)vkGetDeviceProcAddr(renderer->Core.Device, "vkCmdSetColorWriteEnableEXT");

		bool surfaceCreateSuccess = SDL_Vulkan_CreateSurface(renderer->Window, renderer->Core.VkInstance, nullptr, &renderer->Core.Surface);
		Assert(surfaceCreateSuccess);

		VkCommandPoolCreateInfo commandPoolInfo{};
		commandPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		commandPoolInfo.queueFamilyIndex = renderer->Core.QueueFamilyIndex;
		commandPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		VK_ASSERT(vkCreateCommandPool(renderer->Core.Device, &commandPoolInfo, nullptr, &renderer->Core.CommandPool));

		// Descriptor Pool
		{
			VkDescriptorPoolSize texPoolSize{};
			texPoolSize.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
			texPoolSize.descriptorCount = MAX_TEXTURE_COUNT + 512;

			VkDescriptorPoolSize combinedPoolSize{};
			combinedPoolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			combinedPoolSize.descriptorCount = 512;

			VkDescriptorPoolSize samplerPoolSize{};
			samplerPoolSize.type = VK_DESCRIPTOR_TYPE_SAMPLER;
			samplerPoolSize.descriptorCount = (sizeof(renderer->Core.Samplers) / sizeof(VkSampler)) + 8;

			VkDescriptorPoolSize uboPoolSize{};
			uboPoolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
			uboPoolSize.descriptorCount = 512;

			VkDescriptorPoolSize ssboPoolSize{};
			ssboPoolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			ssboPoolSize.descriptorCount = 512;

			VkDescriptorPoolSize storageImagePoolSize{};
			storageImagePoolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			storageImagePoolSize.descriptorCount = 512;

			VkDescriptorPoolSize sizes[]
			{
				texPoolSize,
				combinedPoolSize,
				samplerPoolSize,
				uboPoolSize,
				ssboPoolSize,
				storageImagePoolSize,
			};

			VkDescriptorPoolCreateInfo poolInfo{};
			poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
			poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
			poolInfo.maxSets = 128;
			poolInfo.poolSizeCount = sizeof(sizes) / sizeof(VkDescriptorPoolSize);
			poolInfo.pPoolSizes = sizes;
			VK_ASSERT(vkCreateDescriptorPool(renderer->Core.Device, &poolInfo, nullptr, &renderer->Core.PersistentDescriptorPool));
		}
	}
#pragma endregion

	RecreateSwapchain();

#pragma region Graphics Pipelines
	{

#pragma region Descriptor Sets
		//Global Descriptor Set
		{	
			VkDescriptorSetLayoutBinding textureArrayBinding{};
			textureArrayBinding.binding = 0;
			textureArrayBinding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
			textureArrayBinding.descriptorCount = MAX_TEXTURE_COUNT;
			textureArrayBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

			VkDescriptorSetLayoutBinding samplerArrayBinding{};
			samplerArrayBinding.binding = 1;
			samplerArrayBinding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
			samplerArrayBinding.descriptorCount = sizeof(renderer->Core.Samplers) / sizeof(VkSampler);
			samplerArrayBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

			VkDescriptorSetLayoutBinding bindings[]
			{
				textureArrayBinding,
				samplerArrayBinding,
			};

			VkDescriptorBindingFlags bindflags[]
			{
				VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT,
				0,
			};

			VkDescriptorSetLayoutBindingFlagsCreateInfo bindFlagsInfo{};
			bindFlagsInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
			bindFlagsInfo.bindingCount = sizeof(bindflags) / sizeof(VkDescriptorBindingFlags);
			bindFlagsInfo.pBindingFlags = bindflags;

			VkDescriptorSetLayoutCreateInfo layoutInfo{};
			layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
			layoutInfo.pNext = &bindFlagsInfo;
			layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
			layoutInfo.pBindings = bindings;
			layoutInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
			VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.GlobalDescriptorSetLayout));
		}

		//Geometry Descriptr Set
		{
			VkDescriptorSetLayoutBinding uboBinding{};
			uboBinding.binding = 0;
			uboBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
			uboBinding.descriptorCount = 1;
			uboBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_VERTEX_BIT;

			VkDescriptorSetLayoutBinding drawDataBinding{};
			drawDataBinding.binding = 1;
			drawDataBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			drawDataBinding.descriptorCount = 1;
			drawDataBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_VERTEX_BIT;

			VkDescriptorSetLayoutBinding lightBufferBinding{};
			lightBufferBinding.binding = 2;
			lightBufferBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			lightBufferBinding.descriptorCount = 1;
			lightBufferBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

			VkDescriptorSetLayoutBinding lightIndexBufferBinding{};
			lightIndexBufferBinding.binding = 3;
			lightIndexBufferBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			lightIndexBufferBinding.descriptorCount = 1;
			lightIndexBufferBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

			VkDescriptorSetLayoutBinding bindings[]
			{
				uboBinding,
				drawDataBinding,
				lightBufferBinding,
				lightIndexBufferBinding,
			};

			VkDescriptorSetLayoutCreateInfo layoutInfo{};
			layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
			layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
			layoutInfo.pBindings = bindings;
			VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.GeometryDescriptorSetLayout));
		}

		//ShadowMap Descriptr Set
		{
			VkDescriptorSetLayoutBinding shadowAtlasBinding{};
			shadowAtlasBinding.binding = 0;
			shadowAtlasBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			shadowAtlasBinding.descriptorCount = 1;
			shadowAtlasBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

			VkDescriptorSetLayoutBinding bindings[]
			{
				shadowAtlasBinding,
			};

			VkDescriptorSetLayoutCreateInfo layoutInfo{};
			layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
			layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
			layoutInfo.pBindings = bindings;
			VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.ShadowMapDescriptorSetLayout));
		}

		VkDescriptorSetLayout layouts[]
		{
			renderer->Core.GlobalDescriptorSetLayout,
			renderer->Core.GeometryDescriptorSetLayout,
			renderer->Core.ShadowMapDescriptorSetLayout,
			renderer->Core.ShadowMapDescriptorSetLayout,
			renderer->Core.ShadowMapDescriptorSetLayout,
		};
		u32 layoutCount = sizeof(layouts) / sizeof(VkDescriptorSetLayout);

		VkDescriptorSet* allocatedSets = ALLOC(g_GameMemory.FrameArena, VkDescriptorSet, layoutCount);

		VkDescriptorSetAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocInfo.descriptorSetCount = layoutCount;
		allocInfo.pSetLayouts = layouts;
		allocInfo.descriptorPool = renderer->Core.PersistentDescriptorPool;
		VK_ASSERT(vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, allocatedSets));

		renderer->Core.GlobalDescriptorSet = allocatedSets[0];
		renderer->Core.GeometryDescriptorSet = allocatedSets[1];
		renderer->Core.ShadowMapDescriptorSets[0] = allocatedSets[2];
		renderer->Core.ShadowMapDescriptorSets[1] = allocatedSets[3];
		renderer->Core.ShadowMapDescriptorSets[2] = allocatedSets[4];

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = layoutCount;
		pipelineLayoutInfo.pSetLayouts = layouts;
		VK_ASSERT(vkCreatePipelineLayout(renderer->Core.Device, &pipelineLayoutInfo, nullptr, &renderer->Core.GeometryPipelineLayout));
#pragma endregion

#pragma region Pipelines
	{
		VkViewport viewport{};
		viewport.x = 0.0f;
		viewport.y = 0.0f;
		viewport.width = renderer->Targets.Swapchain.Size.x;
		viewport.height = renderer->Targets.Swapchain.Size.y;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;

		VkRect2D scissor{};
		scissor.offset = VkOffset2D{ 0, 0 };
		scissor.extent.width = renderer->Targets.Swapchain.Size.x;
		scissor.extent.height = renderer->Targets.Swapchain.Size.y;

		VkPipelineViewportStateCreateInfo viewportInfo{};
		viewportInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
		viewportInfo.viewportCount = 1;
		viewportInfo.pViewports = &viewport;
		viewportInfo.scissorCount = 1;
		viewportInfo.pScissors = &scissor;

		VkPipelineMultisampleStateCreateInfo multisamplingInfo{};
		multisamplingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
		multisamplingInfo.sampleShadingEnable = VK_FALSE;
		multisamplingInfo.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
		multisamplingInfo.minSampleShading = 1.0f;
		multisamplingInfo.pSampleMask = nullptr;
		multisamplingInfo.alphaToCoverageEnable = VK_FALSE;
		multisamplingInfo.alphaToOneEnable = VK_FALSE;

		VkDynamicState dynamicState[]
		{
			VK_DYNAMIC_STATE_VIEWPORT,
			VK_DYNAMIC_STATE_SCISSOR,
			VK_DYNAMIC_STATE_LINE_WIDTH,
			VK_DYNAMIC_STATE_COLOR_WRITE_ENABLE_EXT,
		};

		VkPipelineDynamicStateCreateInfo dynamicStateInfo{};
		dynamicStateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		dynamicStateInfo.dynamicStateCount = sizeof(dynamicState) / sizeof(VkDynamicState);
		dynamicStateInfo.pDynamicStates = dynamicState;

		//Shaders
		Shader* shader = LoadShader(
			Path_EngineAsset("shader.vert.spirv", g_GameMemory.FrameArena),
			Path_EngineAsset("shader.frag.spirv", g_GameMemory.FrameArena),
			g_GameMemory.FrameArena);

		VkShaderModule vertexShaderModule;
		VkShaderModuleCreateInfo vertexModuleInfo{};
		vertexModuleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		vertexModuleInfo.codeSize = shader->VertexSize;
		vertexModuleInfo.pCode = (u32*)shader->VertexBytes;
		vkCreateShaderModule(renderer->Core.Device, &vertexModuleInfo, nullptr, &vertexShaderModule);

		VkPipelineShaderStageCreateInfo vertShaderStageInfo{};
		vertShaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		vertShaderStageInfo.stage = VK_SHADER_STAGE_VERTEX_BIT;
		vertShaderStageInfo.module = vertexShaderModule;
		vertShaderStageInfo.pName = "main";

		VkShaderModule fragmentShaderModule;
		VkShaderModuleCreateInfo fragmentModuleInfo{};
		fragmentModuleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		fragmentModuleInfo.codeSize = shader->FragmentSize;
		fragmentModuleInfo.pCode = (u32*)shader->FragmentBytes;
		vkCreateShaderModule(renderer->Core.Device, &fragmentModuleInfo, nullptr, &fragmentShaderModule);

		VkPipelineShaderStageCreateInfo fragShaderStageInfo{};
		fragShaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		fragShaderStageInfo.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
		fragShaderStageInfo.module = fragmentShaderModule;
		fragShaderStageInfo.pName = "main";

		VkPipelineShaderStageCreateInfo shaderStages[] = { vertShaderStageInfo, fragShaderStageInfo };

		//Bindings
		VkVertexInputBindingDescription binding{};
		binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
		binding.binding = 0;
		binding.stride = sizeof(GeometryVertex);

		VkVertexInputAttributeDescription positionVertexAttribute{};
		positionVertexAttribute.binding = 0;
		positionVertexAttribute.location = 0;
		positionVertexAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
		positionVertexAttribute.offset = offsetof(GeometryVertex, Position);

		VkVertexInputAttributeDescription normalVertexAttribute{};
		normalVertexAttribute.binding = 0;
		normalVertexAttribute.location = 1;
		normalVertexAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
		normalVertexAttribute.offset = offsetof(GeometryVertex, Normal);

		VkVertexInputAttributeDescription colorVertexAttribute{};
		colorVertexAttribute.binding = 0;
		colorVertexAttribute.location = 2;
		colorVertexAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
		colorVertexAttribute.offset = offsetof(GeometryVertex, Color);

		VkVertexInputAttributeDescription uvVertexAttribute{};
		uvVertexAttribute.binding = 0;
		uvVertexAttribute.location = 3;
		uvVertexAttribute.format = VK_FORMAT_R32G32_SFLOAT;
		uvVertexAttribute.offset = offsetof(GeometryVertex, UV);

		VkVertexInputAttributeDescription vertexAttributes[]
		{
			positionVertexAttribute,
			normalVertexAttribute,
			colorVertexAttribute,
			uvVertexAttribute,
		}; 

		VkPipelineVertexInputStateCreateInfo vertexInfo{};
		vertexInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
		vertexInfo.vertexBindingDescriptionCount = 1;
		vertexInfo.pVertexBindingDescriptions = &binding;
		vertexInfo.vertexAttributeDescriptionCount = sizeof(vertexAttributes) / sizeof(VkVertexInputAttributeDescription);
		vertexInfo.pVertexAttributeDescriptions = vertexAttributes;

		VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
		inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
		inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

		VkPipelineRasterizationStateCreateInfo rasterizationInfo{};
		rasterizationInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
		rasterizationInfo.depthClampEnable = VK_FALSE;
		rasterizationInfo.rasterizerDiscardEnable = VK_FALSE;
		rasterizationInfo.polygonMode = VK_POLYGON_MODE_FILL;
		rasterizationInfo.lineWidth = 1.0f;
		rasterizationInfo.cullMode = VK_CULL_MODE_BACK_BIT;
		rasterizationInfo.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
		rasterizationInfo.depthBiasEnable = VK_FALSE;
		rasterizationInfo.depthBiasConstantFactor = 0.0f;
		rasterizationInfo.depthBiasClamp = 0.0f;
		rasterizationInfo.depthBiasSlopeFactor = 0.0f;

		VkPipelineDepthStencilStateCreateInfo depthStencilInfo{};
		depthStencilInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
		depthStencilInfo.depthTestEnable = VK_TRUE;
		depthStencilInfo.depthWriteEnable = VK_TRUE;
		depthStencilInfo.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
		depthStencilInfo.depthBoundsTestEnable = VK_FALSE;
		depthStencilInfo.minDepthBounds = 0.0f;
		depthStencilInfo.maxDepthBounds = 1.0f;
		depthStencilInfo.stencilTestEnable = VK_FALSE;
		depthStencilInfo.front = {};
		depthStencilInfo.back = {};

		VkPipelineColorBlendAttachmentState colorBlendAttachment{};
		colorBlendAttachment.blendEnable = VK_FALSE;
		colorBlendAttachment.colorWriteMask =
			VK_COLOR_COMPONENT_R_BIT
			| VK_COLOR_COMPONENT_G_BIT
			| VK_COLOR_COMPONENT_B_BIT
			| VK_COLOR_COMPONENT_A_BIT;
		colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
		colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
		colorBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
		colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

		VkPipelineColorBlendAttachmentState idPickBlendAttachment{};
		idPickBlendAttachment.blendEnable = VK_FALSE;
		idPickBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
		idPickBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
		idPickBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
		idPickBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
		idPickBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
		idPickBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
		idPickBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT;

		VkPipelineColorBlendAttachmentState blendAttachments[]
		{
			colorBlendAttachment,
			idPickBlendAttachment
		}; 

		VkPipelineColorBlendStateCreateInfo colorBlendingInfo{};
		colorBlendingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
		colorBlendingInfo.logicOpEnable = VK_FALSE;
		colorBlendingInfo.logicOp = VK_LOGIC_OP_COPY;
		colorBlendingInfo.attachmentCount = sizeof(blendAttachments) / sizeof(VkPipelineColorBlendAttachmentState);
		colorBlendingInfo.pAttachments = blendAttachments;
		colorBlendingInfo.blendConstants[0] = 0.0f;
		colorBlendingInfo.blendConstants[1] = 0.0f;
		colorBlendingInfo.blendConstants[2] = 0.0f;
		colorBlendingInfo.blendConstants[3] = 0.0f;

		VkFormat colorAttachmentFormats[]
		{
			renderer->ColorFormat,
			renderer->IdPickFormat,
		};

		VkPipelineRenderingCreateInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
		renderingInfo.colorAttachmentCount = sizeof(colorAttachmentFormats) / sizeof(VkFormat);
		renderingInfo.pColorAttachmentFormats = colorAttachmentFormats;
		renderingInfo.depthAttachmentFormat = renderer->DepthFormat;

		VkGraphicsPipelineCreateInfo pipelineInfo{};
		pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
		pipelineInfo.pNext = &renderingInfo;
		pipelineInfo.stageCount = 2;
		pipelineInfo.pStages = shaderStages;
		pipelineInfo.pVertexInputState = &vertexInfo;
		pipelineInfo.pInputAssemblyState = &inputAssembly;
		pipelineInfo.pViewportState = &viewportInfo;
		pipelineInfo.pRasterizationState = &rasterizationInfo;
		pipelineInfo.pMultisampleState = &multisamplingInfo;
		pipelineInfo.pDepthStencilState = &depthStencilInfo;
		pipelineInfo.pColorBlendState = &colorBlendingInfo;
		pipelineInfo.pDynamicState = &dynamicStateInfo;
		pipelineInfo.layout = renderer->Core.GeometryPipelineLayout;

		VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.OpaquePipeline));

#pragma region ShadowMap Pipeline
		{

			VkPipelineDepthStencilStateCreateInfo depthStencilInfo{};
			depthStencilInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
			depthStencilInfo.depthTestEnable = VK_TRUE;
			depthStencilInfo.depthWriteEnable = VK_TRUE;
			depthStencilInfo.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
			depthStencilInfo.depthBoundsTestEnable = VK_FALSE;
			depthStencilInfo.minDepthBounds = 0.0f;
			depthStencilInfo.maxDepthBounds = 1.0f;
			depthStencilInfo.stencilTestEnable = VK_FALSE;
			depthStencilInfo.front = {};
			depthStencilInfo.back = {};

			VkPipelineColorBlendStateCreateInfo colorBlendingInfo{};
			colorBlendingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;

			VkPipelineRasterizationStateCreateInfo rasterizationInfo{};
			rasterizationInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
			rasterizationInfo.depthClampEnable = VK_FALSE;
			rasterizationInfo.rasterizerDiscardEnable = VK_FALSE;
			rasterizationInfo.polygonMode = VK_POLYGON_MODE_FILL;
			rasterizationInfo.lineWidth = 1.0f;
			rasterizationInfo.cullMode = VK_CULL_MODE_BACK_BIT;
			rasterizationInfo.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; 
			rasterizationInfo.depthBiasEnable = VK_TRUE;
			rasterizationInfo.depthBiasConstantFactor = 1.0f;
			rasterizationInfo.depthBiasClamp = 0.0f;
			rasterizationInfo.depthBiasSlopeFactor = 4.0f;

			VkPipelineRenderingCreateInfo renderingInfo{}; 
			renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
			renderingInfo.colorAttachmentCount = 0;
			renderingInfo.pColorAttachmentFormats = nullptr;
			renderingInfo.depthAttachmentFormat = renderer->DepthFormat;
			 
			VkGraphicsPipelineCreateInfo pipelineInfo{};
			pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
			pipelineInfo.pNext = &renderingInfo;
			pipelineInfo.stageCount = 1;
			pipelineInfo.pStages = &vertShaderStageInfo;
			pipelineInfo.pVertexInputState = &vertexInfo;
			pipelineInfo.pInputAssemblyState = &inputAssembly;
			pipelineInfo.pViewportState = &viewportInfo;
			pipelineInfo.pRasterizationState = &rasterizationInfo;
			pipelineInfo.pMultisampleState = &multisamplingInfo;
			pipelineInfo.pDepthStencilState = &depthStencilInfo;
			pipelineInfo.pColorBlendState = &colorBlendingInfo;
			pipelineInfo.pDynamicState = &dynamicStateInfo;
			pipelineInfo.layout = renderer->Core.GeometryPipelineLayout;

			VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.ShadowMapPipeline));
		}
#pragma endregion

#pragma region Silhuette Pipelines
		{
			VkFormat colorAttachmentFormats[]
			{
				renderer->ColorFormat,
				renderer->IdPickFormat,
			};

			VkPipelineRenderingCreateInfo renderingInfo{};
			renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
			renderingInfo.colorAttachmentCount = sizeof(colorAttachmentFormats) / sizeof(VkFormat);
			renderingInfo.pColorAttachmentFormats = colorAttachmentFormats;
			renderingInfo.depthAttachmentFormat = renderer->DepthFormat;

			VkPipelineDepthStencilStateCreateInfo depthStencilInfoSilhouette = depthStencilInfo;
			depthStencilInfoSilhouette.depthWriteEnable = VK_FALSE;

			VkPipelineColorBlendAttachmentState colorBlendAttachmentSilhouette = colorBlendAttachment;

			VkPipelineColorBlendAttachmentState blendAttachments[]
			{
				colorBlendAttachmentSilhouette,
				idPickBlendAttachment
			};

			VkPipelineColorBlendStateCreateInfo colorBlendingInfoSilhouette = colorBlendingInfo;
			colorBlendingInfoSilhouette.attachmentCount = sizeof(blendAttachments) / sizeof(VkPipelineColorBlendAttachmentState);
			colorBlendingInfoSilhouette.pAttachments = blendAttachments;

			VkGraphicsPipelineCreateInfo pipelineInfo{};
			pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
			pipelineInfo.pNext = &renderingInfo; 
			pipelineInfo.stageCount = 2;
			pipelineInfo.pStages = shaderStages;
			pipelineInfo.pVertexInputState = &vertexInfo;
			pipelineInfo.pInputAssemblyState = &inputAssembly;
			pipelineInfo.pViewportState = &viewportInfo;
			pipelineInfo.pRasterizationState = &rasterizationInfo; 
			pipelineInfo.pMultisampleState = &multisamplingInfo;
			pipelineInfo.pDepthStencilState = &depthStencilInfoSilhouette;
			pipelineInfo.pColorBlendState = &colorBlendingInfoSilhouette;
			pipelineInfo.pDynamicState = &dynamicStateInfo;
			pipelineInfo.layout = renderer->Core.GeometryPipelineLayout;

			depthStencilInfoSilhouette.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
			blendAttachments[0].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_A_BIT;
			VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.SilhuettePipelineFront));

			depthStencilInfoSilhouette.depthCompareOp = VK_COMPARE_OP_GREATER;
			blendAttachments[0].colorWriteMask = VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
			VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.SilhuettePipelineBack));
		}
#pragma endregion

#pragma region Room Pipelines
		{
			VkPipelineColorBlendAttachmentState colorBlendAttachment{};
			colorBlendAttachment.blendEnable = VK_TRUE;
			colorBlendAttachment.colorWriteMask =
				VK_COLOR_COMPONENT_R_BIT
				| VK_COLOR_COMPONENT_G_BIT
				| VK_COLOR_COMPONENT_B_BIT
				| VK_COLOR_COMPONENT_A_BIT;
			colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
			colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
			colorBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
			colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

			VkPipelineColorBlendAttachmentState idPickBlendAttachment{};
			idPickBlendAttachment.blendEnable = VK_FALSE;
			idPickBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
			idPickBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
			idPickBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
			idPickBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
			idPickBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
			idPickBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
			idPickBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT;

			VkPipelineColorBlendAttachmentState blendAttachments[]
			{
				colorBlendAttachment,
				idPickBlendAttachment
			};

			VkPipelineColorBlendStateCreateInfo colorBlendingInfo{};
			colorBlendingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
			colorBlendingInfo.logicOpEnable = VK_FALSE;
			colorBlendingInfo.logicOp = VK_LOGIC_OP_COPY;
			colorBlendingInfo.attachmentCount = sizeof(blendAttachments) / sizeof(VkPipelineColorBlendAttachmentState);
			colorBlendingInfo.pAttachments = blendAttachments;
			colorBlendingInfo.blendConstants[0] = 0.0f;
			colorBlendingInfo.blendConstants[1] = 0.0f;
			colorBlendingInfo.blendConstants[2] = 0.0f;
			colorBlendingInfo.blendConstants[3] = 0.0f;

			VkGraphicsPipelineCreateInfo pipelineInfo{};
			pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
			pipelineInfo.pNext = &renderingInfo;
			pipelineInfo.stageCount = 2;
			pipelineInfo.pStages = shaderStages;
			pipelineInfo.pVertexInputState = &vertexInfo;
			pipelineInfo.pInputAssemblyState = &inputAssembly;
			pipelineInfo.pViewportState = &viewportInfo;
			pipelineInfo.pRasterizationState = &rasterizationInfo;
			pipelineInfo.pMultisampleState = &multisamplingInfo;
			pipelineInfo.pDepthStencilState = &depthStencilInfo;
			pipelineInfo.pColorBlendState = &colorBlendingInfo;
			pipelineInfo.pDynamicState = &dynamicStateInfo;
			pipelineInfo.layout = renderer->Core.GeometryPipelineLayout;

			VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.RoomTrianglesPipeline));

			VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
			inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
			inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

			VkPipelineRasterizationStateCreateInfo rasterizationInfo{};
			rasterizationInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
			rasterizationInfo.depthClampEnable = VK_FALSE;
			rasterizationInfo.rasterizerDiscardEnable = VK_FALSE;
			rasterizationInfo.polygonMode = VK_POLYGON_MODE_LINE;
			rasterizationInfo.lineWidth = 1.0f;
			rasterizationInfo.cullMode = VK_CULL_MODE_BACK_BIT;
			rasterizationInfo.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;

			pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
			pipelineInfo.pNext = &renderingInfo;
			pipelineInfo.stageCount = 2;
			pipelineInfo.pStages = shaderStages;
			pipelineInfo.pVertexInputState = &vertexInfo;
			pipelineInfo.pInputAssemblyState = &inputAssembly;
			pipelineInfo.pViewportState = &viewportInfo;
			pipelineInfo.pRasterizationState = &rasterizationInfo;
			pipelineInfo.pMultisampleState = &multisamplingInfo;
			pipelineInfo.pDepthStencilState = &depthStencilInfo;
			pipelineInfo.pColorBlendState = &colorBlendingInfo;
			pipelineInfo.pDynamicState = &dynamicStateInfo;
			pipelineInfo.layout = renderer->Core.GeometryPipelineLayout;

			VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.RoomWireframePipeline));
		}
#pragma endregion

		colorBlendAttachment.blendEnable = VK_TRUE;
		blendAttachments[0] = colorBlendAttachment;
		depthStencilInfo.depthWriteEnable = VK_FALSE;

		VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.TransparentPipeline));

		depthStencilInfo.depthWriteEnable = VK_TRUE;
		depthStencilInfo.depthTestEnable = VK_TRUE;

		VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.GizmoHandlesPipeline));

#pragma region Debug Lines Pipelines
		{
			VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
			inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
			inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;

			VkPipelineDepthStencilStateCreateInfo depthStencilInfo{};
			depthStencilInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
			depthStencilInfo.depthTestEnable = VK_FALSE;
			depthStencilInfo.depthWriteEnable = VK_FALSE;
			depthStencilInfo.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
			depthStencilInfo.depthBoundsTestEnable = VK_FALSE;
			depthStencilInfo.minDepthBounds = 0.0f;
			depthStencilInfo.maxDepthBounds = 1.0f;
			depthStencilInfo.stencilTestEnable = VK_FALSE;
			depthStencilInfo.front = {};
			depthStencilInfo.back = {};

			VkPipelineRasterizationStateCreateInfo rasterizationInfo{};
			rasterizationInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
			rasterizationInfo.depthClampEnable = VK_FALSE;
			rasterizationInfo.rasterizerDiscardEnable = VK_FALSE;
			rasterizationInfo.polygonMode = VK_POLYGON_MODE_FILL;
			rasterizationInfo.lineWidth = 2.0f;
			rasterizationInfo.cullMode = VK_CULL_MODE_BACK_BIT;
			rasterizationInfo.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
			rasterizationInfo.depthBiasEnable = VK_FALSE;
			rasterizationInfo.depthBiasConstantFactor = 0.0f;
			rasterizationInfo.depthBiasClamp = 0.0f;
			rasterizationInfo.depthBiasSlopeFactor = 0.0f;

			VkGraphicsPipelineCreateInfo pipelineInfo{};
			pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
			pipelineInfo.pNext = &renderingInfo;
			pipelineInfo.stageCount = 2;
			pipelineInfo.pStages = shaderStages;
			pipelineInfo.pVertexInputState = &vertexInfo;
			pipelineInfo.pInputAssemblyState = &inputAssembly;
			pipelineInfo.pViewportState = &viewportInfo;
			pipelineInfo.pRasterizationState = &rasterizationInfo;
			pipelineInfo.pMultisampleState = &multisamplingInfo;
			pipelineInfo.pDepthStencilState = &depthStencilInfo;
			pipelineInfo.pColorBlendState = &colorBlendingInfo;
			pipelineInfo.pDynamicState = &dynamicStateInfo;
			pipelineInfo.layout = renderer->Core.GeometryPipelineLayout;

			VK_ASSERT(vkCreateGraphicsPipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.DebugLinePipeline));
		}
#pragma endregion

		vkDestroyShaderModule(renderer->Core.Device, vertexShaderModule, nullptr);
		vkDestroyShaderModule(renderer->Core.Device, fragmentShaderModule, nullptr);
	}
#pragma endregion

	}
#pragma endregion

#pragma region Compute Pipelines
	{} // Outlines
	{
		Shader* shader = LoadShader(
			Path_EngineAsset("outline_merge.comp.spirv", g_GameMemory.FrameArena),
			g_GameMemory.FrameArena);

		VkShaderModule shaderModule;
		VkShaderModuleCreateInfo moduleInfo{};
		moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		moduleInfo.codeSize = shader->ComputeSize;
		moduleInfo.pCode = (u32*)shader->ComputeBytes;
		vkCreateShaderModule(renderer->Core.Device, &moduleInfo, nullptr, &shaderModule);

		VkPipelineShaderStageCreateInfo shaderStageInfo{};
		shaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStageInfo.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		shaderStageInfo.module = shaderModule;
		shaderStageInfo.pName = "main";

		VkDescriptorSetLayoutBinding maskBinding{};
		maskBinding.binding = 0;
		maskBinding.descriptorCount = 1;
		maskBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		maskBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding blurBinding{};
		blurBinding.binding = 1;
		blurBinding.descriptorCount = 1;
		blurBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		blurBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding sceneColorBinding{};
		sceneColorBinding.binding = 2;
		sceneColorBinding.descriptorCount = 1;
		sceneColorBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		sceneColorBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding outputBinding{};
		outputBinding.binding = 3;
		outputBinding.descriptorCount = 1;
		outputBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		outputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding bindings[] =
		{
			maskBinding,
			blurBinding,
			sceneColorBinding,
			outputBinding,
		};

		VkDescriptorSetLayoutCreateInfo layoutInfo{};
		layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
		layoutInfo.pBindings = bindings;
		VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.OutlineMergeDescriptorSetLayout));

		VkPushConstantRange pushConstantRange{};
		pushConstantRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
		pushConstantRange.offset = 0;
		pushConstantRange.size = sizeof(glm::vec4);

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = 1;
		pipelineLayoutInfo.pSetLayouts = &renderer->Core.OutlineMergeDescriptorSetLayout;
		pipelineLayoutInfo.pushConstantRangeCount = 1;
		pipelineLayoutInfo.pPushConstantRanges = &pushConstantRange;
		VK_ASSERT(vkCreatePipelineLayout(renderer->Core.Device, &pipelineLayoutInfo, nullptr, &renderer->Core.OutlineMergePipelineLayout));

		VkComputePipelineCreateInfo pipelineInfo{};
		pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
		pipelineInfo.layout = renderer->Core.OutlineMergePipelineLayout;
		pipelineInfo.stage = shaderStageInfo;

		VK_ASSERT(vkCreateComputePipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.OutlineMergePipeline));

		vkDestroyShaderModule(renderer->Core.Device, shaderModule, nullptr);

		// ====== Descriptor Sets ======

		{
			VkDescriptorSetLayout descriptorSetLayouts[FRAMES_IN_FLIGHT];
			for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
			{
				descriptorSetLayouts[i] = renderer->Core.OutlineMergeDescriptorSetLayout;
			}

			VkDescriptorSetAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
			allocInfo.descriptorSetCount = FRAMES_IN_FLIGHT;
			allocInfo.pSetLayouts = descriptorSetLayouts;
			allocInfo.descriptorPool = renderer->Core.PersistentDescriptorPool;
			VK_ASSERT(vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, renderer->Core.OutlineMergeDescriptorSets));
		}
	}

	{} // Bloom Prefilter
	{
		Shader* shader = LoadShader(
			Path_EngineAsset("bloom_prefilter.comp.spirv", g_GameMemory.FrameArena),
			g_GameMemory.FrameArena);
		  
		VkShaderModule shaderModule;
		VkShaderModuleCreateInfo moduleInfo{};
		moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		moduleInfo.codeSize = shader->ComputeSize;
		moduleInfo.pCode = (u32*)shader->ComputeBytes;
		vkCreateShaderModule(renderer->Core.Device, &moduleInfo, nullptr, &shaderModule);

		VkPipelineShaderStageCreateInfo shaderStageInfo{};
		shaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStageInfo.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		shaderStageInfo.module = shaderModule;
		shaderStageInfo.pName = "main";

		VkDescriptorSetLayoutBinding inputBinding{};
		inputBinding.binding = 0;
		inputBinding.descriptorCount = 1;
		inputBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		inputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding outputBinding{};
		outputBinding.binding = 1;
		outputBinding.descriptorCount = 1;
		outputBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		outputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding bindings[] =
		{
			inputBinding,
			outputBinding,
		};

		VkDescriptorSetLayoutCreateInfo layoutInfo{};
		layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
		layoutInfo.pBindings = bindings;
		VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.BloomPrepassDescriptorSetLayout));

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = 1;
		pipelineLayoutInfo.pSetLayouts = &renderer->Core.BloomPrepassDescriptorSetLayout;
		VK_ASSERT(vkCreatePipelineLayout(renderer->Core.Device, &pipelineLayoutInfo, nullptr, &renderer->Core.BloomPrepassPipelineLayout));

		VkComputePipelineCreateInfo pipelineInfo{};
		pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
		pipelineInfo.layout = renderer->Core.BloomPrepassPipelineLayout;
		pipelineInfo.stage = shaderStageInfo;

		VK_ASSERT(vkCreateComputePipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.BloomPrepassPipeline));

		vkDestroyShaderModule(renderer->Core.Device, shaderModule, nullptr);

		// ====== Descriptor Sets ======

		VkDescriptorSetLayout descriptorSetLayouts[FRAMES_IN_FLIGHT];
		for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
		{
			descriptorSetLayouts[i] = renderer->Core.BloomPrepassDescriptorSetLayout;
		}

		VkDescriptorSetAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocInfo.descriptorSetCount = FRAMES_IN_FLIGHT;
		allocInfo.pSetLayouts = descriptorSetLayouts;
		allocInfo.descriptorPool = renderer->Core.PersistentDescriptorPool;
		VK_ASSERT(vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, renderer->Core.BloomPrepassDescriptorSets));
	}

	// Blur Down
	{
		VkDescriptorSetLayoutBinding inputBinding{};
		inputBinding.binding = 0;
		inputBinding.descriptorCount = MAX_TEXTURE_MIPS - 1;
		inputBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		inputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding outputBinding{};
		outputBinding.binding = 1;
		outputBinding.descriptorCount = MAX_TEXTURE_MIPS - 1;
		outputBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		outputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding bindings[] =
		{
			inputBinding,
			outputBinding,
		};

		VkPushConstantRange pushConstantRange{};
		pushConstantRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
		pushConstantRange.offset = 0;
		pushConstantRange.size = 8;

		VkDescriptorSetLayoutCreateInfo layoutInfo{};
		layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
		layoutInfo.pBindings = bindings;
		VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.BlurDownDescriptorSetLayout));

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = 1;
		pipelineLayoutInfo.pSetLayouts = &renderer->Core.BlurDownDescriptorSetLayout;
		pipelineLayoutInfo.pushConstantRangeCount = 1;
		pipelineLayoutInfo.pPushConstantRanges = &pushConstantRange;
		VK_ASSERT(vkCreatePipelineLayout(renderer->Core.Device, &pipelineLayoutInfo, nullptr, &renderer->Core.BlurDownPipelineLayout));

		VkComputePipelineCreateInfo pipelineInfo{};
		pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
		pipelineInfo.layout = renderer->Core.BlurDownPipelineLayout;

		// Horizontal
		{
			Shader* shader = LoadShader(
				Path_EngineAsset("blur_down_horizontal.comp.spirv", g_GameMemory.FrameArena),
				g_GameMemory.FrameArena);

			VkShaderModule shaderModule;
			VkShaderModuleCreateInfo moduleInfo{};
			moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
			moduleInfo.codeSize = shader->ComputeSize;
			moduleInfo.pCode = (u32*)shader->ComputeBytes;
			vkCreateShaderModule(renderer->Core.Device, &moduleInfo, nullptr, &shaderModule);

			VkPipelineShaderStageCreateInfo shaderStageInfo{};
			shaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
			shaderStageInfo.stage = VK_SHADER_STAGE_COMPUTE_BIT;
			shaderStageInfo.module = shaderModule;
			shaderStageInfo.pName = "main";

			pipelineInfo.stage = shaderStageInfo;

			VK_ASSERT(vkCreateComputePipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.BlurDownHorizontalPipeline));

			vkDestroyShaderModule(renderer->Core.Device, shaderModule, nullptr);
		}

		// Vertical
		{
			Shader* shader = LoadShader(
				Path_EngineAsset("blur_down_vertical.comp.spirv", g_GameMemory.FrameArena),
				g_GameMemory.FrameArena);

			VkShaderModule shaderModule;
			VkShaderModuleCreateInfo moduleInfo{};
			moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
			moduleInfo.codeSize = shader->ComputeSize;
			moduleInfo.pCode = (u32*)shader->ComputeBytes;
			vkCreateShaderModule(renderer->Core.Device, &moduleInfo, nullptr, &shaderModule);

			VkPipelineShaderStageCreateInfo shaderStageInfo{};
			shaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
			shaderStageInfo.stage = VK_SHADER_STAGE_COMPUTE_BIT;
			shaderStageInfo.module = shaderModule;
			shaderStageInfo.pName = "main";

			pipelineInfo.stage = shaderStageInfo;

			VK_ASSERT(vkCreateComputePipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.BlurDownVerticalPipeline));

			vkDestroyShaderModule(renderer->Core.Device, shaderModule, nullptr);
		}

		// ====== Descriptor Sets ======

		VkDescriptorSetLayout descriptorSetLayouts[FRAMES_IN_FLIGHT];
		for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
		{
			descriptorSetLayouts[i] = renderer->Core.BlurDownDescriptorSetLayout;
		}

		VkDescriptorSetAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocInfo.descriptorSetCount = FRAMES_IN_FLIGHT;
		allocInfo.pSetLayouts = descriptorSetLayouts;
		allocInfo.descriptorPool = renderer->Core.PersistentDescriptorPool;
		VK_ASSERT(vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, renderer->Core.BlurDownHorizontalDescriptorSets));
		VK_ASSERT(vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, renderer->Core.BlurDownVerticalDescriptorSets));

		{
			VkDescriptorSetLayout descriptorSetLayouts[FRAMES_IN_FLIGHT];
			for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
			{
				descriptorSetLayouts[i] = renderer->Core.BlurDownDescriptorSetLayout;
			}

			VkDescriptorSetAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
			allocInfo.descriptorSetCount = FRAMES_IN_FLIGHT;
			allocInfo.pSetLayouts = descriptorSetLayouts;
			allocInfo.descriptorPool = renderer->Core.PersistentDescriptorPool;
			VK_ASSERT(vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, renderer->Core.OutlineBlurDescriptorSets));
		}
	}

	{}// Blur Up
	{
		VkDescriptorSetLayoutBinding lowMipBinding{};
		lowMipBinding.binding = 0;
		lowMipBinding.descriptorCount = POST_BLUR_LEVELS;
		lowMipBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		lowMipBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding highMipBinding{};
		highMipBinding.binding = 1;
		highMipBinding.descriptorCount = POST_BLUR_LEVELS;
		highMipBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		highMipBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding outputBinding{};
		outputBinding.binding = 2;
		outputBinding.descriptorCount = POST_BLUR_LEVELS;
		outputBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		outputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding bindings[] =
		{
			lowMipBinding,
			highMipBinding,
			outputBinding,
		};

		VkPushConstantRange pushConstantRange{};
		pushConstantRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
		pushConstantRange.offset = 0;
		pushConstantRange.size = sizeof(i32)*3;

		VkDescriptorSetLayoutCreateInfo layoutInfo{};
		layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
		layoutInfo.pBindings = bindings;
		VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.BlurUpDescriptorSetLayout));

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = 1;
		pipelineLayoutInfo.pSetLayouts = &renderer->Core.BlurUpDescriptorSetLayout;
		pipelineLayoutInfo.pushConstantRangeCount = 1;
		pipelineLayoutInfo.pPushConstantRanges = &pushConstantRange;
		VK_ASSERT(vkCreatePipelineLayout(renderer->Core.Device, &pipelineLayoutInfo, nullptr, &renderer->Core.BlurUpPipelineLayout));

		VkComputePipelineCreateInfo pipelineInfo{};
		pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
		pipelineInfo.layout = renderer->Core.BlurUpPipelineLayout;

		Shader* shader = LoadShader(
			Path_EngineAsset("blur_up.comp.spirv", g_GameMemory.FrameArena),
			g_GameMemory.FrameArena);

		VkShaderModule shaderModule;
		VkShaderModuleCreateInfo moduleInfo{};
		moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		moduleInfo.codeSize = shader->ComputeSize;
		moduleInfo.pCode = (u32*)shader->ComputeBytes;
		vkCreateShaderModule(renderer->Core.Device, &moduleInfo, nullptr, &shaderModule);

		VkPipelineShaderStageCreateInfo shaderStageInfo{};
		shaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStageInfo.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		shaderStageInfo.module = shaderModule;
		shaderStageInfo.pName = "main";

		pipelineInfo.stage = shaderStageInfo;

		VK_ASSERT(vkCreateComputePipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.BlurUpPipeline));

		vkDestroyShaderModule(renderer->Core.Device, shaderModule, nullptr);
		
		// ====== Descriptor Sets ======

		VkDescriptorSetLayout descriptorSetLayouts[FRAMES_IN_FLIGHT];
		for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
		{
			descriptorSetLayouts[i] = renderer->Core.BlurUpDescriptorSetLayout;
		}

		VkDescriptorSetAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocInfo.descriptorSetCount = FRAMES_IN_FLIGHT;
		allocInfo.pSetLayouts = descriptorSetLayouts;
		allocInfo.descriptorPool = renderer->Core.PersistentDescriptorPool;
		VK_ASSERT(vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, renderer->Core.BlurUpDescriptorSets));
	}

	// Uber Post
	{
		VkDescriptorSetLayoutBinding sceneColorBinding{};
		sceneColorBinding.binding = 0;
		sceneColorBinding.descriptorCount = POST_BLUR_LEVELS;
		sceneColorBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		sceneColorBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding bloomBinding{};
		bloomBinding.binding = 1;
		bloomBinding.descriptorCount = POST_BLUR_LEVELS;
		bloomBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		bloomBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding outputBinding{};
		outputBinding.binding = 2;
		outputBinding.descriptorCount = POST_BLUR_LEVELS;
		outputBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		outputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding bindings[] =
		{
			sceneColorBinding,
			bloomBinding,
			outputBinding,
		};

		VkPushConstantRange pushConstantRange{};
		pushConstantRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
		pushConstantRange.offset = 0;
		pushConstantRange.size = sizeof(i32) * 3;

		VkDescriptorSetLayoutCreateInfo layoutInfo{};
		layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
		layoutInfo.pBindings = bindings;
		VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.BlurUpDescriptorSetLayout));

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = 1;
		pipelineLayoutInfo.pSetLayouts = &renderer->Core.BlurUpDescriptorSetLayout;
		pipelineLayoutInfo.pushConstantRangeCount = 1;
		pipelineLayoutInfo.pPushConstantRanges = &pushConstantRange;
		VK_ASSERT(vkCreatePipelineLayout(renderer->Core.Device, &pipelineLayoutInfo, nullptr, &renderer->Core.BlurUpPipelineLayout));

		VkComputePipelineCreateInfo pipelineInfo{};
		pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
		pipelineInfo.layout = renderer->Core.BlurUpPipelineLayout;

		Shader* shader = LoadShader(
			Path_EngineAsset("blur_up.comp.spirv", g_GameMemory.FrameArena),
			g_GameMemory.FrameArena);

		VkShaderModule shaderModule;
		VkShaderModuleCreateInfo moduleInfo{};
		moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		moduleInfo.codeSize = shader->ComputeSize;
		moduleInfo.pCode = (u32*)shader->ComputeBytes;
		vkCreateShaderModule(renderer->Core.Device, &moduleInfo, nullptr, &shaderModule);

		VkPipelineShaderStageCreateInfo shaderStageInfo{};
		shaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStageInfo.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		shaderStageInfo.module = shaderModule;
		shaderStageInfo.pName = "main";

		pipelineInfo.stage = shaderStageInfo;

		VK_ASSERT(vkCreateComputePipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.BlurUpPipeline));

		vkDestroyShaderModule(renderer->Core.Device, shaderModule, nullptr);

		// ====== Descriptor Sets ======

		VkDescriptorSetLayout descriptorSetLayouts[FRAMES_IN_FLIGHT];
		for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
		{
			descriptorSetLayouts[i] = renderer->Core.BlurUpDescriptorSetLayout;
		}

		VkDescriptorSetAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocInfo.descriptorSetCount = FRAMES_IN_FLIGHT;
		allocInfo.pSetLayouts = descriptorSetLayouts;
		allocInfo.descriptorPool = renderer->Core.PersistentDescriptorPool;
		VK_ASSERT(vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, renderer->Core.BlurUpDescriptorSets));
	}

	{}// Outline Merge
	{
		Shader* shader = LoadShader(
			Path_EngineAsset("uber_post.comp.spirv", g_GameMemory.FrameArena),
			g_GameMemory.FrameArena);

		VkShaderModule shaderModule;
		VkShaderModuleCreateInfo moduleInfo{};
		moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		moduleInfo.codeSize = shader->ComputeSize;
		moduleInfo.pCode = (u32*)shader->ComputeBytes;
		vkCreateShaderModule(renderer->Core.Device, &moduleInfo, nullptr, &shaderModule);

		VkPipelineShaderStageCreateInfo shaderStageInfo{};
		shaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStageInfo.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		shaderStageInfo.module = shaderModule;
		shaderStageInfo.pName = "main";

		VkDescriptorSetLayoutBinding bloomBinding{};
		bloomBinding.binding = 0;
		bloomBinding.descriptorCount = 1;
		bloomBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		bloomBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding sceneColorBinding{};
		sceneColorBinding.binding = 1;
		sceneColorBinding.descriptorCount = 1;
		sceneColorBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		sceneColorBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding outputBinding{};
		outputBinding.binding = 2;
		outputBinding.descriptorCount = 1;
		outputBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		outputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		VkDescriptorSetLayoutBinding bindings[] =
		{
			bloomBinding,
			sceneColorBinding,
			outputBinding,
		};

		VkDescriptorSetLayoutCreateInfo layoutInfo{};
		layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding); 
		layoutInfo.pBindings = bindings;
		VK_ASSERT(vkCreateDescriptorSetLayout(renderer->Core.Device, &layoutInfo, nullptr, &renderer->Core.UberPostDescriptorSetLayout));

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = 1;
		pipelineLayoutInfo.pSetLayouts = &renderer->Core.UberPostDescriptorSetLayout;
		VK_ASSERT(vkCreatePipelineLayout(renderer->Core.Device, &pipelineLayoutInfo, nullptr, &renderer->Core.UberPostPipelineLayout));

		VkComputePipelineCreateInfo pipelineInfo{};
		pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
		pipelineInfo.layout = renderer->Core.UberPostPipelineLayout;
		pipelineInfo.stage = shaderStageInfo;

		VK_ASSERT(vkCreateComputePipelines(renderer->Core.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &renderer->Core.UberPostPipeline));
		 
		vkDestroyShaderModule(renderer->Core.Device, shaderModule, nullptr);

		// ====== Descriptor Sets ======

		VkDescriptorSetLayout descriptorSetLayouts[FRAMES_IN_FLIGHT];
		for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
		{
			descriptorSetLayouts[i] = renderer->Core.UberPostDescriptorSetLayout;
		}

		VkDescriptorSetAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocInfo.descriptorSetCount = FRAMES_IN_FLIGHT;
		allocInfo.pSetLayouts = descriptorSetLayouts;
		allocInfo.descriptorPool = renderer->Core.PersistentDescriptorPool;
		VkResult result = vkAllocateDescriptorSets(renderer->Core.Device, &allocInfo, renderer->Core.UberPostDescriptorSets);
		VK_ASSERT(result);
	}

#pragma endregion

#pragma region GPU Arenas/Buffers/Samplers
	{
		//Global Texture Arena
		{
			renderer->Core.TextureArena.Slots = MAX_TEXTURE_COUNT;
			renderer->Core.TextureArena.Allocated = 0;
			renderer->Core.TextureArena.StagingBufferSize = MAX_TEXTURE_SIZE;

			//Staging Buffer
			VkBufferCreateInfo stagingBufferInfo{};
			stagingBufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			stagingBufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			stagingBufferInfo.size = renderer->Core.TextureArena.StagingBufferSize;
			stagingBufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
			VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &stagingBufferInfo, nullptr, &renderer->Core.TextureArena.StagingBuffer));
			VK_DEBUG_NAME(renderer->Core.TextureArena.StagingBuffer, "TextureArenaStaging");

			VkMemoryRequirements stagingMemoryRequirements{};
			vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.TextureArena.StagingBuffer, &stagingMemoryRequirements);

			VkMemoryPropertyFlags stagingMemoryFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

			VkMemoryAllocateInfo stagingAllocInfo{};
			stagingAllocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			stagingAllocInfo.allocationSize = stagingMemoryRequirements.size;
			stagingAllocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, stagingMemoryRequirements.memoryTypeBits, stagingMemoryFlags);;
			VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &stagingAllocInfo, nullptr, &renderer->Core.TextureArena.StagingMemory));
			VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.TextureArena.StagingBuffer, renderer->Core.TextureArena.StagingMemory, 0));
			VK_ASSERT(vkMapMemory(renderer->Core.Device, renderer->Core.TextureArena.StagingMemory, 0, VK_WHOLE_SIZE, 0, &renderer->Core.TextureArena.MappedStagingMemory));
		}

		//Samplers
		{	
			VkSamplerCreateInfo linearRepeat{};
			linearRepeat.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
			linearRepeat.magFilter = VK_FILTER_LINEAR;
			linearRepeat.minFilter = VK_FILTER_LINEAR;
			linearRepeat.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
			
			linearRepeat.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
			linearRepeat.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
			linearRepeat.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

			linearRepeat.mipLodBias = 0.0f;
			linearRepeat.minLod = 0.0f;
			linearRepeat.maxLod = VK_LOD_CLAMP_NONE;

			linearRepeat.anisotropyEnable = VK_TRUE;
			linearRepeat.maxAnisotropy = 8.0f;

			linearRepeat.compareEnable = VK_FALSE;
			linearRepeat.compareOp = VK_COMPARE_OP_ALWAYS;

			linearRepeat.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
			linearRepeat.unnormalizedCoordinates = VK_FALSE;
			VK_ASSERT(vkCreateSampler(renderer->Core.Device, &linearRepeat, nullptr, &renderer->Core.Samplers[0]));

			VkSamplerCreateInfo nearestRepeat{};
			nearestRepeat.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
			nearestRepeat.magFilter = VK_FILTER_NEAREST;
			nearestRepeat.minFilter = VK_FILTER_NEAREST;
			nearestRepeat.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;

			nearestRepeat.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
			nearestRepeat.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
			nearestRepeat.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;

			nearestRepeat.mipLodBias = 0.0f;
			nearestRepeat.minLod = 0.0f;
			nearestRepeat.maxLod = 0.0f;

			nearestRepeat.anisotropyEnable = VK_FALSE;
			nearestRepeat.maxAnisotropy = 0.0f;

			nearestRepeat.compareEnable = VK_FALSE;
			nearestRepeat.compareOp = VK_COMPARE_OP_ALWAYS;

			nearestRepeat.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
			nearestRepeat.unnormalizedCoordinates = VK_FALSE;
			VK_ASSERT(vkCreateSampler(renderer->Core.Device, &nearestRepeat, nullptr, &renderer->Core.Samplers[1]));

			VkSamplerCreateInfo shadowmapClamp{};
			shadowmapClamp.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
			shadowmapClamp.magFilter = VK_FILTER_LINEAR;
			shadowmapClamp.minFilter = VK_FILTER_LINEAR;
			shadowmapClamp.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;

			shadowmapClamp.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
			shadowmapClamp.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
			shadowmapClamp.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;

			shadowmapClamp.mipLodBias = 0.0f;
			shadowmapClamp.minLod = 0.0f;
			shadowmapClamp.maxLod = 0.0f;

			shadowmapClamp.anisotropyEnable = VK_FALSE;
			shadowmapClamp.maxAnisotropy = 0.0f;

			shadowmapClamp.compareEnable = VK_TRUE;
			shadowmapClamp.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

			shadowmapClamp.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
			shadowmapClamp.unnormalizedCoordinates = VK_FALSE;
			VK_ASSERT(vkCreateSampler(renderer->Core.Device, &shadowmapClamp, nullptr, &renderer->Core.Samplers[2]));

			VkDescriptorImageInfo samplers[sizeof(renderer->Core.Samplers)/sizeof(VkSampler)]{};
			for (u32 i = 0; i < sizeof(renderer->Core.Samplers) / sizeof(VkSampler); i++)
			{
				samplers[i].sampler = renderer->Core.Samplers[i];
			}

			VkWriteDescriptorSet write{};
			write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			write.dstSet = renderer->Core.GlobalDescriptorSet;
			write.dstBinding = 1;
			write.dstArrayElement = 0;
			write.descriptorCount = sizeof(renderer->Core.Samplers) / sizeof(VkSampler);
			write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
			write.pImageInfo = samplers;
			vkUpdateDescriptorSets(renderer->Core.Device, 1, &write, 0, nullptr);
		}

		//Uniform Buffer
		{	
			VkPhysicalDeviceProperties props{};
			vkGetPhysicalDeviceProperties(renderer->Core.PhysicalDevice, &props);

			VkDeviceSize alignment = props.limits.minUniformBufferOffsetAlignment;
			renderer->Core.UniformBuffer.Stride = (sizeof(UniformData) + alignment - 1) & ~(alignment - 1);

			u32 buffersPerFrame = 1 + MAX_SHADOW_CASTERS;
			u32 bufferCount = buffersPerFrame * FRAMES_IN_FLIGHT;

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = renderer->Core.UniformBuffer.Stride * bufferCount;
			bufferInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.UniformBuffer.Buffer));
			VK_DEBUG_NAME(renderer->Core.UniformBuffer.Buffer, "UniformBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.UniformBuffer.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = renderer->Core.UniformBuffer.Stride * bufferCount;
			allocInfo.memoryTypeIndex = FindMemoryType(
				renderer->Core.PhysicalDevice,
				memoryRequirements.memoryTypeBits,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
				VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

			VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.UniformBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.UniformBuffer.Buffer, renderer->Core.UniformBuffer.Memory, 0));

			for (u32 f = 0; f < FRAMES_IN_FLIGHT; f++)
			{
				for (u32 b = 0; b < buffersPerFrame; b++)
				{
					renderer->Core.UniformBuffer.Offsets[f][b] = (f * renderer->Core.UniformBuffer.Stride * buffersPerFrame) + (b * renderer->Core.UniformBuffer.Stride);
				}
			}

			VK_ASSERT(vkMapMemory(renderer->Core.Device, renderer->Core.UniformBuffer.Memory, 0, VK_WHOLE_SIZE, 0, &renderer->Core.UniformBuffer.MappedMemory));

			VkDescriptorBufferInfo uniformBufferInfo{};
			uniformBufferInfo.buffer = renderer->Core.UniformBuffer.Buffer;
			uniformBufferInfo.offset = 0;
			uniformBufferInfo.range = renderer->Core.UniformBuffer.Stride;

			VkWriteDescriptorSet uniformWrite{};
			uniformWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			uniformWrite.dstSet = renderer->Core.GeometryDescriptorSet;
			uniformWrite.dstBinding = 0;
			uniformWrite.descriptorCount = 1;
			uniformWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
			uniformWrite.pBufferInfo = &uniformBufferInfo;

			vkUpdateDescriptorSets(renderer->Core.Device, 1, &uniformWrite, 0, nullptr);
		}

		//Geometry Arena
		{	
			renderer->Core.GeometryArena.VertexBufferSize = MAX_MESH_COUNT * MAX_MESH_VERTICES * sizeof(GeometryVertex);
			renderer->Core.GeometryArena.VertexBufferAllocated = 0;
			renderer->Core.GeometryArena.IndexBufferSize = MAX_MESH_COUNT * MAX_MESH_VERTICES * sizeof(VertexIndex);
			renderer->Core.GeometryArena.IndexBufferAllocated = 0;
			renderer->Core.GeometryArena.StagingBufferSize = (MAX_MESH_VERTICES * sizeof(GeometryVertex)) + (MAX_MESH_VERTICES * sizeof(VertexIndex));

			{	//Vertex Buffer

				VkBufferCreateInfo bufferInfo{};
				bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
				bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
				bufferInfo.size = renderer->Core.GeometryArena.VertexBufferSize;
				bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
				VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.GeometryArena.VertexBuffer));
				VK_DEBUG_NAME(renderer->Core.GeometryArena.VertexBuffer, "GeometryVertexBuffer");

				VkMemoryRequirements memoryRequirements{};
				vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.GeometryArena.VertexBuffer, &memoryRequirements);

				VkMemoryPropertyFlags stagingMemoryFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

				VkMemoryAllocateInfo allocInfo{};
				allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
				allocInfo.allocationSize = memoryRequirements.size;
				allocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, stagingMemoryFlags);
				VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.GeometryArena.VertexMemory));
				VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.GeometryArena.VertexBuffer, renderer->Core.GeometryArena.VertexMemory, 0));
			}

			{	//Index Buffer

				VkBufferCreateInfo bufferInfo{};
				bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
				bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
				bufferInfo.size = renderer->Core.GeometryArena.IndexBufferSize;
				bufferInfo.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
				VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.GeometryArena.IndexBuffer));
				VK_DEBUG_NAME(renderer->Core.GeometryArena.IndexBuffer, "GeometryIndexBuffer");

				VkMemoryRequirements memoryRequirements{};
				vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.GeometryArena.IndexBuffer, &memoryRequirements);

				VkMemoryPropertyFlags stagingMemoryFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

				VkMemoryAllocateInfo allocInfo{};
				allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
				allocInfo.allocationSize = memoryRequirements.size;
				allocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, stagingMemoryFlags);
				VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.GeometryArena.IndexMemory));
				VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.GeometryArena.IndexBuffer, renderer->Core.GeometryArena.IndexMemory, 0));
			}

			{	//Staging Buffer

				VkBufferCreateInfo bufferInfo{};
				bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
				bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
				bufferInfo.size = renderer->Core.GeometryArena.StagingBufferSize;
				bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
				VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.GeometryArena.StagingBuffer));
				VK_DEBUG_NAME(renderer->Core.GeometryArena.StagingBuffer, "GeometryStagingBuffer");

				VkMemoryRequirements memoryRequirements{};
				vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.GeometryArena.StagingBuffer, &memoryRequirements);

				VkMemoryPropertyFlags stagingMemoryFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

				VkMemoryAllocateInfo allocInfo{};
				allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
				allocInfo.allocationSize = memoryRequirements.size;
				allocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, stagingMemoryFlags);
				VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.GeometryArena.StagingMemory));
				VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.GeometryArena.StagingBuffer, renderer->Core.GeometryArena.StagingMemory, 0));
				VK_ASSERT(vkMapMemory(renderer->Core.Device, renderer->Core.GeometryArena.StagingMemory, 0, VK_WHOLE_SIZE, 0, &renderer->Core.GeometryArena.MappedStagingMemory));
			}
		}

		//Light Arena
		{
			renderer->Core.LightArena.PartitionCount = FRAMES_IN_FLIGHT;
			renderer->Core.LightArena.PartitionSize = MAX_LIGHTS * sizeof(Light);

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = renderer->Core.LightArena.PartitionSize * renderer->Core.LightArena.PartitionCount;
			bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.LightArena.Buffer));
			VK_DEBUG_NAME(renderer->Core.LightArena.Buffer, "LightArena");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.LightArena.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.LightArena.Memory));
			VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.LightArena.Buffer, renderer->Core.LightArena.Memory, 0));
			VK_ASSERT(vkMapMemory(renderer->Core.Device, renderer->Core.LightArena.Memory, 0, VK_WHOLE_SIZE, 0, &renderer->Core.LightArena.MappedBuffer));

			VkDescriptorBufferInfo descriptorBufferInfo{};
			descriptorBufferInfo.buffer = renderer->Core.LightArena.Buffer;
			descriptorBufferInfo.offset = 0;
			descriptorBufferInfo.range = renderer->Core.LightArena.PartitionSize;

			VkWriteDescriptorSet write{};
			write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			write.dstSet = renderer->Core.GeometryDescriptorSet;
			write.dstBinding = 2;
			write.descriptorCount = 1;
			write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			write.pBufferInfo = &descriptorBufferInfo;
			vkUpdateDescriptorSets(renderer->Core.Device, 1, &write, 0, nullptr);
		}

		//Light Index Arena
		{
			renderer->Core.LightIndexArena.PartitionCount = FRAMES_IN_FLIGHT;
			renderer->Core.LightIndexArena.PartitionSize = (MAX_LIGHTS/4) * (MAX_ENTITIES/4) * sizeof(u32);

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = renderer->Core.LightIndexArena.PartitionSize * renderer->Core.LightIndexArena.PartitionCount;
			bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.LightIndexArena.Buffer));
			VK_DEBUG_NAME(renderer->Core.LightIndexArena.Buffer, "LightIndexArena");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.LightIndexArena.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.LightIndexArena.Memory));
			VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.LightIndexArena.Buffer, renderer->Core.LightIndexArena.Memory, 0));
			VK_ASSERT(vkMapMemory(renderer->Core.Device, renderer->Core.LightIndexArena.Memory, 0, VK_WHOLE_SIZE, 0, &renderer->Core.LightIndexArena.MappedBuffer));

			VkDescriptorBufferInfo descriptorBufferInfo{};
			descriptorBufferInfo.buffer = renderer->Core.LightIndexArena.Buffer;
			descriptorBufferInfo.offset = 0;
			descriptorBufferInfo.range = renderer->Core.LightIndexArena.PartitionSize;

			VkWriteDescriptorSet write{};
			write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			write.dstSet = renderer->Core.GeometryDescriptorSet;
			write.dstBinding = 3;
			write.descriptorCount = 1;
			write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			write.pBufferInfo = &descriptorBufferInfo;
			vkUpdateDescriptorSets(renderer->Core.Device, 1, &write, 0, nullptr);
		}

		//Draw Data Buffer
		{	
			renderer->Core.DrawBuffer.PartitionCount = FRAMES_IN_FLIGHT;
			renderer->Core.DrawBuffer.PartitionSize = renderer->PacketCapacity * sizeof(DrawData);

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = renderer->Core.DrawBuffer.PartitionSize * renderer->Core.DrawBuffer.PartitionCount;
			bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.DrawBuffer.Buffer));
			VK_DEBUG_NAME(renderer->Core.DrawBuffer.Buffer, "DrawDataBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.DrawBuffer.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.DrawBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.DrawBuffer.Buffer, renderer->Core.DrawBuffer.Memory, 0));
			VK_ASSERT(vkMapMemory(renderer->Core.Device, renderer->Core.DrawBuffer.Memory, 0, VK_WHOLE_SIZE, 0, &renderer->Core.DrawBuffer.MappedBuffer));

			VkDescriptorBufferInfo drawDataBufferInfo{};
			drawDataBufferInfo.buffer = renderer->Core.DrawBuffer.Buffer;
			drawDataBufferInfo.offset = 0;
			drawDataBufferInfo.range = renderer->Core.DrawBuffer.PartitionSize;

			VkWriteDescriptorSet drawDataWrite{};
			drawDataWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			drawDataWrite.dstSet = renderer->Core.GeometryDescriptorSet;
			drawDataWrite.dstBinding = 1;
			drawDataWrite.descriptorCount = 1;
			drawDataWrite.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			drawDataWrite.pBufferInfo = &drawDataBufferInfo;
			vkUpdateDescriptorSets(renderer->Core.Device, 1, &drawDataWrite, 0, nullptr);
		}

		//Indirect Command Buffer
		{
			renderer->Core.IndirectBuffer.PartitionCount = FRAMES_IN_FLIGHT;
			renderer->Core.IndirectBuffer.PartitionSize = renderer->PacketCapacity * sizeof(VkDrawIndexedIndirectCommand);

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = renderer->Core.IndirectBuffer.PartitionSize * renderer->Core.IndirectBuffer.PartitionCount;
			bufferInfo.usage = VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.IndirectBuffer.Buffer));
			VK_DEBUG_NAME(renderer->Core.IndirectBuffer.Buffer, "IndirectCommandBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.IndirectBuffer.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.IndirectBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.IndirectBuffer.Buffer, renderer->Core.IndirectBuffer.Memory, 0));
			VK_ASSERT(vkMapMemory(renderer->Core.Device, renderer->Core.IndirectBuffer.Memory, 0, VK_WHOLE_SIZE, 0, (void**)&renderer->Core.IndirectBuffer.MappedMemory));
		}

		//Id Read Back Buffer
		{
			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = sizeof(u32);
			bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
			VK_ASSERT(vkCreateBuffer(renderer->Core.Device, &bufferInfo, nullptr, &renderer->Core.IdPickBuffer.Buffer));
			VK_DEBUG_NAME(renderer->Core.IdPickBuffer.Buffer, "IdReadBackBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(renderer->Core.Device, renderer->Core.IdPickBuffer.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_ASSERT(vkAllocateMemory(renderer->Core.Device, &allocInfo, nullptr, &renderer->Core.IdPickBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(renderer->Core.Device, renderer->Core.IdPickBuffer.Buffer, renderer->Core.IdPickBuffer.Memory, 0));
			VK_ASSERT(vkMapMemory(renderer->Core.Device, renderer->Core.IdPickBuffer.Memory, 0, VK_WHOLE_SIZE, 0, (void**)&renderer->Core.IdPickBuffer.MappedBuffer));
		}

		//Debug Line Buffer
		{
			const u64 vertexCount = 2 * MAX_DEBUG_LINES_PER_FRAME;
			const u64 indexCount = 2 * MAX_DEBUG_LINES_PER_FRAME;

			for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
			{
				AssetId meshId = AssetId_FromString(Str_Format(g_GameMemory.FrameArena, "DebugLine|Mesh%u", i));
				Asset* asset = Assets_Add(AssetType_Mesh, meshId, STR("DebugLine"));
				asset->IsEngineAsset = true;
				renderer->Core.DebugLineBuffer.LeftMeshes[i] = asset->Handle;
				MeshArena_Alloc(vertexCount, indexCount, &asset->Mesh.GpuVertexOffset, &asset->Mesh.GpuIndexOffset);
			}

			for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
			{
				AssetId meshId = AssetId_FromString(Str_Format(g_GameMemory.FrameArena, "DebugFatLine|Mesh%u", i));
				Asset* asset = Assets_Add(AssetType_Mesh, meshId, STR("DebugFatLine"));
				asset->IsEngineAsset = true;
				renderer->Core.DebugLineBuffer.RightMeshes[i] = asset->Handle;
				MeshArena_Alloc(vertexCount, indexCount, &asset->Mesh.GpuVertexOffset, &asset->Mesh.GpuIndexOffset);
			}

			renderer->Core.DebugLineBuffer.VertexBuffer = ALLOC(g_GameMemory.PermanentArena, GeometryVertex, vertexCount);
			renderer->Core.DebugLineBuffer.IndexBuffer = ALLOC(g_GameMemory.PermanentArena, VertexIndex, indexCount);
		}

		// Gizmo Mesh Buffer
		{
			const u64 vertexCount = GIZMOS_MAX_MESH_VERTICES;
			const u64 indexCount =  GIZMOS_MAX_MESH_INDICES;

			for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
			{
				AssetId meshId = AssetId_FromString(Str_Format(g_GameMemory.FrameArena, "GizmoMesh|Mesh%u", i));
				Asset* asset = Assets_Add(AssetType_Mesh, meshId, STR("GizmoMesh"));
				asset->IsEngineAsset = true;
				renderer->Core.GizmoMeshBuffer.Meshes[i] = asset->Handle;
				MeshArena_Alloc(vertexCount, indexCount, &asset->Mesh.GpuVertexOffset, &asset->Mesh.GpuIndexOffset);
			}

			renderer->Core.GizmoMeshBuffer.VertexBuffer = ALLOC(g_GameMemory.PermanentArena, GeometryVertex, vertexCount);
			renderer->Core.GizmoMeshBuffer.IndexBuffer = ALLOC(g_GameMemory.PermanentArena, VertexIndex, indexCount);
		}
	}
#pragma endregion

#pragma region ImGui
	{
		VkPipelineRenderingCreateInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
		renderingInfo.colorAttachmentCount = 1;
		renderingInfo.pColorAttachmentFormats = &renderer->SwapchainFormat;
		renderingInfo.depthAttachmentFormat = renderer->DepthFormat;

		ImGui_ImplVulkan_InitInfo imguiInfo{};
		imguiInfo.Instance = renderer->Core.VkInstance;
		imguiInfo.PhysicalDevice = renderer->Core.PhysicalDevice;
		imguiInfo.Device = renderer->Core.Device;
		imguiInfo.QueueFamily = renderer->Core.QueueFamilyIndex;
		imguiInfo.Queue = renderer->Core.Queue;
		imguiInfo.UseDynamicRendering = true;
		imguiInfo.PipelineInfoMain.PipelineRenderingCreateInfo = renderingInfo;
		imguiInfo.DescriptorPoolSize = Max(IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE, 128);
		imguiInfo.MinImageCount = renderer->SwapchainSize;
		imguiInfo.ImageCount = renderer->SwapchainSize;
		imguiInfo.CheckVkResultFn = [](VkResult r) { if (r != VK_SUCCESS) Assert(false); };
		ImGui_ImplVulkan_Init(&imguiInfo);
	}
#pragma endregion

	glm::ivec2 swapchainSize = renderer->Targets.Swapchain.Size;
	renderer->Targets.ColorA    = CreateRenderTarget(RenderTargetType_Color, swapchainSize,					   renderer->ColorFormat,  RenderTargetFlags_RegisterWithImGui | RenderTargetFlags_TransferDestination | RenderTargetFlags_TransferSource | RenderTargetFlags_Sampled | RenderTargetFlags_StorageImage);
	renderer->Targets.ColorB    = CreateRenderTarget(RenderTargetType_Color, swapchainSize,					   renderer->ColorFormat,  RenderTargetFlags_RegisterWithImGui | RenderTargetFlags_TransferDestination | RenderTargetFlags_TransferSource | RenderTargetFlags_Sampled | RenderTargetFlags_StorageImage);
	renderer->Targets.Depth	    = CreateRenderTarget(RenderTargetType_Depth, swapchainSize,					   renderer->DepthFormat,  RenderTargetFlags_CreateMips);
	renderer->Targets.IdPick    = CreateRenderTarget(RenderTargetType_Color, swapchainSize,					   renderer->IdPickFormat, RenderTargetFlags_CreateMips | RenderTargetFlags_TransferSource);
	renderer->Targets.PyramidA  = CreateRenderTarget(RenderTargetType_Color, swapchainSize,					   renderer->ColorFormat,  RenderTargetFlags_CreateMips | RenderTargetFlags_StorageImage | RenderTargetFlags_Sampled);
	renderer->Targets.PyramidB  = CreateRenderTarget(RenderTargetType_Color, swapchainSize,					   renderer->ColorFormat,  RenderTargetFlags_CreateMips | RenderTargetFlags_StorageImage | RenderTargetFlags_Sampled);
	renderer->Targets.ShadowMap = CreateRenderTarget(RenderTargetType_Depth, glm::uvec2(SHADOWMAP_ATLAS_SIZE), renderer->DepthFormat,  RenderTargetFlags_Sampled);
}

void Renderer_Dispose()
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	vkDeviceWaitIdle(renderer->Core.Device);

	if (renderer->SwapchainSize > 0) DestroySwapchain();

	vkDestroyDevice(renderer->Core.Device, nullptr);

	auto vkDestroyDebugUtilsMessengerEXT = (PFN_vkDestroyDebugUtilsMessengerEXT) vkGetInstanceProcAddr(renderer->Core.VkInstance, "vkDestroyDebugUtilsMessengerEXT");
	vkDestroyDebugUtilsMessengerEXT(renderer->Core.VkInstance, renderer->Core.DebugMessenger, nullptr);

	vkDestroyInstance(renderer->Core.VkInstance, nullptr);
}

void Renderer_EnqueueDraw(RenderPacket* packets, u32 packetCount, RenderListIndex listIndex)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;
	RenderList* list = &renderer->RenderLists[listIndex];
	
	i32 listCapacityRemainder = ((i32)list->Capacity - ((i32)list->Count + (i32)packetCount));
	if (listCapacityRemainder < 0)
	{
		packetCount = Min(packetCount, (list->Capacity - list->Count));
		SDL_Log("Render list with index %d ran out of space!", listIndex);
	}

	memcpy(&list->Packets[list->Count], packets, sizeof(RenderPacket) * packetCount);
	list->Count += packetCount;
}

void Renderer_EnqueueOutline(RenderPacket* packets, u32 packetCount)  
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;
	for (u32 i = 0; i < packetCount; i++)
	{
		packets[i].Material = &renderer->Core.OutlineMaterial;
	}
	Renderer_EnqueueDraw(packets, packetCount, RenderListIndex_Outlines);
}

void Renderer_EnqueueOutline(EntityHandle entityHandle, bool includeChildren)
{
	if (Entity_Get(entityHandle)->Handle == ENTITY_NIL_HANDLE)
	{
		return;
	}

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, EntityIteratorFlags_DoNotSkipStartingEntity, entityHandle);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* entity = Entity_Get(iterator.Current);
		if (!HAS_FLAGS(entity->Components, EntityComponentFlags_Renderer)
			|| entity->Graphics.Model == ASSET_NIL_HANDLE
			|| !entity->Enabled)
		{
			continue;
		}

		Model* model = &Assets_Get(entity->Graphics.Model, AssetType_Model)->Model;

		RenderPacket* packets = ALLOC(g_GameMemory.FrameArena, RenderPacket, model->MeshCount);
		for (u32 i = 0; i < model->MeshCount; i++)
		{
			packets[i].ID = entity->Handle;
			packets[i].Transform = entity->WorldTRS;
			packets[i].Mesh = &Assets_Get(model->Meshes[i], AssetType_Mesh)->Mesh;
		}

		Renderer_EnqueueOutline(packets, model->MeshCount);

		if (!includeChildren)
		{
			return;
		}
	}
}

void Renderer_EnqueueLight(Light* light)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	if (renderer->LightCount == MAX_LIGHTS)
	{
		SDL_Log("Reached light capacity!");
		return;
	}

	renderer->Lights[renderer->LightCount++] = *light;
}

void Renderer_RenderFrame(Camera* camera)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

#pragma region Frame Start

	// Updating the framebuffer
	FrameBuffer frameBuffer{};
	{
		frameBuffer.PresentTarget  = &renderer->Targets.Swapchain;
		frameBuffer.DepthTarget    = &renderer->Targets.Depth;
		frameBuffer.IdPickTarget   = &renderer->Targets.IdPick;
		frameBuffer.PyramidA	   = &renderer->Targets.PyramidA;
		frameBuffer.PyramidB	   = &renderer->Targets.PyramidB;
		frameBuffer.SceneTarget    = &renderer->Targets.ColorA;
		frameBuffer.ColorB		   = &renderer->Targets.ColorB;
		frameBuffer.ShadowMapAtlas = &renderer->Targets.ShadowMap;

		glm::ivec2 viewportSize = camera->Viewport.Max - camera->Viewport.Min;

		if (frameBuffer.SceneTarget->Size  != viewportSize)					 ResizeRenderTarget(frameBuffer.SceneTarget,  viewportSize);
		if (frameBuffer.DepthTarget->Size  != frameBuffer.SceneTarget->Size) ResizeRenderTarget(frameBuffer.DepthTarget,  frameBuffer.SceneTarget->Size);
		if (frameBuffer.IdPickTarget->Size != frameBuffer.SceneTarget->Size) ResizeRenderTarget(frameBuffer.IdPickTarget, frameBuffer.SceneTarget->Size);
		if (frameBuffer.PyramidA->Size	   != frameBuffer.SceneTarget->Size) ResizeRenderTarget(frameBuffer.PyramidA,	  frameBuffer.SceneTarget->Size);
		if (frameBuffer.PyramidB->Size	   != frameBuffer.SceneTarget->Size) ResizeRenderTarget(frameBuffer.PyramidB,	  frameBuffer.SceneTarget->Size);
		if (frameBuffer.ColorB->Size	   != frameBuffer.SceneTarget->Size) ResizeRenderTarget(frameBuffer.ColorB,		  frameBuffer.SceneTarget->Size);
	}

	vkWaitForFences(renderer->Core.Device, 1, &renderer->FrameFences[renderer->CurrentFrameIndex], VK_TRUE, UINT64_MAX);
	
	u32 swapchainIndex = 0;
	const VkResult acquireNextImageResult = vkAcquireNextImageKHR(
		renderer->Core.Device, 
		renderer->Core.VkSwapchain, 
		UINT64_MAX, 
		renderer->ImageAvailableSemaphores[renderer->CurrentFrameIndex],
		VK_NULL_HANDLE, 
		&swapchainIndex);
	if (acquireNextImageResult == VK_ERROR_OUT_OF_DATE_KHR || acquireNextImageResult == VK_SUBOPTIMAL_KHR)
	{
		RecreateSwapchain();
		return;
	}
	Assert(acquireNextImageResult == VK_SUCCESS);

	ImGui::Render();

	// Deferred Render Target Deletions
	{
		RenderTarget* target = renderer->Targets.DeletionQueue;
		while (target != nullptr && target->Next != nullptr)
		{
			if (target->Next->DestroyFrame <= renderer->CurrentFrame)
			{
				DestroyRenderTarget(target->Next);
				RenderTarget* temp = target->Next;
				target->Next = target->Next->Next;
				Pool_Free(renderer->Targets.DeletePool, temp);
			}
			else
			{
				target = target->Next;
			}
		}

		if (renderer->Targets.DeletionQueue != nullptr && renderer->Targets.DeletionQueue->DestroyFrame <= renderer->CurrentFrame)
		{
			DestroyRenderTarget(renderer->Targets.DeletionQueue);
			RenderTarget* temp = renderer->Targets.DeletionQueue;
			renderer->Targets.DeletionQueue = renderer->Targets.DeletionQueue->Next;
			Pool_Free(renderer->Targets.DeletePool, temp);
		}
	}

	VkCommandBuffer cmd = renderer->CommandBuffers[renderer->CurrentFrameIndex];
	vkResetFences(renderer->Core.Device, 1, &renderer->FrameFences[renderer->CurrentFrameIndex]);
	vkResetCommandBuffer(cmd, 0);
	
	struct Occluder
	{
		u32 DrawIndex;
		Occluder* Next;
	};

	struct ShadowCaster
	{
		Light* Light;
		Occluder* OccluderList;
		u64 DrawCommandOffset;
		u32 DrawCount;
	};

	u32 shadowCasterCount = 0;
	ShadowCaster* shadowCasters = ALLOC(g_GameMemory.FrameArena, ShadowCaster, MAX_SHADOW_CASTERS);
	memset(shadowCasters, 0, sizeof(ShadowCaster) * MAX_SHADOW_CASTERS);
	u32 shadowMapIndex = 0;
	for (u32 i = 0; i < renderer->LightCount; i++)
	{
		if (renderer->Lights[i].Type != LightType_Spot) continue;
		shadowCasters[shadowCasterCount++].Light = &renderer->Lights[i];
		renderer->Lights[i].ShadowMapIndex = shadowMapIndex++;
	}

	//Updating Uniforms
	{
		u32 uniformBufferCount = 1 + shadowCasterCount;
		Marker memMarker = Arena_Marker(g_GameMemory.FrameArena);
		u8* buffers = Arena_Alloc(g_GameMemory.FrameArena, renderer->Core.UniformBuffer.Stride * uniformBufferCount);
		memset(buffers, 0, renderer->Core.UniformBuffer.Stride* uniformBufferCount);

		// Actual Camera
		{
			UniformData* buffer = (UniformData*)buffers;
			buffer->CameraPositionWorld = camera->Position;

			glm::mat4 cameraTranslation = glm::translate(glm::mat4(1.0f), -camera->Position);
			glm::mat4 cameraRotation = glm::mat4_cast(glm::conjugate(camera->Orientation));
			glm::mat4 view = cameraRotation * cameraTranslation;
			
			glm::vec2 viewportSize = camera->Viewport.Max - camera->Viewport.Min;
			glm::mat4 projection{};
			if (camera->Type == CameraType_Perspectice)
			{
				projection = glm::perspectiveFovRH_ZO<f32>(glm::radians(camera->Perspective.FovDegrees), viewportSize.x, viewportSize.y, 0.1f, 1000.0f);
			}
			else if (camera->Type == CameraType_Orthographic)
			{
				f32 aspectRation = viewportSize.x / viewportSize.y;
				projection = glm::orthoRH_ZO(
					-camera->Orthographic.Size * aspectRation,
					camera->Orthographic.Size * aspectRation,
					-camera->Orthographic.Size,
					camera->Orthographic.Size,
					0.1f, 200.0f
				);
			}
			else
			{
				Assert(false && "Unreachable!");
			}

			projection[1][1] *= -1;
			buffer->ProjectionViewMatrix = projection * view;
		}

		// Shadow Map Cameras
		for (u32 i = 0; i < shadowCasterCount; i++)
		{
			UniformData* buffer = (UniformData*)(buffers + (renderer->Core.UniformBuffer.Stride * (1 + i)));
			Light* light = shadowCasters[i].Light;
			buffer->CameraPositionWorld = light->Position;

			glm::mat4 view = glm::lookAtRH(light->Position, light->Position + light->Direction, glm::vec3(0, 1, 0));


			glm::mat4 projection = glm::perspectiveFovRH_ZO<f32>(2.0f * acos(light->OuterAngle), SPOT_SHADOWMAP_SIZE, SPOT_SHADOWMAP_SIZE, 0.1f, light->Radius + 0.1f);
			projection[1][1] *= -1;
			buffer->ProjectionViewMatrix = projection * view;

			light->ShadowMapPVMatrix = buffer->ProjectionViewMatrix;
		}	

		memcpy( 
			(u8*)renderer->Core.UniformBuffer.MappedMemory + renderer->Core.UniformBuffer.Offsets[renderer->CurrentFrameIndex][0],
			buffers,
			renderer->Core.UniformBuffer.Stride * uniformBufferCount);

		Arena_Free(g_GameMemory.FrameArena, memMarker);
	} 

#pragma region Uploading Debug/Gizmo Data
	{
		// Lines
		{
			Material* material = ALLOC(g_GameMemory.FrameArena, Material, 1);
			material->Colour = glm::vec4(1, 1, 1, 1);
			material->ShaderType = ShaderType_GizmoLines;

			if (renderer->Core.DebugLineBuffer.LineCountLeft > 0)
			{
				RenderPacket* packet = ALLOC(g_GameMemory.FrameArena, RenderPacket, 1);
				*packet = RenderPacket{};
				packet->Mesh = &Assets_Get(renderer->Core.DebugLineBuffer.LeftMeshes[renderer->CurrentFrameIndex], AssetType_Mesh)->Mesh;
				packet->Transform = glm::identity<glm::mat4x4>();
				packet->Material = material;

				for (u32 i = 0; i < renderer->Core.DebugLineBuffer.LineCountLeft; i++)
				{
					renderer->Core.DebugLineBuffer.IndexBuffer[i * 2] = i * 2;
					renderer->Core.DebugLineBuffer.IndexBuffer[(i * 2) + 1] = (i * 2) + 1;
				}

				MeshArena_Upload(packet->Mesh->GpuVertexOffset, packet->Mesh->GpuIndexOffset,
					renderer->Core.DebugLineBuffer.VertexBuffer, renderer->Core.DebugLineBuffer.LineCountLeft * 2,
					renderer->Core.DebugLineBuffer.IndexBuffer, renderer->Core.DebugLineBuffer.LineCountLeft * 2);
				packet->Mesh->IndexCount = renderer->Core.DebugLineBuffer.LineCountLeft * 2;
				Renderer_EnqueueDraw(packet, 1, RenderListIndex_GizmoLines);

				renderer->Core.DebugLineBuffer.LineCountLeft = 0;
			}

			if (renderer->Core.DebugLineBuffer.LineCountRight > 0)
			{
				RenderPacket* packet = ALLOC(g_GameMemory.FrameArena, RenderPacket, 1);
				*packet = RenderPacket{};
				packet->Mesh = &Assets_Get(renderer->Core.DebugLineBuffer.RightMeshes[renderer->CurrentFrameIndex], AssetType_Mesh)->Mesh;
				packet->Transform = glm::identity<glm::mat4x4>();
				packet->Material = material;

				u32 baseLine = MAX_DEBUG_LINES_PER_FRAME - renderer->Core.DebugLineBuffer.LineCountRight;

				for (u32 i = baseLine; i < MAX_DEBUG_LINES_PER_FRAME; ++i)
				{
					u32 local = i - baseLine;

					renderer->Core.DebugLineBuffer.IndexBuffer[i * 2] = local * 2;
					renderer->Core.DebugLineBuffer.IndexBuffer[i * 2 + 1] = local * 2 + 1;
				}

				MeshArena_Upload(packet->Mesh->GpuVertexOffset, packet->Mesh->GpuIndexOffset,
					&renderer->Core.DebugLineBuffer.VertexBuffer[2 * (MAX_DEBUG_LINES_PER_FRAME - renderer->Core.DebugLineBuffer.LineCountRight)],
					renderer->Core.DebugLineBuffer.LineCountRight * 2,
					&renderer->Core.DebugLineBuffer.IndexBuffer[2 * (MAX_DEBUG_LINES_PER_FRAME - renderer->Core.DebugLineBuffer.LineCountRight)],
					renderer->Core.DebugLineBuffer.LineCountRight * 2);
				packet->Mesh->IndexCount = renderer->Core.DebugLineBuffer.LineCountRight * 2;
				Renderer_EnqueueDraw(packet, 1, RenderListIndex_GizmoLinesFat);

				renderer->Core.DebugLineBuffer.LineCountRight = 0;
			}
		}

		// Triangles
		if (renderer->Core.GizmoMeshBuffer.VertexCount > 0)
		{
			Material* material = ALLOC(g_GameMemory.FrameArena, Material, 1);
			material->Colour = glm::vec4(1, 1, 1, 0.3f);
			material->ShaderType = ShaderType_PolygonGizmos;

			RenderPacket* packet = ALLOC(g_GameMemory.FrameArena, RenderPacket, 1);
			*packet = RenderPacket{};
			packet->Mesh = &Assets_Get(renderer->Core.GizmoMeshBuffer.Meshes[renderer->CurrentFrameIndex], AssetType_Mesh)->Mesh;
			packet->Transform = glm::identity<glm::mat4x4>();
			packet->Material = material;

			MeshArena_Upload(packet->Mesh->GpuVertexOffset, packet->Mesh->GpuIndexOffset,
				renderer->Core.GizmoMeshBuffer.VertexBuffer, renderer->Core.GizmoMeshBuffer.VertexCount,
				renderer->Core.GizmoMeshBuffer.IndexBuffer, renderer->Core.GizmoMeshBuffer.IndexCount);
			packet->Mesh->IndexCount = renderer->Core.GizmoMeshBuffer.IndexCount;
			Renderer_EnqueueDraw(packet, 1, RenderListIndex_RoomTriangles);

			renderer->Core.GizmoMeshBuffer.VertexCount = 0;
			renderer->Core.GizmoMeshBuffer.IndexCount = 0;
		}
	}
#pragma endregion
	
	VkCommandBufferBeginInfo beginInfo{};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	VK_ASSERT(vkBeginCommandBuffer(cmd, &beginInfo));

	memcpy((u8*)renderer->Core.LightArena.MappedBuffer + renderer->Core.LightArena.Offsets[renderer->CurrentFrameIndex],
		renderer->Lights,
		sizeof(Light) * renderer->LightCount);

	// Packing draw calls + light indices
	{
		VkDrawIndexedIndirectCommand* indirectCommands = ALLOC(g_GameMemory.FrameArena, VkDrawIndexedIndirectCommand, renderer->Core.IndirectBuffer.PartitionSize / sizeof(VkDrawIndexedIndirectCommand));
		DrawData* drawData = ALLOC(g_GameMemory.FrameArena, DrawData, renderer->Core.DrawBuffer.PartitionSize / sizeof(DrawData));
		
		u32 maxDrawCount = renderer->PacketCapacity;

		u32 drawCount = 0;

		u32 maxLightIndices = renderer->Core.LightIndexArena.PartitionSize / sizeof(u32);
		u32* lightIndices = ALLOC(g_GameMemory.FrameArena, u32, maxLightIndices);
		u32 lightIndexCount = 0;
		    
		// Main draw calls
		for (u32 listIndex = 0; listIndex < RenderListIndex_COUNT; listIndex++)
		{
			RenderList* list = &renderer->RenderLists[listIndex];

			list->DrawCommandOffset = 
				(renderer->CurrentFrameIndex * renderer->Core.IndirectBuffer.PartitionSize)
				+ (sizeof(VkDrawIndexedIndirectCommand) * drawCount);

			for (u32 i = 0; i < list->Count; i++)
			{
				RenderPacket* packet = &list->Packets[i];

				indirectCommands[drawCount].firstIndex    = packet->Mesh->GpuIndexOffset / sizeof(VertexIndex);
				indirectCommands[drawCount].indexCount    = packet->Mesh->IndexCount;
				indirectCommands[drawCount].vertexOffset  = packet->Mesh->GpuVertexOffset / sizeof(GeometryVertex);
				indirectCommands[drawCount].instanceCount = 1;
				indirectCommands[drawCount].firstInstance = drawCount;

				Texture* albedo    = &Assets_Get(packet->Material->Albedo, AssetType_Texture)->Texture;
				Texture* normalMap = &Assets_Get(packet->Material->NormalMap, AssetType_Texture)->Texture;
				Texture* detailMap = &Assets_Get(packet->Material->DetailMap, AssetType_Texture)->Texture;
				 
				drawData[drawCount].AlbedoTexIndex    = albedo->GpuArrayIndex;
				drawData[drawCount].NormalMapTexIndex = normalMap->GpuArrayIndex;
				drawData[drawCount].DetailMapTexIndex = detailMap->GpuArrayIndex;
				drawData[drawCount].Colour     = packet->Material->Colour;
				drawData[drawCount].ShaderType = packet->Material->ShaderType;
				drawData[drawCount].ID         = packet->ID;
				drawData[drawCount].ModelMat   = packet->Transform;
				drawData[drawCount].NormalMat  = glm::transpose(glm::inverse(glm::mat3x3(packet->Transform)));
				drawData[drawCount].LightCount = 0;
				  
				// Light Index Generation 
				if (packet->Material->ShaderType == ShaderType_Lit)
				{
					for (u32 l = 0; l < renderer->LightCount; l++)
					{
						Light* light = &renderer->Lights[l];

						if (light->Layers == LightLayers_None || !HAS_FLAGS(packet->LightLayers, light->Layers))
						{
							continue;
						}

						if (light->Type == LightType_Directional)
						{
							goto ADD_LIGHT;
						}

						struct 
						{
							glm::vec3 Center;
							glm::vec3 Axis[3]; // Normalized world-space axes
							glm::vec3 Extent;  // Half extents in world units
						} obb;

						// Calculate OBB
						{
							glm::vec3 localCenter = (packet->Mesh->BBMin + packet->Mesh->BBMax) * 0.5f;
							glm::vec3 localExtent = (packet->Mesh->BBMax - packet->Mesh->BBMin) * 0.5f;

							obb.Center = glm::vec3(packet->Transform * glm::vec4(localCenter, 1.0f));

							// Extract scaled axes
							glm::vec3 x = glm::vec3(packet->Transform[0]);
							glm::vec3 y = glm::vec3(packet->Transform[1]);
							glm::vec3 z = glm::vec3(packet->Transform[2]);

							f32 sx = glm::length(x);
							f32 sy = glm::length(y);
							f32 sz = glm::length(z);

							obb.Axis[0] = x / sx;
							obb.Axis[1] = y / sy;
							obb.Axis[2] = z / sz;

							// Scale local extents into world space
							obb.Extent = localExtent * glm::vec3(sx, sy, sz);
						}

						b32 intersects = false;
						{
							// Closest point starts at box center
							glm::vec3 closest = obb.Center;

							// Clamp against each OBB axis
							for (u32 i = 0; i < 3; i++)
							{
								f32 distance = glm::dot(glm::vec3(light->Position) - obb.Center, obb.Axis[i]);
								distance = glm::clamp(distance, -obb.Extent[i], obb.Extent[i]);
								closest += obb.Axis[i] * distance;
							}

							glm::vec3 delta = glm::vec3(light->Position) - closest;

							intersects = glm::dot(delta, delta) <= light->Radius * light->Radius;
						}

						if (intersects) goto ADD_LIGHT;

						continue;

					ADD_LIGHT:

						if (light->Type == LightType_Spot)
						{
							u32 casterIndex = 0;
							while (shadowCasters[casterIndex].Light != light && casterIndex < shadowCasterCount)
							{
								casterIndex++;
							}

							Occluder* occluder = ALLOC(g_GameMemory.FrameArena, Occluder, 1);
							*occluder = Occluder{};
							occluder->DrawIndex = drawCount;
							SLLStackPush(shadowCasters[casterIndex].OccluderList, occluder);
						}

						if (drawData[drawCount].LightCount < 1)
						{
							drawData[drawCount].FirstLightIndexIndex = lightIndexCount;
						}
						drawData[drawCount].LightCount++;
						lightIndices[lightIndexCount++] = l;
					}
				}

				drawCount++;

				if (drawCount >= maxDrawCount) goto SUBMIT_DRAW_DATA;
			}
		}

		// ShadowMap draw calls
		for (u32 i = 0; i < shadowCasterCount; i++)
		{
			if (drawCount >= maxDrawCount) goto SUBMIT_DRAW_DATA;

			ShadowCaster* caster = &shadowCasters[i];
			caster->DrawCommandOffset =
				(renderer->CurrentFrameIndex * renderer->Core.IndirectBuffer.PartitionSize)
				+ (sizeof(VkDrawIndexedIndirectCommand) * drawCount);

			Occluder* occluder = caster->OccluderList;
			while (occluder != nullptr)
			{
				indirectCommands[drawCount] = indirectCommands[occluder->DrawIndex];
				caster->DrawCount++;
				occluder = occluder->Next;

				if (++drawCount >= maxDrawCount) goto SUBMIT_DRAW_DATA;
			}
		}

	SUBMIT_DRAW_DATA:
		if (drawCount >= maxDrawCount)
		{
			SDL_Log("Hit DrawCount imit!");
		}

		memcpy(renderer->Core.IndirectBuffer.MappedMemory + (renderer->CurrentFrameIndex * renderer->Core.IndirectBuffer.PartitionSize / sizeof(VkDrawIndexedIndirectCommand)),
			indirectCommands,
			sizeof(VkDrawIndexedIndirectCommand) * drawCount);

		memcpy((u8*)renderer->Core.DrawBuffer.MappedBuffer + renderer->CurrentFrameIndex * renderer->Core.DrawBuffer.PartitionSize,
			drawData,
			sizeof(DrawData) * drawCount);

		memcpy((u8*)renderer->Core.LightIndexArena.MappedBuffer + renderer->Core.LightIndexArena.Offsets[renderer->CurrentFrameIndex],
			lightIndices,
			sizeof(u32) * lightIndexCount);
	}

#pragma endregion

#pragma region ShadowMap Atlas Draws

	//ShadowMap Atlas unknown->attachment
	{
		VkImageMemoryBarrier barrier{};
		VK_BARRIER(barrier,
			frameBuffer.ShadowMapAtlas->Frames[renderer->CurrentFrameIndex].Image,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
			0, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1);

		vkCmdPipelineBarrier(cmd,
			VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			0, 0, nullptr, 0, nullptr,
			1, &barrier);
	}

	VkRenderingAttachmentInfo depthAttachment{};
	depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	depthAttachment.imageView = frameBuffer.ShadowMapAtlas->Frames[renderer->CurrentFrameIndex].ImageViews[0];
	depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
	depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	depthAttachment.clearValue.depthStencil = { 1, 0 };

	VkRenderingInfo renderingInfo{};
	renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
	renderingInfo.pDepthAttachment = &depthAttachment;
	renderingInfo.renderArea = { {0, 0}, {SHADOWMAP_ATLAS_SIZE, SHADOWMAP_ATLAS_SIZE} };
	renderingInfo.layerCount = 1;

	vkCmdBeginRendering(cmd, &renderingInfo);

	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.GeometryPipelineLayout, 0, 1, &renderer->Core.GlobalDescriptorSet, 0, nullptr);

	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.ShadowMapPipeline);

	VkDeviceSize vertexOffsets[] = { 0 };
	vkCmdBindVertexBuffers(cmd, 0, 1, &renderer->Core.GeometryArena.VertexBuffer, vertexOffsets);
	vkCmdBindIndexBuffer(cmd, renderer->Core.GeometryArena.IndexBuffer, 0, sizeof(VertexIndex) == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);

	VkBool32 enablesBefore[2] = { VK_TRUE, VK_FALSE };
	renderer->Core.VkCmdSetColorWriteEnableEXT(cmd, 2, enablesBefore);

	const u32 atlasTileSize = SHADOWMAP_ATLAS_SIZE / SPOT_SHADOWMAP_SIZE;

	for (u32 i = 0; i < shadowCasterCount; i++)
	{
		ShadowCaster* caster = &shadowCasters[i];

		glm::uvec2 offset{};
		offset.x = SPOT_SHADOWMAP_SIZE * (caster->Light->ShadowMapIndex % atlasTileSize);
		offset.y = SPOT_SHADOWMAP_SIZE * (caster->Light->ShadowMapIndex / atlasTileSize);

		VkViewport viewport{};
		viewport.x = offset.x;
		viewport.y = offset.y;
		viewport.width = SPOT_SHADOWMAP_SIZE;
		viewport.height = SPOT_SHADOWMAP_SIZE;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;

		VkRect2D scissor{}; 
		scissor.offset = VkOffset2D{ (i32)offset.x, (i32)offset.y };
		scissor.extent = { SPOT_SHADOWMAP_SIZE, SPOT_SHADOWMAP_SIZE };

		vkCmdSetViewport(cmd, 0, 1, &viewport);
		vkCmdSetScissor(cmd, 0, 1, &scissor);

		u32 uniformsOffset = renderer->Core.UniformBuffer.Offsets[renderer->CurrentFrameIndex][1 + i];
		u32 drawBufferOffset = renderer->CurrentFrameIndex * renderer->Core.DrawBuffer.PartitionSize;
		u32 lightArenaOffset = renderer->Core.LightArena.Offsets[renderer->CurrentFrameIndex];
		u32 lightIndicesOffset = renderer->Core.LightIndexArena.Offsets[renderer->CurrentFrameIndex];

		u32 dynamicOffsets[] =
		{
			uniformsOffset,
			drawBufferOffset,
			lightArenaOffset,
			lightIndicesOffset,
		};

		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.GeometryPipelineLayout,
			1, 1, &renderer->Core.GeometryDescriptorSet, sizeof(dynamicOffsets) / sizeof(u32), (const u32*)dynamicOffsets);

		vkCmdDrawIndexedIndirect(cmd,
			renderer->Core.IndirectBuffer.Buffer,
			caster->DrawCommandOffset,
			caster->DrawCount,
			sizeof(VkDrawIndexedIndirectCommand));
	}

	VkBool32 enablesAfter[2] = { VK_TRUE, VK_TRUE };
	renderer->Core.VkCmdSetColorWriteEnableEXT(cmd, 2, enablesAfter);

	vkCmdEndRendering(cmd);

	// ShadowMap Atlas attachment->readonly
	{
		VkImageMemoryBarrier barrier{};
		VK_BARRIER(barrier,
			frameBuffer.ShadowMapAtlas->Frames[renderer->CurrentFrameIndex].Image,
			VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
			VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1);

		vkCmdPipelineBarrier(cmd,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			0, 0, nullptr, 0, nullptr,
			1, &barrier);
	}

#pragma endregion

#pragma region Scene+Id Pick Draw
	{	
		TransitionImageLayout(cmd,
			frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].Image,
			VK_IMAGE_LAYOUT_UNDEFINED,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

		TransitionImageLayout(cmd,
			frameBuffer.IdPickTarget->Frames[renderer->CurrentFrameIndex].Image,
				VK_IMAGE_LAYOUT_UNDEFINED,
				VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

		VkRenderingAttachmentInfo colorAttachment{};
		colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorAttachment.imageView = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		colorAttachment.clearValue.color = { renderer->ClearColor.r, renderer->ClearColor.g, renderer->ClearColor.b, 1.0f };

		VkRenderingAttachmentInfo idPickAttachment{};
		idPickAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		idPickAttachment.imageView = frameBuffer.IdPickTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		idPickAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		idPickAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		idPickAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		idPickAttachment.clearValue.color = { 0 };

		VkRenderingAttachmentInfo colorAttachments[]
		{
			colorAttachment,
			idPickAttachment
		};

		VkRenderingAttachmentInfo depthAttachment{};
		depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		depthAttachment.imageView = frameBuffer.DepthTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
		depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		depthAttachment.clearValue.depthStencil = { 1, 0 };

		VkRenderingInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.colorAttachmentCount = sizeof(colorAttachments) / sizeof(VkRenderingAttachmentInfo);
		renderingInfo.pColorAttachments = colorAttachments;
		renderingInfo.pDepthAttachment = &depthAttachment;
		renderingInfo.renderArea = { {0, 0}, {(u32)frameBuffer.SceneTarget->Size.x, (u32)frameBuffer.SceneTarget->Size.y} };
		renderingInfo.layerCount = 1;

		VkViewport viewport{};
		viewport.x = 0;
		viewport.y = 0;
		viewport.width = frameBuffer.SceneTarget->Size.x;
		viewport.height = frameBuffer.SceneTarget->Size.y;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;

		VkRect2D scissor{};
		scissor.offset = VkOffset2D{ 0, 0 };
		scissor.extent = { (u32)frameBuffer.SceneTarget->Size.x, (u32)frameBuffer.SceneTarget->Size.y };

		vkCmdBeginRendering(cmd, &renderingInfo);
		vkCmdSetViewport(cmd, 0, 1, &viewport);
		vkCmdSetScissor(cmd, 0, 1, &scissor);
		vkCmdSetLineWidth(cmd, 1);

		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.GeometryPipelineLayout, 0, 1, &renderer->Core.GlobalDescriptorSet, 0, nullptr);

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.OpaquePipeline);

		VkBool32 enables[2] = { VK_TRUE, VK_TRUE };
		renderer->Core.VkCmdSetColorWriteEnableEXT(cmd, 2, enables);

		u32 uniformsOffset = renderer->Core.UniformBuffer.Offsets[renderer->CurrentFrameIndex][0];
		u32 drawBufferOffset = renderer->CurrentFrameIndex * renderer->Core.DrawBuffer.PartitionSize;
		u32 lightArenaOffset = renderer->Core.LightArena.Offsets[renderer->CurrentFrameIndex];
		u32 lightIndicesOffset = renderer->Core.LightIndexArena.Offsets[renderer->CurrentFrameIndex];

		u32 dynamicOffsets[] =
		{
			uniformsOffset,
			drawBufferOffset,
			lightArenaOffset,
			lightIndicesOffset,
		};

		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.GeometryPipelineLayout,
			1, 1, &renderer->Core.GeometryDescriptorSet, sizeof(dynamicOffsets) / sizeof(u32), (const u32*)dynamicOffsets);

		// Bind shadow map atlas
		{
			VkDescriptorImageInfo imageInfo{};
			imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			imageInfo.imageView = frameBuffer.ShadowMapAtlas->Frames[renderer->CurrentFrameIndex].ImageViews[0];
			imageInfo.sampler = renderer->Core.Samplers[SamplerIndex_ShadowmapClamp];

			VkWriteDescriptorSet write{};
			write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			write.dstSet = renderer->Core.ShadowMapDescriptorSets[renderer->CurrentFrameIndex];
			write.dstBinding = 0;
			write.descriptorCount = 1;
			write.pImageInfo = &imageInfo;
			
			vkUpdateDescriptorSets(renderer->Core.Device, 1, &write, 0, nullptr);

			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.GeometryPipelineLayout,
				2, 1, &renderer->Core.ShadowMapDescriptorSets[renderer->CurrentFrameIndex], 0, nullptr);
		}

		VkDeviceSize vertexOffsets[] = { 0 };
		vkCmdBindVertexBuffers(cmd, 0, 1, &renderer->Core.GeometryArena.VertexBuffer, vertexOffsets);
		vkCmdBindIndexBuffer(cmd, renderer->Core.GeometryArena.IndexBuffer, 0, sizeof(VertexIndex) == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);

		// Opaque Draws
		{
			RenderList* renderList = &renderer->RenderLists[RenderListIndex_Opaque];
			vkCmdDrawIndexedIndirect(cmd,
				renderer->Core.IndirectBuffer.Buffer,
				renderList->DrawCommandOffset,
				renderList->Count,
				sizeof(VkDrawIndexedIndirectCommand));
		}

		// Transparent Draws
		{
			RenderList* renderList = &renderer->RenderLists[RenderListIndex_Transparent];
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.TransparentPipeline);

			vkCmdDrawIndexedIndirect(cmd,
				renderer->Core.IndirectBuffer.Buffer,
				renderList->DrawCommandOffset,
				renderList->Count,
				sizeof(VkDrawIndexedIndirectCommand));
		}

		vkCmdEndRendering(cmd);
	}
#pragma endregion

#pragma region Post processing
	{
		const u32 bloomFirstMipLevel = 1;

		// Barrier | scene target -> shader read, pyramid clear
		{
			VkImageMemoryBarrier barriers[2] = {};

			barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barriers[0].oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			barriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			barriers[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
			barriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
			barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[0].image = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].Image;
			barriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			barriers[0].subresourceRange.baseMipLevel = 0;
			barriers[0].subresourceRange.levelCount = 1;
			barriers[0].subresourceRange.baseArrayLayer = 0;
			barriers[0].subresourceRange.layerCount = 1;

			barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barriers[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			barriers[1].newLayout = VK_IMAGE_LAYOUT_GENERAL;
			barriers[1].srcAccessMask = 0;
			barriers[1].dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[1].image = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image;
			barriers[1].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			barriers[1].subresourceRange.baseMipLevel = bloomFirstMipLevel;
			barriers[1].subresourceRange.levelCount = 1;
			barriers[1].subresourceRange.baseArrayLayer = 0;
			barriers[1].subresourceRange.layerCount = 1;

			vkCmdPipelineBarrier(cmd,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
				0, 0, nullptr, 0, nullptr,
				2, barriers);
		}

		// Bloom
		{
			// Prefilter
			{
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, renderer->Core.BloomPrepassPipeline);

				VkDescriptorImageInfo srcInfo{};
				srcInfo.imageView = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
				srcInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				srcInfo.sampler = renderer->Core.Samplers[SamplerIndex_LinearClamp];

				VkDescriptorImageInfo dstInfo{};
				dstInfo.imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel];
				dstInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;

				VkWriteDescriptorSet writes[2] = {};
				writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				writes[0].dstBinding = 0;
				writes[0].dstSet = renderer->Core.BloomPrepassDescriptorSets[renderer->CurrentFrameIndex];
				writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
				writes[0].descriptorCount = 1;
				writes[0].pImageInfo = &srcInfo;

				writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				writes[1].dstBinding = 1;
				writes[1].dstSet = renderer->Core.BloomPrepassDescriptorSets[renderer->CurrentFrameIndex];
				writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
				writes[1].descriptorCount = 1;
				writes[1].pImageInfo = &dstInfo;  

				vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[0], 0, nullptr);
				vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[1], 0, nullptr);
				 
				vkCmdBindDescriptorSets(cmd,
					VK_PIPELINE_BIND_POINT_COMPUTE,
					renderer->Core.BloomPrepassPipelineLayout,
					0, 1, &renderer->Core.BloomPrepassDescriptorSets[renderer->CurrentFrameIndex],
					0, nullptr);

				u32 width  = frameBuffer.PyramidA->Size.x >> bloomFirstMipLevel;
				u32 height = frameBuffer.PyramidA->Size.y >> bloomFirstMipLevel;
				vkCmdDispatch(cmd, (width / 8) + 1, (height / 8) + 1, 1);
			}

			// Blur
			{
				// Down Horizontal Descriptors
				{
					VkDescriptorImageInfo srcInfos[POST_BLUR_LEVELS] = {};
					VkDescriptorImageInfo dstInfos[POST_BLUR_LEVELS] = {};

					for (u32 i = 0; i < POST_BLUR_LEVELS; i++)
					{
						srcInfos[i].imageView = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel + i];
						srcInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
						srcInfos[i].sampler = renderer->Core.Samplers[SamplerIndex_LinearClamp];

						dstInfos[i].imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel + i + 1];
						dstInfos[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
					}

					VkWriteDescriptorSet writes[2] = {};
					writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
					writes[0].dstBinding = 0;
					writes[0].dstSet = renderer->Core.BlurDownHorizontalDescriptorSets[renderer->CurrentFrameIndex];
					writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
					writes[0].descriptorCount = POST_BLUR_LEVELS;
					writes[0].pImageInfo = srcInfos;

					writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
					writes[1].dstBinding = 1;
					writes[1].dstSet = renderer->Core.BlurDownHorizontalDescriptorSets[renderer->CurrentFrameIndex];
					writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
					writes[1].descriptorCount = POST_BLUR_LEVELS;
					writes[1].pImageInfo = dstInfos;

					vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[0], 0, nullptr);
					vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[1], 0, nullptr);
				}

				// Down Vertical Descriptors
				{
					VkDescriptorImageInfo srcInfos[POST_BLUR_LEVELS] = {};
					VkDescriptorImageInfo dstInfos[POST_BLUR_LEVELS] = {};

					for (u32 i = 0; i < POST_BLUR_LEVELS; i++)
					{
						srcInfos[i].imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel + i];
						srcInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
						srcInfos[i].sampler = renderer->Core.Samplers[SamplerIndex_LinearClamp];

						dstInfos[i].imageView = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel + i];
						dstInfos[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
					}

					VkWriteDescriptorSet writes[2] = {};
					writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
					writes[0].dstBinding = 0;
					writes[0].dstSet = renderer->Core.BlurDownVerticalDescriptorSets[renderer->CurrentFrameIndex];
					writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
					writes[0].descriptorCount = POST_BLUR_LEVELS;
					writes[0].pImageInfo = srcInfos;

					writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
					writes[1].dstBinding = 1;
					writes[1].dstSet = renderer->Core.BlurDownVerticalDescriptorSets[renderer->CurrentFrameIndex];
					writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
					writes[1].descriptorCount = POST_BLUR_LEVELS;
					writes[1].pImageInfo = dstInfos;

					vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[0], 0, nullptr);
					vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[1], 0, nullptr);
				}

				// Up Descriptors
				{
					VkDescriptorImageInfo srcLowInfos[POST_BLUR_LEVELS] = {};
					VkDescriptorImageInfo srcHighInfos[POST_BLUR_LEVELS] = {};
					VkDescriptorImageInfo dstInfos[POST_BLUR_LEVELS] = {};

					for (u32 i = 0; i < POST_BLUR_LEVELS; i++)
					{
						srcLowInfos[i].imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel + POST_BLUR_LEVELS - 1 - i];
						srcLowInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
						srcLowInfos[i].sampler = renderer->Core.Samplers[SamplerIndex_LinearClamp];

						srcHighInfos[i].imageView = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel + POST_BLUR_LEVELS - 2 - i];
						srcHighInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
						srcHighInfos[i].sampler = renderer->Core.Samplers[SamplerIndex_LinearClamp];

						dstInfos[i].imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel + POST_BLUR_LEVELS - 2 - i];
						dstInfos[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
					}

					srcLowInfos[0].imageView = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel + POST_BLUR_LEVELS - 1];

					VkWriteDescriptorSet writes[3] = {};
					writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
					writes[0].dstBinding = 0;
					writes[0].dstSet = renderer->Core.BlurUpDescriptorSets[renderer->CurrentFrameIndex];
					writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
					writes[0].descriptorCount = POST_BLUR_LEVELS;
					writes[0].pImageInfo = srcLowInfos;

					writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
					writes[1].dstBinding = 1;
					writes[1].dstSet = renderer->Core.BlurUpDescriptorSets[renderer->CurrentFrameIndex];
					writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
					writes[1].descriptorCount = POST_BLUR_LEVELS;
					writes[1].pImageInfo = srcHighInfos;

					writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
					writes[2].dstBinding = 2;
					writes[2].dstSet = renderer->Core.BlurUpDescriptorSets[renderer->CurrentFrameIndex];
					writes[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
					writes[2].descriptorCount = POST_BLUR_LEVELS;
					writes[2].pImageInfo = dstInfos;

					vkUpdateDescriptorSets(renderer->Core.Device, 2, &writes[0], 0, nullptr);
					vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[2], 0, nullptr);
				}

				// Downsampling
				{
					struct
					{
						i32 srcIdx = 0;
						i32 dstIdx = 0;
					} pushConstants;

					for (u32 i = 0; i < POST_BLUR_LEVELS; i++)
					{
						// Vertical
						{
							vkCmdBindDescriptorSets(cmd,
								VK_PIPELINE_BIND_POINT_COMPUTE,
								renderer->Core.BlurDownPipelineLayout,
								0, 1, &renderer->Core.BlurDownVerticalDescriptorSets[renderer->CurrentFrameIndex],
								0, nullptr);

							VkImageMemoryBarrier barriers[2] = {};

							// Source
							barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
							barriers[0].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
							barriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
							barriers[0].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
							barriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
							barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
							barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
							barriers[0].image = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image;
							barriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
							barriers[0].subresourceRange.baseMipLevel = bloomFirstMipLevel + i;
							barriers[0].subresourceRange.levelCount = 1;
							barriers[0].subresourceRange.baseArrayLayer = 0;
							barriers[0].subresourceRange.layerCount = 1;

							// Destination
							barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
							barriers[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
							barriers[1].newLayout = VK_IMAGE_LAYOUT_GENERAL;
							barriers[1].srcAccessMask = 0;
							barriers[1].dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
							barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
							barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
							barriers[1].image = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].Image;
							barriers[1].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
							barriers[1].subresourceRange.baseMipLevel = bloomFirstMipLevel + i;
							barriers[1].subresourceRange.levelCount = 1;
							barriers[1].subresourceRange.baseArrayLayer = 0;
							barriers[1].subresourceRange.layerCount = 1;

							vkCmdPipelineBarrier(cmd,
								VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
								0, 0, nullptr, 0, nullptr,
								2, barriers);

							vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, renderer->Core.BlurDownVerticalPipeline);

							pushConstants.srcIdx = i;
							pushConstants.dstIdx = i;
							vkCmdPushConstants(cmd, renderer->Core.BlurDownPipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pushConstants), &pushConstants);

							u32 width  = frameBuffer.PyramidB->Size.x >> bloomFirstMipLevel + i;
							u32 height = frameBuffer.PyramidB->Size.y >> bloomFirstMipLevel + i;
							vkCmdDispatch(cmd, (width / 8) + 1, (height / 8) + 1, 1);
						}
						 
						if (i == POST_BLUR_LEVELS - 1) break;

						// Horizontal
						{
							vkCmdBindDescriptorSets(cmd,
								VK_PIPELINE_BIND_POINT_COMPUTE,
								renderer->Core.BlurDownPipelineLayout,
								0, 1, &renderer->Core.BlurDownHorizontalDescriptorSets[renderer->CurrentFrameIndex],
								0, nullptr);

							VkImageMemoryBarrier barriers[2] = {};

							// Source
							barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
							barriers[0].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
							barriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
							barriers[0].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
							barriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
							barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
							barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
							barriers[0].image = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].Image;
							barriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
							barriers[0].subresourceRange.baseMipLevel = bloomFirstMipLevel + i;
							barriers[0].subresourceRange.levelCount = 1;
							barriers[0].subresourceRange.baseArrayLayer = 0;
							barriers[0].subresourceRange.layerCount = 1;

							// Destination
							barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
							barriers[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
							barriers[1].newLayout = VK_IMAGE_LAYOUT_GENERAL;
							barriers[1].srcAccessMask = 0;
							barriers[1].dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
							barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
							barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
							barriers[1].image = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image;
							barriers[1].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
							barriers[1].subresourceRange.baseMipLevel = bloomFirstMipLevel + i + 1;
							barriers[1].subresourceRange.levelCount = 1;
							barriers[1].subresourceRange.baseArrayLayer = 0;
							barriers[1].subresourceRange.layerCount = 1;

							vkCmdPipelineBarrier(cmd,
								VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
								0, 0, nullptr, 0, nullptr,
								2, barriers);

							vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, renderer->Core.BlurDownHorizontalPipeline);

							pushConstants.srcIdx = i;
							pushConstants.dstIdx = i;
							vkCmdPushConstants(cmd, renderer->Core.BlurDownPipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pushConstants), &pushConstants);

							u32 width  = frameBuffer.PyramidB->Size.x >> (bloomFirstMipLevel + i + 1);
							u32 height = frameBuffer.PyramidB->Size.y >> (bloomFirstMipLevel + i + 1);
							vkCmdDispatch(cmd, (width / 8) + 1, (height / 8) + 1, 1);
						}
					}
				}

				{} // Upsampling
				{
					vkCmdBindDescriptorSets(cmd,
						VK_PIPELINE_BIND_POINT_COMPUTE,
						renderer->Core.BlurUpPipelineLayout,
						0, 1, &renderer->Core.BlurUpDescriptorSets[renderer->CurrentFrameIndex],
						0, nullptr);

					struct
					{
						i32 lowIdx  = 0;
						i32 highIdx = 0;
						i32 dstIdx  = 0;
					} pushConstants;

					for (u32 i = POST_BLUR_LEVELS-1; i > 0; i--)
					{
						VkImageMemoryBarrier barriers[3] = {};
						
						// Low Source
						barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
						barriers[0].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
						barriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
						barriers[0].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
						barriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
						barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
						barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
						barriers[0].image = i == POST_BLUR_LEVELS - 1
							? frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].Image
							: frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image;
						barriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
						barriers[0].subresourceRange.baseMipLevel = bloomFirstMipLevel + i;
						barriers[0].subresourceRange.levelCount = 1;
						barriers[0].subresourceRange.baseArrayLayer = 0;
						barriers[0].subresourceRange.layerCount = 1;

						// Destination
						barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
						barriers[1].oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
						barriers[1].newLayout = VK_IMAGE_LAYOUT_GENERAL;
						barriers[1].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
						barriers[1].dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
						barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
						barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
						barriers[1].image = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image;
						barriers[1].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
						barriers[1].subresourceRange.baseMipLevel = bloomFirstMipLevel + i - 1;
						barriers[1].subresourceRange.levelCount = 1;
						barriers[1].subresourceRange.baseArrayLayer = 0;
						barriers[1].subresourceRange.layerCount = 1;

						// High Source
						barriers[2].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
						barriers[2].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
						barriers[2].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
						barriers[2].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
						barriers[2].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
						barriers[2].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
						barriers[2].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
						barriers[2].image = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].Image;
						barriers[2].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
						barriers[2].subresourceRange.baseMipLevel = bloomFirstMipLevel + i - 1;
						barriers[2].subresourceRange.levelCount = 1;
						barriers[2].subresourceRange.baseArrayLayer = 0;
						barriers[2].subresourceRange.layerCount = 1;

						u32 barrierCount = i == POST_BLUR_LEVELS - 1 ? 3 : 2;

						vkCmdPipelineBarrier(cmd,
							VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
							0, 0, nullptr, 0, nullptr,
							barrierCount, barriers);

						vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, renderer->Core.BlurUpPipeline);

						pushConstants.lowIdx  = POST_BLUR_LEVELS-1 - i;
						pushConstants.highIdx = POST_BLUR_LEVELS-1 - i;
						pushConstants.dstIdx  = POST_BLUR_LEVELS-1 - i;
						vkCmdPushConstants(cmd, renderer->Core.BlurUpPipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pushConstants), &pushConstants);
						 
						u32 width  = frameBuffer.PyramidA->Size.x >> (bloomFirstMipLevel + i - 1);
						u32 height = frameBuffer.PyramidA->Size.y >> (bloomFirstMipLevel + i - 1);
						vkCmdDispatch(cmd, (width / 8) + 1, (height / 8) + 1, 1);
					}
				}
			}
		}
		 
		{}// UberPost
		{
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, renderer->Core.UberPostPipeline);

			VkDescriptorImageInfo imageInfos[3] = {};

			imageInfos[0].imageView = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
			imageInfos[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			imageInfos[0].sampler = renderer->Core.Samplers[SamplerIndex_NearestClamp];

			imageInfos[1].imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[bloomFirstMipLevel];
			imageInfos[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			imageInfos[1].sampler = renderer->Core.Samplers[SamplerIndex_LinearClamp];

			imageInfos[2].imageView = frameBuffer.ColorB->Frames[renderer->CurrentFrameIndex].ImageViews[0];
			imageInfos[2].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
			 
			VkWriteDescriptorSet writes[3] = {};

			writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[0].dstBinding = 0;
			writes[0].dstSet = renderer->Core.UberPostDescriptorSets[renderer->CurrentFrameIndex];
			writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[0].descriptorCount = 1;
			writes[0].pImageInfo = &imageInfos[0];

			writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[1].dstBinding = 1;
			writes[1].dstSet = renderer->Core.UberPostDescriptorSets[renderer->CurrentFrameIndex];
			writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[1].descriptorCount = 1;
			writes[1].pImageInfo = &imageInfos[1];

			writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[2].dstBinding = 2;
			writes[2].dstSet = renderer->Core.UberPostDescriptorSets[renderer->CurrentFrameIndex];
			writes[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			writes[2].descriptorCount = 1;
			writes[2].pImageInfo = &imageInfos[2];

			vkUpdateDescriptorSets(renderer->Core.Device, 2, &writes[0], 0, nullptr);
			vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[2], 0, nullptr);

			vkCmdBindDescriptorSets(cmd,
				VK_PIPELINE_BIND_POINT_COMPUTE,
				renderer->Core.UberPostPipelineLayout,
				0, 1, &renderer->Core.UberPostDescriptorSets[renderer->CurrentFrameIndex],
				0, nullptr);

			VkImageMemoryBarrier barriers[2] = {};

			// scene copy
			barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barriers[0].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			barriers[0].newLayout = VK_IMAGE_LAYOUT_GENERAL;
			barriers[0].srcAccessMask = 0;
			barriers[0].dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[0].image = frameBuffer.ColorB->Frames[renderer->CurrentFrameIndex].Image;
			barriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			barriers[0].subresourceRange.baseMipLevel = 0;
			barriers[0].subresourceRange.levelCount = 1;
			barriers[0].subresourceRange.baseArrayLayer = 0;
			barriers[0].subresourceRange.layerCount = 1;

			// bloom texture
			barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barriers[1].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
			barriers[1].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			barriers[1].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			barriers[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
			barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[1].image = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image;
			barriers[1].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			barriers[1].subresourceRange.baseMipLevel = bloomFirstMipLevel;
			barriers[1].subresourceRange.levelCount = 1;
			barriers[1].subresourceRange.baseArrayLayer = 0;
			barriers[1].subresourceRange.layerCount = 1;

			vkCmdPipelineBarrier(cmd,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT , VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
				0, 0, nullptr, 0, nullptr,
				2, barriers);

			vkCmdDispatch(cmd, (frameBuffer.ColorB->Size.x / 8) + 1, (frameBuffer.ColorB->Size.y / 8) + 1, 1);
		}
		 
		// Barrier | scene target -> color attachment
		{
			VkImageMemoryBarrier barriers[1] = {};
		
			barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barriers[0].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
			barriers[0].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			barriers[0].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			barriers[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
			barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barriers[0].image = frameBuffer.ColorB->Frames[renderer->CurrentFrameIndex].Image;
			barriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			barriers[0].subresourceRange.baseMipLevel = 0;
			barriers[0].subresourceRange.levelCount = 1;
			barriers[0].subresourceRange.baseArrayLayer = 0;
			barriers[0].subresourceRange.layerCount = 1; 
			
			vkCmdPipelineBarrier(cmd,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				0, 0, nullptr, 0, nullptr,
				1, barriers);
			  
			RenderTarget* temp = frameBuffer.ColorB;
			frameBuffer.ColorB = frameBuffer.SceneTarget;
			frameBuffer.SceneTarget = temp;
		}
	}
#pragma endregion
	 
#pragma region Outlines 
	if (renderer->RenderLists[RenderListIndex_Outlines].Count > 0)
	{
		u32 downRes = 0; // base mip index. 0 for full res. 1 for half viewport resolution.

		// Silhuette Draw
		{
			{
				VkImageMemoryBarrier barriers[2] = {};

				VK_BARRIER(barriers[0],
					frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image,
					VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
					0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
					VK_IMAGE_ASPECT_COLOR_BIT, downRes, 1);

				VK_BARRIER(barriers[1],
					frameBuffer.IdPickTarget->Frames[renderer->CurrentFrameIndex].Image,
					VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
					0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
					VK_IMAGE_ASPECT_COLOR_BIT, downRes, 1);

				vkCmdPipelineBarrier(cmd,
					VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
					0, 0, nullptr, 0, nullptr,
					2, barriers);
			}

			VkRenderingAttachmentInfo colorAttachment{};
			colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			colorAttachment.imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[downRes];
			colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
			colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
			colorAttachment.clearValue.color = { 0, 0, 0, 0 };

			VkRenderingAttachmentInfo idPickAttachment{};
			idPickAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			idPickAttachment.imageView = frameBuffer.IdPickTarget->Frames[renderer->CurrentFrameIndex].ImageViews[downRes];
			idPickAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			idPickAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
			idPickAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
			idPickAttachment.clearValue.color = { 0 };

			VkRenderingAttachmentInfo colorAttachments[]
			{
				colorAttachment,
				idPickAttachment
			};

			VkRenderingAttachmentInfo depthAttachment{};
			depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			depthAttachment.imageView = frameBuffer.DepthTarget->Frames[renderer->CurrentFrameIndex].ImageViews[downRes];
			depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
			depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
			depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
			depthAttachment.clearValue.depthStencil = { 1, 0 };
			 
			VkRenderingInfo renderingInfo{};
			renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
			renderingInfo.colorAttachmentCount = sizeof(colorAttachments) / sizeof(VkRenderingAttachmentInfo);
			renderingInfo.pColorAttachments = colorAttachments;
			renderingInfo.pDepthAttachment = &depthAttachment;
			renderingInfo.renderArea = { {0,0}, {(u32)frameBuffer.SceneTarget->Size.x >> downRes, (u32)frameBuffer.SceneTarget->Size.y >> downRes } };
			renderingInfo.layerCount = 1;
			 
			VkViewport viewport{};
			viewport.x = 0;
			viewport.y = 0;
			viewport.width  = frameBuffer.SceneTarget->Size.x >> downRes;
			viewport.height = frameBuffer.SceneTarget->Size.y >> downRes;
			viewport.minDepth = 0.0f;
			viewport.maxDepth = 1.0f;

			vkCmdBeginRendering(cmd, &renderingInfo);
			vkCmdSetViewport(cmd, 0, 1, &viewport);

			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.SilhuettePipelineBack);

			VkBool32 enablesBefore[2] = { VK_TRUE, VK_FALSE };
			renderer->Core.VkCmdSetColorWriteEnableEXT(cmd, 2, enablesBefore);

			RenderList* renderList = &renderer->RenderLists[RenderListIndex_Outlines];

			vkCmdDrawIndexedIndirect(cmd,
				renderer->Core.IndirectBuffer.Buffer,
				renderList->DrawCommandOffset,
				renderList->Count,
				sizeof(VkDrawIndexedIndirectCommand));

			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.SilhuettePipelineFront);

			vkCmdDrawIndexedIndirect(cmd,
				renderer->Core.IndirectBuffer.Buffer,
				renderList->DrawCommandOffset,
				renderList->Count,
				sizeof(VkDrawIndexedIndirectCommand));

			VkBool32 enablesAfter[2] = { VK_TRUE, VK_TRUE };
			renderer->Core.VkCmdSetColorWriteEnableEXT(cmd, 2, enablesAfter);

			vkCmdEndRendering(cmd);
		}
		 
		// Blur + Downsampling
		{
			VkDescriptorImageInfo srcInfos[2] = {};
			VkDescriptorImageInfo dstInfos[2] = {};

			srcInfos[0].imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[downRes];
			srcInfos[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			srcInfos[0].sampler = renderer->Core.Samplers[0];

			dstInfos[0].imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[downRes + 1];
			dstInfos[0].imageLayout = VK_IMAGE_LAYOUT_GENERAL;

			srcInfos[1].imageView = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[downRes + 1];
			srcInfos[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			srcInfos[1].sampler = renderer->Core.Samplers[0];

			dstInfos[1].imageView = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].ImageViews[downRes + 1];
			dstInfos[1].imageLayout = VK_IMAGE_LAYOUT_GENERAL;

			struct
			{
				i32 srcMip;
				i32 dstMip;
			} pushConstants{};

			VkWriteDescriptorSet writes[2] = {};
			writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[0].dstBinding = 0;
			writes[0].dstSet = renderer->Core.OutlineBlurDescriptorSets[renderer->CurrentFrameIndex];
			writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[0].descriptorCount = 2;
			writes[0].pImageInfo = srcInfos;

			writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[1].dstBinding = 1;
			writes[1].dstSet = renderer->Core.OutlineBlurDescriptorSets[renderer->CurrentFrameIndex];
			writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			writes[1].descriptorCount = 2;
			writes[1].pImageInfo = dstInfos;

			vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[0], 0, nullptr);
			vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[1], 0, nullptr);

			vkCmdBindDescriptorSets(cmd,
				VK_PIPELINE_BIND_POINT_COMPUTE,
				renderer->Core.BlurDownPipelineLayout,
				0, 1, &renderer->Core.OutlineBlurDescriptorSets[renderer->CurrentFrameIndex],
				0, nullptr);

			// Horizontal Blur + Downsampling
			{
				VkImageMemoryBarrier barriers[2] = {};

				VK_BARRIER(barriers[0],
					frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image,
					VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
					VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
					VK_IMAGE_ASPECT_COLOR_BIT, downRes, 1);

				VK_BARRIER(barriers[1],
					frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image,
					VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
					0, VK_ACCESS_SHADER_WRITE_BIT,
					VK_IMAGE_ASPECT_COLOR_BIT, downRes + 1, 1);

				vkCmdPipelineBarrier(cmd,
					VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
					0, 0, nullptr, 0, nullptr,
					2, barriers);

				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, renderer->Core.BlurDownHorizontalPipeline);

				vkCmdPushConstants(cmd, renderer->Core.BlurDownPipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pushConstants), &pushConstants);

				u32 width  = frameBuffer.PyramidA->Size.x >> (downRes + 1);
				u32 height = frameBuffer.PyramidA->Size.y >> (downRes + 1);
				vkCmdDispatch(cmd, (width / 8) + 1, (height / 8) + 1, 1);
			}

			// Vertical Blur
			{
				VkImageMemoryBarrier barriers[2] = {};

				VK_BARRIER(barriers[0],
					frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].Image,
					VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
					VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
					VK_IMAGE_ASPECT_COLOR_BIT, downRes+1, 1);

				VK_BARRIER(barriers[1],
					frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].Image,
					VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
					0, VK_ACCESS_SHADER_WRITE_BIT,
					VK_IMAGE_ASPECT_COLOR_BIT, downRes+1, 1);

				vkCmdPipelineBarrier(cmd,
					VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
					0, 0, nullptr, 0, nullptr,
					2, barriers);

				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, renderer->Core.BlurDownVerticalPipeline);

				pushConstants.srcMip = 1;
				pushConstants.dstMip = 1;
				vkCmdPushConstants(cmd, renderer->Core.BlurDownPipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pushConstants), &pushConstants);

				u32 width  = frameBuffer.PyramidB->Size.x >> (downRes + 1);
				u32 height = frameBuffer.PyramidB->Size.y >> (downRes + 1);
				vkCmdDispatch(cmd, (width / 8) + 1, (height / 8) + 1, 1);
			}
		}

		{} // Merging
		{
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, renderer->Core.OutlineMergePipeline);

			VkDescriptorImageInfo imageInfos[4] = {};
			 
			// Original Silhouettes
			imageInfos[0].imageView   = frameBuffer.PyramidA->Frames[renderer->CurrentFrameIndex].ImageViews[downRes];
			imageInfos[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			imageInfos[0].sampler	  = renderer->Core.Samplers[0];
			
			// Blurred Silhouettes
			imageInfos[1].imageView   = frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].ImageViews[downRes + 1];
			imageInfos[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			imageInfos[1].sampler	  = renderer->Core.Samplers[0];

			// Scene Color
			imageInfos[2].imageView   = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
			imageInfos[2].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			imageInfos[2].sampler	  = renderer->Core.Samplers[0];

			// Out Image
			imageInfos[3].imageView   = frameBuffer.ColorB->Frames[renderer->CurrentFrameIndex].ImageViews[0];
			imageInfos[3].imageLayout = VK_IMAGE_LAYOUT_GENERAL;

			VkWriteDescriptorSet writes[4] = {};
			writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[0].dstBinding = 0;
			writes[0].dstSet = renderer->Core.OutlineMergeDescriptorSets[renderer->CurrentFrameIndex];
			writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[0].descriptorCount = 1;
			writes[0].pImageInfo = &imageInfos[0];

			writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[1].dstBinding = 1;
			writes[1].dstSet = renderer->Core.OutlineMergeDescriptorSets[renderer->CurrentFrameIndex];
			writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[1].descriptorCount = 1;
			writes[1].pImageInfo = &imageInfos[1];
			 
			writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[2].dstBinding = 2;
			writes[2].dstSet = renderer->Core.OutlineMergeDescriptorSets[renderer->CurrentFrameIndex];
			writes[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[2].descriptorCount = 1;  
			writes[2].pImageInfo = &imageInfos[2];

			writes[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[3].dstBinding = 3;
			writes[3].dstSet = renderer->Core.OutlineMergeDescriptorSets[renderer->CurrentFrameIndex];
			writes[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			writes[3].descriptorCount = 1;
			writes[3].pImageInfo = &imageInfos[3];

			vkUpdateDescriptorSets(renderer->Core.Device, 3, &writes[0], 0, nullptr);
			vkUpdateDescriptorSets(renderer->Core.Device, 1, &writes[3], 0, nullptr);

			vkCmdBindDescriptorSets(cmd, 
				VK_PIPELINE_BIND_POINT_COMPUTE,
				renderer->Core.OutlineMergePipelineLayout,
				0, 1, &renderer->Core.OutlineMergeDescriptorSets[renderer->CurrentFrameIndex],
				0, nullptr); 

			VkImageMemoryBarrier barriers[3] = {};
			 
			// Blurred Texture
			VK_BARRIER(barriers[0],
				frameBuffer.PyramidB->Frames[renderer->CurrentFrameIndex].Image,
				VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
				VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
				VK_IMAGE_ASPECT_COLOR_BIT, downRes + 1, 1);
			
			// Scene Color (framebuffer)
			VK_BARRIER(barriers[1],
				frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].Image,
				VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
				VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
				VK_IMAGE_ASPECT_COLOR_BIT, 0, 1);

			// Out Image
			VK_BARRIER(barriers[2],
				frameBuffer.ColorB->Frames[renderer->CurrentFrameIndex].Image,
				VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
				0, VK_ACCESS_SHADER_WRITE_BIT,
				VK_IMAGE_ASPECT_COLOR_BIT, 0, 1);

			vkCmdPipelineBarrier(cmd,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
				0, 0, nullptr, 0, nullptr,
				3, barriers);

			ImVec4 imguicol = ImGui::GetStyleColorVec4(ImGuiCol_TabHovered);
			renderer->OutlineColor = 1.5f * glm::vec4(imguicol.x, imguicol.y, imguicol.z, imguicol.w);
			
			vkCmdPushConstants(cmd, renderer->Core.OutlineMergePipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(renderer->OutlineColor), &renderer->OutlineColor);

			u32 width  = frameBuffer.ColorB->Size.x;
			u32 height = frameBuffer.ColorB->Size.y;
			vkCmdDispatch(cmd, (width / 8) + 1, (height / 8) + 1, 1);
		}

		{} // Swap Color Buffers
		{
			VkImageMemoryBarrier barrier{};
			VK_BARRIER(barrier,
				frameBuffer.ColorB->Frames[renderer->CurrentFrameIndex].Image,
				VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
				VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
				VK_IMAGE_ASPECT_COLOR_BIT, 0, 1);

			vkCmdPipelineBarrier(cmd,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				0, 0, nullptr, 0, nullptr,
				1, &barrier);

			RenderTarget* temp = frameBuffer.ColorB;
			frameBuffer.ColorB = frameBuffer.SceneTarget;
			frameBuffer.SceneTarget = temp;
		}
	}
#pragma endregion

#pragma region Gizmo+Debug Rendering
	
	{}

	// Room Triangles
	{
		VkRenderingAttachmentInfo colorAttachment{};
		colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorAttachment.imageView = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		colorAttachment.clearValue.color = { renderer->ClearColor.r, renderer->ClearColor.g, renderer->ClearColor.b, 1.0f };

		VkRenderingAttachmentInfo idPickAttachment{};
		idPickAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		idPickAttachment.imageView = frameBuffer.IdPickTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		idPickAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		idPickAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		idPickAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		idPickAttachment.clearValue.color = { 0 };

		VkRenderingAttachmentInfo colorAttachments[]
		{
			colorAttachment,
			idPickAttachment
		};

		VkRenderingAttachmentInfo depthAttachment{};
		depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		depthAttachment.imageView = frameBuffer.DepthTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
		depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		depthAttachment.clearValue.depthStencil = { 1, 0 };

		VkRenderingInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.colorAttachmentCount = sizeof(colorAttachments) / sizeof(VkRenderingAttachmentInfo);
		renderingInfo.pColorAttachments = colorAttachments;
		renderingInfo.pDepthAttachment = &depthAttachment;
		renderingInfo.renderArea = { {0, 0}, {(u32)frameBuffer.SceneTarget->Size.x, (u32)frameBuffer.SceneTarget->Size.y} };
		renderingInfo.layerCount = 1;

		VkViewport viewport{};
		viewport.x = 0;
		viewport.y = 0;
		viewport.width = frameBuffer.SceneTarget->Size.x;
		viewport.height = frameBuffer.SceneTarget->Size.y;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;

		vkCmdBeginRendering(cmd, &renderingInfo);
		vkCmdSetViewport(cmd, 0, 1, &viewport);

		RenderList* renderList = &renderer->RenderLists[RenderListIndex_RoomTriangles];

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.RoomWireframePipeline);
		vkCmdDrawIndexedIndirect(cmd,
			renderer->Core.IndirectBuffer.Buffer,
			renderList->DrawCommandOffset,
			renderList->Count,
			sizeof(VkDrawIndexedIndirectCommand));

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.RoomTrianglesPipeline);
		vkCmdDrawIndexedIndirect(cmd,
			renderer->Core.IndirectBuffer.Buffer,
			renderList->DrawCommandOffset,
			renderList->Count,
			sizeof(VkDrawIndexedIndirectCommand));
		
		vkCmdEndRendering(cmd);
	}

	// Handles + Lines
	{
		VkRenderingAttachmentInfo colorAttachment{};
		colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorAttachment.imageView = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		colorAttachment.clearValue.color = { renderer->ClearColor.r, renderer->ClearColor.g, renderer->ClearColor.b, 1.0f };

		VkRenderingAttachmentInfo idPickAttachment{};
		idPickAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		idPickAttachment.imageView = frameBuffer.IdPickTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		idPickAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		idPickAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		idPickAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		idPickAttachment.clearValue.color = { 0 };

		VkRenderingAttachmentInfo colorAttachments[]
		{
			colorAttachment,
			idPickAttachment
		}; 

		VkRenderingAttachmentInfo depthAttachment{};
		depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		depthAttachment.imageView = frameBuffer.DepthTarget->Frames[renderer->CurrentFrameIndex].ImageViews[0];
		depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
		depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		depthAttachment.clearValue.depthStencil = { 1, 0 };

		VkRenderingInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.colorAttachmentCount = sizeof(colorAttachments) / sizeof(VkRenderingAttachmentInfo);
		renderingInfo.pColorAttachments = colorAttachments;
		renderingInfo.pDepthAttachment = &depthAttachment;
		renderingInfo.renderArea = { {0, 0}, {(u32)frameBuffer.SceneTarget->Size.x, (u32)frameBuffer.SceneTarget->Size.y} };
		renderingInfo.layerCount = 1;

		VkViewport viewport{};
		viewport.x = 0;
		viewport.y = 0;
		viewport.width  = frameBuffer.SceneTarget->Size.x;
		viewport.height = frameBuffer.SceneTarget->Size.y;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;

		vkCmdBeginRendering(cmd, &renderingInfo);
		vkCmdSetViewport(cmd, 0, 1, &viewport);

		// Line Draws
		{
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.DebugLinePipeline);

			vkCmdSetLineWidth(cmd, 1.0f);

			RenderList* renderList = &renderer->RenderLists[RenderListIndex_GizmoLines];
			vkCmdDrawIndexedIndirect(cmd,
				renderer->Core.IndirectBuffer.Buffer,
				renderList->DrawCommandOffset,
				renderList->Count,
				sizeof(VkDrawIndexedIndirectCommand));
		}

		// Fat Line Draws
		{
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.DebugLinePipeline);

			vkCmdSetLineWidth(cmd, 6.0f);

			RenderList* renderList = &renderer->RenderLists[RenderListIndex_GizmoLinesFat];
			vkCmdDrawIndexedIndirect(cmd,
				renderer->Core.IndirectBuffer.Buffer,
				renderList->DrawCommandOffset,
				renderList->Count,
				sizeof(VkDrawIndexedIndirectCommand));
		}

		// Gizmo Draws
		{
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->Core.GizmoHandlesPipeline);

			RenderList* renderList = &renderer->RenderLists[RenderListIndex_Gizmos];
			vkCmdDrawIndexedIndirect(cmd,
				renderer->Core.IndirectBuffer.Buffer,
				renderList->DrawCommandOffset,
				renderList->Count,
				sizeof(VkDrawIndexedIndirectCommand));
		}

		vkCmdEndRendering(cmd);
	}	
#pragma endregion

#pragma region Id Pick Readback
	{
		TransitionImageLayout(cmd,
			frameBuffer.IdPickTarget->Frames[renderer->CurrentFrameIndex].Image,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		
		Input* input = (Input*)g_GameMemory.Input;

		if (input->MousePosition.x > 0 && input->MousePosition.y > 0 && input->MousePosition.x < frameBuffer.IdPickTarget->Size.x && input->MousePosition.y < frameBuffer.IdPickTarget->Size.y)
		{
			VkBufferImageCopy copyInfo{};
			copyInfo.bufferOffset = 0;
			copyInfo.bufferRowLength = 0;
			copyInfo.bufferImageHeight = 0;
			copyInfo.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			copyInfo.imageSubresource.mipLevel = 0;
			copyInfo.imageSubresource.baseArrayLayer = 0;
			copyInfo.imageSubresource.layerCount = 1;
			copyInfo.imageOffset.x = (int32_t)input->MousePosition.x;
			copyInfo.imageOffset.y = (int32_t)input->MousePosition.y;
			copyInfo.imageOffset.z = 0;
			copyInfo.imageExtent.width = 1;
			copyInfo.imageExtent.height = 1;
			copyInfo.imageExtent.depth = 1;
			vkCmdCopyImageToBuffer(cmd, frameBuffer.IdPickTarget->Frames[renderer->CurrentFrameIndex].Image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, renderer->Core.IdPickBuffer.Buffer, 1, &copyInfo);
		}
	}
#pragma endregion
	 
	if (camera->RenderToSwapchain) // Blit scene target -> swapchain image
	{
		VkImageMemoryBarrier transferBarriers[2] = {};
		transferBarriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		transferBarriers[0].oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		transferBarriers[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		transferBarriers[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		transferBarriers[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
		transferBarriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		transferBarriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		transferBarriers[0].image = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].Image;
		transferBarriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		transferBarriers[0].subresourceRange.baseMipLevel = 0;
		transferBarriers[0].subresourceRange.levelCount = 1;
		transferBarriers[0].subresourceRange.baseArrayLayer = 0;
		transferBarriers[0].subresourceRange.layerCount = 1;

		transferBarriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		transferBarriers[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		transferBarriers[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		transferBarriers[1].srcAccessMask = 0;
		transferBarriers[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		transferBarriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		transferBarriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		transferBarriers[1].image = frameBuffer.PresentTarget->Frames[swapchainIndex].Image;
		transferBarriers[1].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		transferBarriers[1].subresourceRange.baseMipLevel = 0;
		transferBarriers[1].subresourceRange.levelCount = 1;
		transferBarriers[1].subresourceRange.baseArrayLayer = 0;
		transferBarriers[1].subresourceRange.layerCount = 1;

		vkCmdPipelineBarrier(cmd,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
			0, 0, nullptr, 0, nullptr,
			2, transferBarriers);

		VkImageBlit blitRegion{};
		blitRegion.srcOffsets[0] = { 0, 0, 0 };
		blitRegion.srcOffsets[1] =
		{
			(i32)frameBuffer.SceneTarget->Size.x,
			(i32)frameBuffer.SceneTarget->Size.y,
			1
		};

		blitRegion.dstOffsets[0] = { 0, 0, 0 };
		blitRegion.dstOffsets[1] =
		{
			(i32)frameBuffer.PresentTarget->Size.x,
			(i32)frameBuffer.PresentTarget->Size.y,
			1
		};
		blitRegion.srcSubresource.mipLevel = 0;
		blitRegion.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		blitRegion.srcSubresource.baseArrayLayer = 0;
		blitRegion.srcSubresource.layerCount = 1;
		blitRegion.dstSubresource.mipLevel = 0;
		blitRegion.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		blitRegion.dstSubresource.baseArrayLayer = 0;
		blitRegion.dstSubresource.layerCount = 1;

		vkCmdBlitImage(cmd,
			frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].Image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			frameBuffer.PresentTarget->Frames[swapchainIndex].Image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1, &blitRegion, VK_FILTER_NEAREST);

		VkImageMemoryBarrier outBarrier{};
		outBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		outBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		outBarrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		outBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		outBarrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		outBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		outBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		outBarrier.image = frameBuffer.PresentTarget->Frames[swapchainIndex].Image;
		outBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		outBarrier.subresourceRange.baseMipLevel = 0;
		outBarrier.subresourceRange.levelCount = 1;
		outBarrier.subresourceRange.baseArrayLayer = 0;
		outBarrier.subresourceRange.layerCount = 1;

		vkCmdPipelineBarrier(cmd,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			0, 0, nullptr, 0, nullptr,
			1, &outBarrier);
	}
	else // Transition scene target to read to be used by imgui
	{
		VkImageMemoryBarrier barriers[2] = {};

		// Scene target -> shader read
		barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barriers[0].oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		barriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		barriers[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		barriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barriers[0].image = frameBuffer.SceneTarget->Frames[renderer->CurrentFrameIndex].Image;
		barriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		barriers[0].subresourceRange.baseMipLevel = 0;
		barriers[0].subresourceRange.levelCount = 1;
		barriers[0].subresourceRange.baseArrayLayer = 0;
		barriers[0].subresourceRange.layerCount = 1;

		// Swapchain image -> color attachment
		barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barriers[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		barriers[1].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		barriers[1].srcAccessMask = 0;
		barriers[1].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barriers[1].image = frameBuffer.PresentTarget->Frames[swapchainIndex].Image;
		barriers[1].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		barriers[1].subresourceRange.baseMipLevel = 0;
		barriers[1].subresourceRange.levelCount = 1;
		barriers[1].subresourceRange.baseArrayLayer = 0;
		barriers[1].subresourceRange.layerCount = 1;

		vkCmdPipelineBarrier(cmd,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			0, 0, nullptr, 0, nullptr,
			2, barriers); 
	}
	   
	renderer->Targets.FrameBufferOutput = frameBuffer.SceneTarget;
	
#pragma region ImGui Draw
	{ 
		VkRenderingAttachmentInfo colorAttachment{};
		colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorAttachment.imageView = frameBuffer.PresentTarget->Frames[swapchainIndex].ImageViews[0]; 
		colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL; 
		colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE; 
		   
		VkRenderingInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.colorAttachmentCount = 1;
		renderingInfo.pColorAttachments = &colorAttachment;
		renderingInfo.renderArea = { {0, 0}, {(u32)frameBuffer.PresentTarget->Size.x, (u32)frameBuffer.PresentTarget->Size.y} };
		renderingInfo.layerCount = 1;
		renderingInfo.colorAttachmentCount = 1;
		 
		vkCmdBeginRendering(cmd, &renderingInfo);
		
		ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
		
		vkCmdEndRendering(cmd);
	}
#pragma endregion

#pragma region Presentation
	{
		TransitionImageLayout(cmd,
			frameBuffer.PresentTarget->Frames[swapchainIndex].Image,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);

		VK_ASSERT(vkEndCommandBuffer(cmd));

		const VkSemaphore waitSemaphores[] = { renderer->ImageAvailableSemaphores[renderer->CurrentFrameIndex] };
		constexpr VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
		const VkSemaphore signalSemaphores[] = { renderer->RenderFinishedSemaphores[renderer->CurrentFrameIndex] };

		VkSubmitInfo submitInfo{};
		submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submitInfo.waitSemaphoreCount = 1;
		submitInfo.pWaitSemaphores = waitSemaphores;
		submitInfo.pWaitDstStageMask = waitStages;
		submitInfo.commandBufferCount = 1;
		submitInfo.pCommandBuffers = &cmd;
		submitInfo.signalSemaphoreCount = 1;
		submitInfo.pSignalSemaphores = signalSemaphores;

		//VK_ASSERT(vkQueueSubmit(renderer->Core.Queue, 1, &submitInfo, renderer->FrameFences[renderer->CurrentFrameIndex]));
		VkResult dddddd = vkQueueSubmit(renderer->Core.Queue, 1, &submitInfo, renderer->FrameFences[renderer->CurrentFrameIndex]);
		VK_ASSERT(dddddd);

		VkPresentInfoKHR presentInfo{};
		presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		presentInfo.waitSemaphoreCount = 1;
		presentInfo.pWaitSemaphores = signalSemaphores;
		presentInfo.swapchainCount = 1;
		presentInfo.pSwapchains = &renderer->Core.VkSwapchain;
		presentInfo.pImageIndices = &swapchainIndex;

		const VkResult queuePresentResult = vkQueuePresentKHR(renderer->Core.Queue, &presentInfo);
		if (queuePresentResult == VK_ERROR_OUT_OF_DATE_KHR || queuePresentResult == VK_SUBOPTIMAL_KHR)
		{
			RecreateSwapchain();
		}
		else Assert(queuePresentResult == VK_SUCCESS);
	}
#pragma endregion
	 
	// Cleaning Render Lists
	{
		for (u32 i = 0; i < RenderListIndex_COUNT; i++)
		{
			renderer->RenderLists[i].Count = 0;
		}

		renderer->LightCount = 0;
	} 

	renderer->CurrentFrame++;
	renderer->CurrentFrameIndex = renderer->CurrentFrame % FRAMES_IN_FLIGHT;
}
	 
RenderTarget CreateRenderTarget(RenderTargetType type, glm::uvec2 size, VkFormat format, RenderTargetFlags flags)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	RenderTarget target{};
	target.Type = type;
	target.Flags = flags;
	target.Size = size;
	target.Format = format;

	VkImageUsageFlags usageFlags{};
	switch (type)
	{
	case RenderTargetType_Color:
		usageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		break;
	case RenderTargetType_Depth:
		usageFlags = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
		break;
	default:
		Assert(false);
	}

	if (flags & RenderTargetFlags_TransferSource)	   usageFlags |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	if (flags & RenderTargetFlags_TransferDestination) usageFlags |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	if (flags & RenderTargetFlags_Sampled)			   usageFlags |= VK_IMAGE_USAGE_SAMPLED_BIT;
	if (flags & RenderTargetFlags_StorageImage)		   usageFlags |= VK_IMAGE_USAGE_STORAGE_BIT;
	if (flags & RenderTargetFlags_RegisterWithImGui)   usageFlags |= VK_IMAGE_USAGE_SAMPLED_BIT;

	VkImageAspectFlags aspectFlags{};
	switch (type)
	{
	case RenderTargetType_Color:
		aspectFlags = VK_IMAGE_ASPECT_COLOR_BIT;
		break;
	case RenderTargetType_Depth:
		aspectFlags = VK_IMAGE_ASPECT_DEPTH_BIT;
		break;
	default:
		Assert(false);
	}

	VkCommandBuffer cmd = BeginSingleTimeCommands();

	target.MipCount = (flags & RenderTargetFlags_CreateMips)
		? (u32)log2f(Max(size.x, size.y))
		: 1;
	target.MipCount = Min(target.MipCount, MAX_TEXTURE_MIPS);

	for (u32 frame = 0; frame < renderer->SwapchainSize; frame++)
	{
		VkImageCreateInfo imageInfo{};
		imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		imageInfo.imageType = VK_IMAGE_TYPE_2D;
		imageInfo.format = format;
		imageInfo.extent = { size.x, size.y, 1 };
		imageInfo.mipLevels = target.MipCount;
		imageInfo.arrayLayers = 1;
		imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
		imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
		imageInfo.usage = usageFlags;
		imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		VK_ASSERT(vkCreateImage(renderer->Core.Device, &imageInfo, nullptr, &target.Frames[frame].Image));
		
		VkMemoryRequirements memoryRequirements;
		vkGetImageMemoryRequirements(renderer->Core.Device, target.Frames[frame].Image, &memoryRequirements);

		VkMemoryAllocateInfo alloc{};
		alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		alloc.allocationSize = memoryRequirements.size;
		alloc.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

		vkAllocateMemory(renderer->Core.Device, &alloc, nullptr, &target.Frames[frame].Memory);
		vkBindImageMemory(renderer->Core.Device, target.Frames[frame].Image, target.Frames[frame].Memory, 0);

		for (u32 i = 0; i < target.MipCount; i++)
		{
			VkImageViewCreateInfo viewInfo{};
			viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
			viewInfo.image = target.Frames[frame].Image;
			viewInfo.format = format;
			viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
			viewInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
			viewInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
			viewInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
			viewInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
			viewInfo.subresourceRange.aspectMask = aspectFlags;
			viewInfo.subresourceRange.baseMipLevel = i;
			viewInfo.subresourceRange.levelCount = 1;
			viewInfo.subresourceRange.baseArrayLayer = 0;
			viewInfo.subresourceRange.layerCount = 1;
			VK_ASSERT(vkCreateImageView(renderer->Core.Device, &viewInfo, nullptr, &target.Frames[frame].ImageViews[i]));
		}

		if (type == RenderTargetType_Depth)
		{
			VkImageMemoryBarrier barrier{};
			VK_BARRIER(barrier,
				target.Frames[frame].Image,
				VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
				0, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
				VK_IMAGE_ASPECT_DEPTH_BIT, 0, target.MipCount);

			vkCmdPipelineBarrier(cmd,
				VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
				0, 0, nullptr, 0, nullptr,
				1, &barrier);
		}

		if (flags & RenderTargetFlags_RegisterWithImGui)
		{
			TransitionImageLayout(cmd, target.Frames[frame].Image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, aspectFlags);
			target.Frames[frame].ImGuiDescriptorSet = ImGui_ImplVulkan_AddTexture(renderer->Core.Samplers[0], target.Frames[frame].ImageViews[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}
	}

	EndSingleTimeCommands(cmd);

	return target;
}

void DestroyRenderTarget(RenderTarget* target)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	for (u32 i = 0; i < renderer->SwapchainSize; i++)
	{
		if (target->Flags & RenderTargetFlags_RegisterWithImGui)
		{
			ImGui_ImplVulkan_RemoveTexture(target->Frames[i].ImGuiDescriptorSet);
		}

		for (u32 mip = 0; mip < target->MipCount; mip++)
		{
			vkDestroyImageView(renderer->Core.Device, target->Frames[i].ImageViews[mip], nullptr);
		}

		if (!(target->Flags & RenderTargetFlags_SwapchainImage))
		{
			vkDestroyImage(renderer->Core.Device, target->Frames[i].Image, nullptr);
			vkFreeMemory(renderer->Core.Device, target->Frames[i].Memory, nullptr);
		}
	}
}

void ResizeRenderTarget(RenderTarget* target, glm::uvec2 size)
{
	Assert((target->Flags & RenderTargetFlags_SwapchainImage) == 0);
	
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;
	vkDeviceWaitIdle(renderer->Core.Device);

	RenderTargetType type = target->Type;
	VkFormat format = target->Format;
	RenderTargetFlags flags = target->Flags;

	RenderTarget* destroyTarget = (RenderTarget*)Pool_Alloc(renderer->Targets.DeletePool, sizeof(RenderTarget));
	*destroyTarget = *target;
	destroyTarget->DestroyFrame = renderer->CurrentFrame + FRAMES_IN_FLIGHT;
	destroyTarget->Next = renderer->Targets.DeletionQueue;
	renderer->Targets.DeletionQueue = destroyTarget;
	
	*target = CreateRenderTarget(type, size, format, flags);
}

void DestroySwapchain()
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	vkDeviceWaitIdle(renderer->Core.Device);

	vkFreeCommandBuffers(renderer->Core.Device, renderer->Core.CommandPool, renderer->SwapchainSize, renderer->CommandBuffers);

	DestroyRenderTarget(&renderer->Targets.Swapchain);

	for (u32 i = 0; i < renderer->SwapchainSize; i++)
	{
		vkDestroySemaphore(renderer->Core.Device, renderer->ImageAvailableSemaphores[i], nullptr);
		vkDestroySemaphore(renderer->Core.Device, renderer->RenderFinishedSemaphores[i], nullptr);
		vkDestroyFence(renderer->Core.Device, renderer->FrameFences[i], nullptr);
	}

	vkDestroySwapchainKHR(renderer->Core.Device, renderer->Core.VkSwapchain, nullptr);
}

void RecreateSwapchain()
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	i32 windowX, windowY;
	SDL_GetWindowSize(renderer->Window, &windowX, &windowY);
	glm::uvec2 size = glm::uvec2(windowX, windowY);

	vkDeviceWaitIdle(renderer->Core.Device);
	SDL_Log("Rebuilding the framebuffer\n");
	
	if (renderer->SwapchainSize != 0) DestroySwapchain();

	VkSurfaceCapabilitiesKHR surfaceCapabilities{};
	VK_ASSERT(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(renderer->Core.PhysicalDevice, renderer->Core.Surface, &surfaceCapabilities));
	u32 imageCount = Min(Max(FRAMES_IN_FLIGHT, surfaceCapabilities.minImageCount), surfaceCapabilities.maxImageCount);

	u32 presentModeCount = 0;
	vkGetPhysicalDeviceSurfacePresentModesKHR(renderer->Core.PhysicalDevice, renderer->Core.Surface, &presentModeCount, nullptr);
	VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
	VkPresentModeKHR* availablePresentModes = ALLOC(g_GameMemory.FrameArena, VkPresentModeKHR, presentModeCount);
	vkGetPhysicalDeviceSurfacePresentModesKHR(renderer->Core.PhysicalDevice, renderer->Core.Surface, &presentModeCount, availablePresentModes);
	for (u32 i = 0; i < presentModeCount; i++)
	{
		if (availablePresentModes[i] == VK_PRESENT_MODE_MAILBOX_KHR)
		{
			presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
			break;
		}
	}
	
	u32 surfaceFormatCount = 0;
	VK_ASSERT(vkGetPhysicalDeviceSurfaceFormatsKHR(renderer->Core.PhysicalDevice, renderer->Core.Surface, &surfaceFormatCount, nullptr));
	VkSurfaceFormatKHR* surfaceFormats = ALLOC(g_GameMemory.FrameArena, VkSurfaceFormatKHR, surfaceFormatCount);
	VK_ASSERT(vkGetPhysicalDeviceSurfaceFormatsKHR(renderer->Core.PhysicalDevice, renderer->Core.Surface, &surfaceFormatCount, surfaceFormats));
	VkSurfaceFormatKHR swapchainFormat{};
	for (u32 i = 0; i < surfaceFormatCount; i++)
	{
		if (surfaceFormats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
			&& surfaceFormats[i].format == VK_FORMAT_B8G8R8A8_UNORM)
		{
			swapchainFormat = surfaceFormats[i];
			break;
		}
	}  
	Assert(swapchainFormat.format != VK_FORMAT_UNDEFINED);
	renderer->SwapchainFormat = swapchainFormat.format;
	  
	VkSwapchainCreateInfoKHR swapchainInfo{};
	swapchainInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	swapchainInfo.surface = renderer->Core.Surface;
	swapchainInfo.oldSwapchain = VK_NULL_HANDLE;
	swapchainInfo.presentMode = presentMode;
	swapchainInfo.clipped = VK_TRUE;
	swapchainInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	swapchainInfo.imageArrayLayers = 1;
	swapchainInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	swapchainInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	swapchainInfo.imageArrayLayers = 1;
	swapchainInfo.minImageCount = imageCount;
	swapchainInfo.imageFormat = renderer->SwapchainFormat;
	swapchainInfo.imageColorSpace = swapchainFormat.colorSpace;
	swapchainInfo.imageExtent.width = size.x;
	swapchainInfo.imageExtent.height = size.y;
	swapchainInfo.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	VK_ASSERT(vkCreateSwapchainKHR(renderer->Core.Device, &swapchainInfo, nullptr, &renderer->Core.VkSwapchain));

	renderer->Targets.Swapchain.Type = RenderTargetType_Color;
	renderer->Targets.Swapchain.Flags = RenderTargetFlags_SwapchainImage | RenderTargetFlags_TransferDestination;
	renderer->Targets.Swapchain.Size = size;
	renderer->Targets.Swapchain.Format = renderer->SwapchainFormat;

	//copying swapchain images and creating views for them
	VK_ASSERT(vkGetSwapchainImagesKHR(renderer->Core.Device, renderer->Core.VkSwapchain, &renderer->SwapchainSize, nullptr));
	VkImage* images = ALLOC(g_GameMemory.FrameArena, VkImage, renderer->SwapchainSize);
	VK_ASSERT(vkGetSwapchainImagesKHR(renderer->Core.Device, renderer->Core.VkSwapchain, &renderer->SwapchainSize, images));
	for (u32 i = 0; i < renderer->SwapchainSize; i++)
	{
		renderer->Targets.Swapchain.Frames[i].Image = images[i];
	}

	for (u32 i = 0; i < renderer->SwapchainSize; i++)
	{
		VkImageViewCreateInfo viewInfo{};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = renderer->Targets.Swapchain.Frames[i].Image;
		viewInfo.format = renderer->SwapchainFormat;
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
		viewInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
		viewInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
		viewInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
		viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		viewInfo.subresourceRange.baseMipLevel = 0;
		viewInfo.subresourceRange.levelCount = 1;
		viewInfo.subresourceRange.baseArrayLayer = 0;
		viewInfo.subresourceRange.layerCount = 1;
		VK_ASSERT(vkCreateImageView(renderer->Core.Device, &viewInfo, nullptr, &renderer->Targets.Swapchain.Frames[i].ImageViews[0]));
	}

	VkCommandBufferAllocateInfo commandAllocInfo{};
	commandAllocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	commandAllocInfo.commandPool = renderer->Core.CommandPool;
	commandAllocInfo.commandBufferCount = renderer->SwapchainSize;
	commandAllocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	VK_ASSERT(vkAllocateCommandBuffers(renderer->Core.Device, &commandAllocInfo, renderer->CommandBuffers));

	for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
	{
		VkSemaphoreCreateInfo semaphoreInfo{};
		semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		VK_ASSERT(vkCreateSemaphore(renderer->Core.Device, &semaphoreInfo, nullptr, &renderer->ImageAvailableSemaphores[i]));
		VK_ASSERT(vkCreateSemaphore(renderer->Core.Device, &semaphoreInfo, nullptr, &renderer->RenderFinishedSemaphores[i]));

		VkFenceCreateInfo fenceInfo{};
		fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		VK_ASSERT(vkCreateFence(renderer->Core.Device, &fenceInfo, nullptr, &renderer->FrameFences[i]));
	}

	VkFormat candidates[] = { VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT };
	VkFormat depthFormat{};
	for (u32 i = 0; i < sizeof(candidates)/sizeof(VkFormat); i++)
	{
		VkFormatProperties properties;
		vkGetPhysicalDeviceFormatProperties(renderer->Core.PhysicalDevice, candidates[i], &properties);
		if ((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) == VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
		{
			depthFormat = candidates[i];
			break;
		}
	}
	Assert(depthFormat != VK_FORMAT_UNDEFINED);
	renderer->DepthFormat = depthFormat;
}

void Renderer_UploadTexture(Texture* texture, u8* pixels, u64 pixelsSize, bool createImTextureRef)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	Assert(renderer->Core.TextureArena.Allocated < renderer->Core.TextureArena.Slots);
	Assert(pixelsSize <= renderer->Core.TextureArena.StagingBufferSize);
	memcpy(renderer->Core.TextureArena.MappedStagingMemory, pixels, pixelsSize);

	VkImageCreateInfo imageInfo{};
	imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	imageInfo.imageType = VK_IMAGE_TYPE_2D;
	imageInfo.format = texture->Format;
	imageInfo.extent = { texture->Width, texture->Height, 1 };
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 1;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.usage =
		VK_IMAGE_USAGE_SAMPLED_BIT |
		VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	VK_ASSERT(vkCreateImage(renderer->Core.Device, &imageInfo, nullptr, &texture->Image));

	VkMemoryRequirements memoryRequirements;
	vkGetImageMemoryRequirements(renderer->Core.Device, texture->Image, &memoryRequirements);

	VkMemoryAllocateInfo alloc{};
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = memoryRequirements.size;
	alloc.memoryTypeIndex = FindMemoryType(renderer->Core.PhysicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

	vkAllocateMemory(renderer->Core.Device, &alloc, nullptr, &texture->Memory);
	vkBindImageMemory(renderer->Core.Device, texture->Image, texture->Memory, 0);
	
	VkBufferImageCopy region{};
	region.bufferOffset = 0;
	region.bufferRowLength = 0;
	region.bufferImageHeight = 0;
	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.mipLevel = 0;
	region.imageSubresource.baseArrayLayer = 0;
	region.imageSubresource.layerCount = 1;
	region.imageOffset = { 0, 0, 0 };
	region.imageExtent = { texture->Width, texture->Height, 1 };

	VkCommandBuffer cmd = BeginSingleTimeCommands();

	TransitionImageLayout(
		cmd,
		texture->Image,
		VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

	vkCmdCopyBufferToImage(cmd, 
		renderer->Core.TextureArena.StagingBuffer,
		texture->Image, 
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		1, 
		&region);

	TransitionImageLayout(
		cmd,
		texture->Image,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

	EndSingleTimeCommands(cmd);

	VkImageViewCreateInfo viewInfo{};
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = texture->Image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = texture->Format;
	viewInfo.subresourceRange = 
	{
		VK_IMAGE_ASPECT_COLOR_BIT,
		0, 1,
		0, 1
	};
	VK_ASSERT(vkCreateImageView(renderer->Core.Device, &viewInfo, nullptr, &texture->View));

	VkDescriptorImageInfo descriptorInfo{};
	descriptorInfo.imageView = texture->View;
	descriptorInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	VkWriteDescriptorSet write{};
	write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.dstSet = renderer->Core.GlobalDescriptorSet;
	write.dstBinding = 0;
	write.dstArrayElement = renderer->Core.TextureArena.Allocated;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
	write.pImageInfo = &descriptorInfo;

	vkUpdateDescriptorSets(renderer->Core.Device, 1, &write, 0, nullptr);

	if (createImTextureRef)
	{
		texture->ImSize.x = texture->Width;
		texture->ImSize.y = texture->Height;
		texture->ImTextureRef._TexID = (ImTextureID)ImGui_ImplVulkan_AddTexture(renderer->Core.Samplers[0], texture->View, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

	texture->GpuArrayIndex = renderer->Core.TextureArena.Allocated++;
}

bool MeshArena_Alloc(u32 vertexCount, u32 indexCount, u64* gpuVertexOffset, u64* gpuIndexOffset)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	u64 gpuVertexSize = sizeof(GeometryVertex) * vertexCount;
	u64 gpuIndexSize = sizeof(VertexIndex) * indexCount;

	if (renderer->Core.GeometryArena.VertexBufferAllocated + gpuVertexSize > renderer->Core.GeometryArena.VertexBufferSize) return false;
	if (renderer->Core.GeometryArena.IndexBufferAllocated + gpuIndexSize > renderer->Core.GeometryArena.IndexBufferSize) return false;
	
	*gpuVertexOffset = renderer->Core.GeometryArena.VertexBufferAllocated;
	*gpuIndexOffset = renderer->Core.GeometryArena.IndexBufferAllocated;

	renderer->Core.GeometryArena.VertexBufferAllocated += gpuVertexSize;
	renderer->Core.GeometryArena.IndexBufferAllocated += gpuIndexSize;

	return true;
}

bool MeshArena_Upload(u64 gpuVertexOffset, u64 gpuIndexOffset, GeometryVertex* vertices, u64 vertexCount, VertexIndex* indices, u64 indexCount)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	u64 gpuVertexSize = sizeof(GeometryVertex) * vertexCount;
	u64 gpuIndexSize = sizeof(VertexIndex) * indexCount;

	memcpy(renderer->Core.GeometryArena.MappedStagingMemory, vertices, gpuVertexSize);
	memcpy((u8*)renderer->Core.GeometryArena.MappedStagingMemory + gpuVertexSize, indices, gpuIndexSize);

	VkCommandBuffer cmd = BeginSingleTimeCommands();

	VkBufferCopy vertexCopy{};
	vertexCopy.size = gpuVertexSize;
	vertexCopy.srcOffset = 0;
	vertexCopy.dstOffset = gpuVertexOffset;
	vkCmdCopyBuffer(cmd, renderer->Core.GeometryArena.StagingBuffer, renderer->Core.GeometryArena.VertexBuffer, 1, &vertexCopy);

	VkBufferCopy indexCopy{};
	indexCopy.size = gpuIndexSize;
	indexCopy.srcOffset = gpuVertexSize;
	indexCopy.dstOffset = gpuIndexOffset;
	vkCmdCopyBuffer(cmd, renderer->Core.GeometryArena.StagingBuffer, renderer->Core.GeometryArena.IndexBuffer, 1, &indexCopy);

	EndSingleTimeCommands(cmd);

	return true;
}

void Renderer_UploadMesh(Mesh* mesh, GeometryVertex* vertices, u64 vertexCount, VertexIndex* indices, u64 indexCount)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	mesh->GpuVertexSize = sizeof(GeometryVertex) * vertexCount;
	mesh->GpuIndexSize = sizeof(VertexIndex) * indexCount;

	Assert(MeshArena_Alloc(vertexCount, indexCount, &mesh->GpuVertexOffset, &mesh->GpuIndexOffset));
	Assert(MeshArena_Upload(mesh->GpuVertexOffset, mesh->GpuIndexOffset, vertices, vertexCount, indices, indexCount));

}

u32 FindMemoryType(VkPhysicalDevice physicalDevice, u32 memoryTypeBits, VkMemoryPropertyFlags propertyFlags)
{
	VkPhysicalDeviceMemoryProperties memoryProperties;
	vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memoryProperties);

	for (u32 i = 0; i < memoryProperties.memoryTypeCount; i++)
	{
		if ((memoryTypeBits & (1 << i)) &&
			(memoryProperties.memoryTypes[i].propertyFlags & propertyFlags) == propertyFlags)
		{
			return i;
		}
	}

	Assert(false && "No suitable memory type found");
	return 0;
}

VkCommandBuffer BeginSingleTimeCommands()
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	VkCommandBuffer cmd;
	VkCommandBufferAllocateInfo cmdAllocInfo{};
	cmdAllocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	cmdAllocInfo.commandBufferCount = 1;
	cmdAllocInfo.commandPool = renderer->Core.CommandPool;
	cmdAllocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	VK_ASSERT(vkAllocateCommandBuffers(renderer->Core.Device, &cmdAllocInfo, &cmd));

	VkCommandBufferBeginInfo beginInfo{};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

	VK_ASSERT(vkBeginCommandBuffer(cmd, &beginInfo));

	return cmd;
}

void EndSingleTimeCommands(VkCommandBuffer commandBuffer)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	vkEndCommandBuffer(commandBuffer);

	VkSubmitInfo submitInfo{};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &commandBuffer;

	vkQueueSubmit(renderer->Core.Queue, 1, &submitInfo, VK_NULL_HANDLE);
	vkQueueWaitIdle(renderer->Core.Queue);

	vkFreeCommandBuffers(renderer->Core.Device, renderer->Core.CommandPool, 1, &commandBuffer);
}

void TransitionImageLayout(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout, VkImageAspectFlags aspectMask)
{
	VkImageMemoryBarrier barrier{};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.oldLayout = oldLayout;
	barrier.newLayout = newLayout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange.aspectMask = aspectMask;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 1;

	VkPipelineStageFlags srcStage = 0;
	VkPipelineStageFlags dstStage = 0;

	if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
		newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

		srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL &&
		newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	{
		barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

		srcStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
		dstStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
			VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
		newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

		srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		dstStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
		newLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask =
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

		srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		dstStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR &&
		newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

		srcStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		dstStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
		newLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR)
	{
		barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		barrier.dstAccessMask = 0;

		srcStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		dstStage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
		newLayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;

		srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL &&
		newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
	{
		barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
		barrier.dstAccessMask =
			VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

		srcStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
		dstStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
		newLayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
	{
		barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;

		srcStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
		newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	{
		barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

		srcStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		dstStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
	}

	else if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
		newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

		srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		dstStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
	}

	else
	{
		Assert(false && "Unsupported layout transition");
	}

	vkCmdPipelineBarrier(
		cmd,
		srcStage,
		dstStage,
		0,
		0, nullptr,
		0, nullptr,
		1, &barrier
	);
}

void Debug_Line(glm::vec3 positionA, glm::vec3 positionB, glm::vec3 color)
{
	Debug_Line(positionA, positionB, glm::vec4(color, 1), glm::vec4(color,1), 0, false);
}

void Debug_Line(glm::vec3 positionA, glm::vec3 positionB, glm::vec3 color, bool fat)
{
	Debug_Line(positionA, positionB, glm::vec4(color, 1), glm::vec4(color,1), 0, fat);
}

void Debug_Line(glm::vec3 positionA, glm::vec3 positionB, glm::vec4 colorA, glm::vec4 colorB, u32 id, bool fat)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	if (renderer->Core.DebugLineBuffer.LineCountLeft + renderer->Core.DebugLineBuffer.LineCountRight >= MAX_DEBUG_LINES_PER_FRAME)
	{
		SDL_Log("Out of debug lines for the frame");
		return;
	}

	union
	{
		u32 u;
		f32 f;
	} u2f;
	u2f.u = id;

	u32 vertexIndex = fat
		? 2 * (MAX_DEBUG_LINES_PER_FRAME-1 - renderer->Core.DebugLineBuffer.LineCountRight++)
		: 2 * renderer->Core.DebugLineBuffer.LineCountLeft++;

	renderer->Core.DebugLineBuffer.VertexBuffer[vertexIndex	   ].Position = positionA;
	renderer->Core.DebugLineBuffer.VertexBuffer[vertexIndex	   ].Color = colorA;
	renderer->Core.DebugLineBuffer.VertexBuffer[vertexIndex	   ].UV.x = u2f.f;// id
	renderer->Core.DebugLineBuffer.VertexBuffer[vertexIndex	   ].UV.y = colorA.a;
	renderer->Core.DebugLineBuffer.VertexBuffer[vertexIndex + 1].Position = positionB;
	renderer->Core.DebugLineBuffer.VertexBuffer[vertexIndex + 1].Color = colorB;
	renderer->Core.DebugLineBuffer.VertexBuffer[vertexIndex + 1].UV.x = u2f.f;// id
	renderer->Core.DebugLineBuffer.VertexBuffer[vertexIndex + 1].UV.y = colorB.a;
}

void Debug_Arrow(glm::vec3 pointA, glm::vec3 pointB, glm::vec3 color, f32 arrowHeadWidth, f32 arrowHeadHeight, bool fat, bool bidirectional)
{
	glm::vec3 lineStart = pointA;
	glm::vec3 lineEnd = pointB;
	Debug_Line(lineStart, lineEnd, color, fat);
	
	glm::vec3 arrowHeadStartOffset = (lineEnd - lineStart) * (1.0f - arrowHeadHeight);

	glm::vec3 line = lineEnd - lineStart;
	f32 lineMagnitude = glm::length(line);
	f32 lineDotProduct = glm::dot(line, glm::vec3(0.0f, 1.0f, 0.0f));

	glm::vec3 orthogonalVector = glm::cross(line, (lineDotProduct >= 0.99f || lineDotProduct <= -0.99) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f));
	orthogonalVector = glm::normalize(orthogonalVector);

	f32 arrowHeadHalfWidth = lineMagnitude * arrowHeadWidth;

	glm::vec3 AToBLeftHalfArrowStart = lineStart + arrowHeadStartOffset + orthogonalVector * arrowHeadHalfWidth;
	glm::vec3 AToBRightHalfArrowStart = lineStart + arrowHeadStartOffset - orthogonalVector * arrowHeadHalfWidth;
	Debug_Line(AToBLeftHalfArrowStart, lineEnd, color, fat);
	Debug_Line(AToBRightHalfArrowStart, lineEnd, color, fat);

	if (bidirectional)
	{
		glm::vec3 BToALeftHalfArrowStart = lineEnd - arrowHeadStartOffset + orthogonalVector * arrowHeadHalfWidth;
		glm::vec3 BToARightHalfArrowStart = lineEnd - arrowHeadStartOffset - orthogonalVector * arrowHeadHalfWidth;
		Debug_Line(BToALeftHalfArrowStart, lineStart, color, fat);
		Debug_Line(BToARightHalfArrowStart, lineStart, color, fat);
	}
}

void Debug_Cube(glm::vec3 position, glm::quat rotation, glm::vec3 extends, glm::vec4 color)
{
	Assets* assets = (Assets*)g_GameMemory.Assets;

	Material* material = ALLOC(g_GameMemory.FrameArena, Material, 1);
	material->Colour = color;
	material->IsOpaque = true;
	material->Albedo = assets->Engine.Textures.White;
	material->NormalMap = assets->Engine.Textures.NeutralNormal;
	material->DetailMap = assets->Engine.Textures.White;
	material->ShaderType = ShaderType_GizmoLines;

	RenderPacket packet{};
	packet.Transform = glm::translate(glm::identity<glm::mat4>(), position) * glm::mat4_cast(rotation) * glm::scale(glm::identity<glm::mat4>(), extends);
	packet.Mesh = &Assets_Get(assets->Engine.Meshes.LineCube, AssetType_Mesh)->Mesh;
	packet.Material = material;

	Renderer_EnqueueDraw(&packet, 1, RenderListIndex_GizmoLines);
}

void Debug_Sphere(glm::vec3 position, glm::quat rotation, f32 radius, glm::vec4 color)
{
	Assets* assets = (Assets*)g_GameMemory.Assets;

	Material* material = ALLOC(g_GameMemory.FrameArena, Material, 1);
	material->Colour = color;
	material->IsOpaque = true;
	material->Albedo = assets->Engine.Textures.White;
	material->NormalMap = assets->Engine.Textures.NeutralNormal;
	material->DetailMap = assets->Engine.Textures.White;
	material->ShaderType = ShaderType_GizmoLines;

	RenderPacket packet{};
	packet.Transform = glm::translate(glm::identity<glm::mat4>(), position) * glm::mat4_cast(rotation) * glm::scale(glm::identity<glm::mat4>(), glm::vec3(radius));
	packet.Mesh = &Assets_Get(assets->Engine.Meshes.LineSphere, AssetType_Mesh)->Mesh;
	packet.Material = material;

	Renderer_EnqueueDraw(&packet, 1, RenderListIndex_GizmoLines);
}

void Debug_Mesh(GeometryVertex* vertices, u32 vertexCount, VertexIndex* indices, u32 indexCount)
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

	u32 indexCapacity = GIZMOS_MAX_MESH_INDICES - renderer->Core.GizmoMeshBuffer.IndexCount;
	if (indexCapacity < indexCount) SDL_Log("Warning: Ran out of debug mesh buffer capacity!");

	u32 indexCopyCount = Min(indexCapacity, indexCount);
	VertexIndex* indexBase = renderer->Core.GizmoMeshBuffer.IndexBuffer + renderer->Core.GizmoMeshBuffer.IndexCount;
	for (u32 i = 0; i < indexCopyCount; i++)
	{
		indexBase[i] = indices[i] + renderer->Core.GizmoMeshBuffer.VertexCount;
	}
	renderer->Core.GizmoMeshBuffer.IndexCount += indexCopyCount;

	// -------------

	u32 vertexCapacity = GIZMOS_MAX_MESH_VERTICES - renderer->Core.GizmoMeshBuffer.VertexCount;
	if (vertexCapacity < vertexCount) SDL_Log("Warning: Ran out of debug mesh buffer capacity!");

	u32 vertexCopyCount = Min(vertexCapacity, vertexCount);
	memcpy(renderer->Core.GizmoMeshBuffer.VertexBuffer + renderer->Core.GizmoMeshBuffer.VertexCount, vertices, sizeof(GeometryVertex) * vertexCopyCount);
	renderer->Core.GizmoMeshBuffer.VertexCount += vertexCopyCount;
}

static void PackPrefabRenderPacketsRecursive(EntityHandle prefabHandle, glm::mat4* parentWorldTRS, RenderPacket* buffer, u32* index)
{
	Entity* prefab = Prefab_Get(prefabHandle);
	if (prefab->Handle == PREFAB_NIL_HANDLE) return;

	glm::mat4 trs = *parentWorldTRS * Transform_ToTRSMatrix(&prefab->Transform);

	if (prefab->Graphics.Model != ASSET_NIL_HANDLE)
	{
		Model* model = &Assets_Get(prefab->Graphics.Model, AssetType_Model)->Model;

		for (i32 i = 0; i < model->MeshCount; i++)
		{
			RenderPacket packet = RenderPacket{};
			packet.Mesh = &Assets_Get(model->Meshes[i], AssetType_Mesh)->Mesh;
			packet.Material = &Assets_Get(prefab->Graphics.Materials[i], AssetType_Material)->Material;
			packet.Transform = trs;
			buffer[(*index)++] = packet;
		}
	}

	PackPrefabRenderPacketsRecursive(prefab->NextSibling, &trs, buffer, index);
	PackPrefabRenderPacketsRecursive(prefab->FirstChild, &trs, buffer, index);
}

u32 Renderer_PickBufferValue()
{
	Renderer* renderer = (Renderer*)g_GameMemory.Renderer;
	return *renderer->Core.IdPickBuffer.MappedBuffer;
}

RenderPacket* Renderer_PackPrefabRenderPackets(EntityHandle prefabHandle, glm::mat4* worldTRS, Arena* arena, u32* outCount)
{
	*outCount = 0;
	PrefabIterator prefabIterator = Prefab_Iterator(prefabHandle);
	do
	{
		if (prefabIterator.Current->Graphics.Model != ASSET_NIL_HANDLE)
		{
			*outCount += Assets_Get(prefabIterator.Current->Graphics.Model, AssetType_Model)->Model.MeshCount;
		}
	} 
	while (Prefab_IteratorNext(&prefabIterator));

	RenderPacket* packets = ALLOC(arena, RenderPacket, *outCount);

	u32 index = 0;
	PackPrefabRenderPacketsRecursive(prefabHandle, worldTRS, packets, &index);

	return packets;
}

Ray Camera_MousePixelPositionToWorldRay(Camera* camera, glm::vec2 mouse)
{
	glm::vec2 viewportSize = camera->Viewport.Max - camera->Viewport.Min;
	f32 x = (2.0f * mouse.x) / viewportSize.x - 1.0f;
	f32 y = (2.0f * mouse.y) / viewportSize.y - 1.0f;

	glm::vec4 rayClip = glm::vec4(x, y, 1.0f, 1.0f);

	glm::mat4 projection{};
	if (camera->Type == CameraType_Perspectice)
	{
		projection = glm::perspectiveFovRH_ZO(
			glm::radians(camera->Perspective.FovDegrees),
			viewportSize.x, viewportSize.y,
			0.1f, 1000.0f);
	}
	else if (camera->Type == CameraType_Orthographic)
	{
		f32 aspectRation = viewportSize.x / viewportSize.y;
		projection = glm::orthoRH_ZO(
			-camera->Orthographic.Size * aspectRation,
			camera->Orthographic.Size * aspectRation,
			-camera->Orthographic.Size,
			camera->Orthographic.Size,
			0.1f, 200.0f);
	}
	else
	{
		Assert(false && "Unreachable!");
	}

	projection[1][1] *= -1;

	glm::mat4 view =
		glm::mat4_cast(glm::conjugate(camera->Orientation)) *
		glm::translate(glm::mat4(1.0f), -camera->Position);

	glm::mat4 inverseViewProjection =
		glm::inverse(projection * view);

	if (camera->Type == CameraType_Perspectice)
	{
		glm::vec4 worldFar = inverseViewProjection * glm::vec4(x, y, 1.0f, 1.0f);

		worldFar /= worldFar.w;

		Ray ray;
		ray.Origin = camera->Position;
		ray.Direction = glm::normalize(glm::vec3(worldFar) - ray.Origin);

		return ray;
	}
	else
	{
		glm::vec4 worldNear = inverseViewProjection * glm::vec4(x, y, 0.0f, 1.0f);
		worldNear /= worldNear.w;

		glm::vec3 forward = glm::normalize(glm::vec3(glm::mat4_cast(camera->Orientation) * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));

		Ray ray;
		ray.Origin = glm::vec3(worldNear);
		ray.Direction = forward;

		return ray;
	}
}