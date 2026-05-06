#include "Rendering.h"

struct Swapchain
{
	VkSwapchainKHR VkSwapchain;
	
	u32 ImageCount;
	VkImage Images[FRAMES_IN_FLIGHT];
	VkImageView ImageViews[FRAMES_IN_FLIGHT];
	VkFormat ColorFormat;

	VkImage DepthBufferImage;
	VkImageView DepthBufferView;
	VkDeviceMemory DepthBufferMemory;
	VkFormat DepthFormat;
	
	VkImage IdPickImage;
	VkImageView IdPickView;
	VkDeviceMemory IdPickMemory;
	VkFormat IdPickFormat;

	VkExtent2D Extents;

	VkCommandBuffer CommandBuffers[FRAMES_IN_FLIGHT];

	VkFence FrameFences[FRAMES_IN_FLIGHT];
	VkSemaphore ImageAvailableSemaphores[FRAMES_IN_FLIGHT];
	VkSemaphore RenderFinishedSemaphores[FRAMES_IN_FLIGHT];
};

struct GeometryArena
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
};

struct TextureArena
{
	u32 Slots;
	u32 Allocated;

	u64 StagingBufferSize;
	void* MappedStagingMemory;
	VkDeviceMemory StagingMemory;
	VkBuffer StagingBuffer;
};

struct UniformData
{
	glm::mat4 ViewMatrix;
	glm::mat4 ProjectionMatrix;
	glm::mat4 ViewProjectionMatrix;
	glm::vec3 CameraWorldPosition;
	f32 TimeSeconds;
};

struct UniformBuffer
{
	VkDeviceMemory Memory;
	VkBuffer Buffer;
	void* MappedMemory;
	VkDeviceAddress Offsets[FRAMES_IN_FLIGHT];
};

struct IndirectBuffer
{
	VkDeviceMemory Memory;
	VkBuffer Buffer;
	u32 PartitionCount;
	u64 PartitionSize;
	VkDrawIndexedIndirectCommand* MappedMemory;
	VkDeviceAddress Offsets[FRAMES_IN_FLIGHT];
};

struct DrawData
{
	alignas(16) glm::mat4 ModelMat;
	glm::vec4 Colour;
	u32 AlbedoTexIndex;
	u32 EntityHandle;
	u32 __padding[2];
};

struct DrawBuffer
{
	u32 PartitionCount;
	u64 PartitionSize;
	void* MappedBuffer;
	VkDeviceMemory Memory;
	VkBuffer Buffer;
};

struct DebugLineBuffer
{
	u32 LineCount;
	DebugLineVertex* CpuSideBuffer;

	void* MappedBuffer;
	VkBuffer VertexBuffer;
	VkDeviceMemory Memory;
	u32 PartitionCount;
	u64 PartitionSize;
	VkDeviceAddress Offsets[FRAMES_IN_FLIGHT];
};

// NOTE(nashik): Render lists are two-way (or double sided, I don't know what the right term is) buffers.
//				 It is expected that there won't be very many "after" draws, as these are for special cases ex. gizmo.

struct RenderList
{
	RenderPacket* Packets;
	u32 LeftCount;
	u32 RightCount;
	u32 Capacity;
};

RenderList _opaqueRenderList;
RenderList _transparentRenderList;

extern GameMemory _gameMemory;

SDL_Window* _window;

VkDebugUtilsMessengerEXT _debugMessenger;
VkInstance _vkInstance;
VkPhysicalDevice _physicalDevice;
VkDevice _device;
i32 _queueFamilyIndex;
VkQueue _queue;
VkSurfaceKHR _surface;
VkCommandPool _commandPool;

VkSampler _samplers[2]; // 0=linear_repeat; 1=nearest_repeat

VkDescriptorPool _persistentDescriptorPool;
VkDescriptorSetLayout _globalDescriptorSetLayout;
VkDescriptorSet _globalDescriptorSet;

VkDescriptorSetLayout _geometryDescriptorSetLayout;
VkDescriptorSet _geometryDescriptorSet;
VkPipelineLayout _geometryPipelineLayout;
VkPipeline _opaquePipeline;
VkPipeline _transparentPipeline;
VkPipeline _afterTransparentPipeline;
VkPipeline _debugLinePipeline;

Swapchain _swapchain;

GeometryArena _geometryArena;
TextureArena _textureArena;
UniformBuffer _uniformBuffer;
IndirectBuffer _indirectBuffer;
DrawBuffer _drawBuffer;
IdPickBuffer _idPickBuffer;
DebugLineBuffer _debugLineBuffer;

u64 _currentFrame = 0;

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

void DestroySwapchain(Swapchain* swapchain);
void RecreateSwapchain(Swapchain* swapchain);
u32 FindMemoryType(VkPhysicalDevice physicalDevice, u32 memoryTypeBits, VkMemoryPropertyFlags propertyFlags);
VkCommandBuffer BeginSingleTimeCommands();
void EndSingleTimeCommands(VkCommandBuffer commandBuffer);
void TransitionImageLayout(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout, VkImageAspectFlags aspectMask = VK_IMAGE_ASPECT_COLOR_BIT);
void PackSubDrawCall(VkDrawIndexedIndirectCommand* commands, DrawData* drawData, RenderPacket* packet, u32 index);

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

void Renderer_Init(SDL_Window* window)
{
	_window = window;

	_opaqueRenderList = RenderList{};
	_opaqueRenderList.Capacity = MAX_DRAWS_OPAQUE;
	_opaqueRenderList.Packets = (RenderPacket*)Memory::Arena_Alloc(_gameMemory.PermanentArena, sizeof(RenderPacket) * _opaqueRenderList.Capacity);
	_transparentRenderList = RenderList{};
	_transparentRenderList.Capacity = MAX_DRAWS_TRANSPARENT;
	_transparentRenderList.Packets = (RenderPacket*)Memory::Arena_Alloc(_gameMemory.PermanentArena, sizeof(RenderPacket) * _transparentRenderList.Capacity);

#pragma region Vulkan Init (Instance/Device/Queue/Surface/CommandPool)
	{
		VkApplicationInfo applicationInfo{};
		applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		applicationInfo.pApplicationName = "Krisa";
		applicationInfo.apiVersion = VK_MAKE_API_VERSION(0, 1, 3, 0);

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
		
		u32 sdlExtensionCount = 0;
		const char* const* sdlExtensions = SDL_Vulkan_GetInstanceExtensions(&sdlExtensionCount);
		u32 declaredExtensionCount = sizeof(_instanceExtensions) / sizeof(char*);
		u32 totalExtensionCount = sdlExtensionCount + declaredExtensionCount;
		const char** requiredExtensions = (const char**)Memory::Arena_Alloc(_gameMemory.FrameArena, sizeof(char*) * totalExtensionCount);
		memcpy(requiredExtensions, _instanceExtensions, sizeof(char*) * declaredExtensionCount);
		memcpy(requiredExtensions + declaredExtensionCount, sdlExtensions, sizeof(char*) * sdlExtensionCount);
		
		VkInstanceCreateInfo instanceInfo{};
		instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		instanceInfo.pNext = &debugInfo;
		instanceInfo.pApplicationInfo = &applicationInfo;
		instanceInfo.enabledExtensionCount = totalExtensionCount;
		instanceInfo.ppEnabledExtensionNames = requiredExtensions;
		instanceInfo.enabledLayerCount = sizeof(_validationLayers) / sizeof(char*);
		instanceInfo.ppEnabledLayerNames = _validationLayers;
		VK_ASSERT(vkCreateInstance(&instanceInfo, nullptr, &_vkInstance));

		auto vkCreateDebugUtilsMessengerEXT = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(_vkInstance, "vkCreateDebugUtilsMessengerEXT");
		VK_ASSERT(vkCreateDebugUtilsMessengerEXT(_vkInstance, &debugInfo, nullptr, &_debugMessenger));

		funcVkSetDebugUtilsObjectNameEXT = (PFN_vkSetDebugUtilsObjectNameEXT) vkGetInstanceProcAddr(_vkInstance, "vkSetDebugUtilsObjectNameEXT");
		
		u32 physicalDeviceCount = 0;
		VK_ASSERT(vkEnumeratePhysicalDevices(_vkInstance, &physicalDeviceCount, nullptr));
		VkPhysicalDevice* physicalDevices = (VkPhysicalDevice*)Memory::Arena_Alloc(_gameMemory.FrameArena, sizeof(VkPhysicalDevice) * physicalDeviceCount);
		VK_ASSERT(vkEnumeratePhysicalDevices(_vkInstance, &physicalDeviceCount, physicalDevices));
		_physicalDevice = physicalDevices[0]; //TODO properly select device

		u32 queueFamilyPropertyCount = 0;
		vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &queueFamilyPropertyCount, nullptr);
		Assert(queueFamilyPropertyCount > 0);
		VkQueueFamilyProperties* queueFamilyProperties = (VkQueueFamilyProperties*)Memory::Arena_Alloc(_gameMemory.FrameArena, sizeof(VkQueueFamilyProperties) * queueFamilyPropertyCount);
		vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &queueFamilyPropertyCount, queueFamilyProperties);

		VkQueueFlags requiredQueueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT;
		_queueFamilyIndex = -1;
		for (u32 i = 0; i < queueFamilyPropertyCount; i++)
		{
			if ((queueFamilyProperties[i].queueFlags & requiredQueueFlags) == requiredQueueFlags)
			{
				_queueFamilyIndex = i;
				break;
			}
		}
		Assert(_queueFamilyIndex >= 0);

		f32 queuePriority = 1.0f;
		VkDeviceQueueCreateInfo queueInfo{};
		queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queueInfo.queueFamilyIndex = _queueFamilyIndex;
		queueInfo.queueCount = 1;
		queueInfo.pQueuePriorities = &queuePriority;

		VkPhysicalDeviceDescriptorIndexingFeatures indexingFeatures{};
		indexingFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
		indexingFeatures.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
		indexingFeatures.descriptorBindingStorageBufferUpdateAfterBind = VK_TRUE;
		indexingFeatures.descriptorBindingUniformBufferUpdateAfterBind = VK_TRUE;
		indexingFeatures.descriptorBindingPartiallyBound = VK_TRUE;
		indexingFeatures.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
		indexingFeatures.runtimeDescriptorArray = VK_TRUE;

		VkPhysicalDeviceVulkan13Features v13features{};
		v13features.pNext = &indexingFeatures;
		v13features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
		v13features.dynamicRendering = VK_TRUE;

		VkPhysicalDeviceDynamicRenderingUnusedAttachmentsFeaturesEXT unusedAttachmentFeatures{};
		unusedAttachmentFeatures.pNext = &v13features;
		unusedAttachmentFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_FEATURES_EXT;
		unusedAttachmentFeatures.dynamicRenderingUnusedAttachments = VK_TRUE;

		VkPhysicalDeviceFeatures2 enabledFeatures{};
		enabledFeatures.pNext = &unusedAttachmentFeatures;
		enabledFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
		enabledFeatures.features.samplerAnisotropy = VK_TRUE;
		enabledFeatures.features.multiDrawIndirect = VK_TRUE;
		enabledFeatures.features.independentBlend = VK_TRUE;

		VkDeviceCreateInfo deviceInfo{};
		deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
		deviceInfo.pNext = &enabledFeatures;
		deviceInfo.enabledExtensionCount = (sizeof(_deviceExtensions)/sizeof(char*));
		deviceInfo.ppEnabledExtensionNames = _deviceExtensions;
		deviceInfo.enabledLayerCount = sizeof(_validationLayers) / sizeof(char*);
		deviceInfo.ppEnabledLayerNames = _validationLayers;
		deviceInfo.queueCreateInfoCount = 1;
		deviceInfo.pEnabledFeatures = nullptr;
		deviceInfo.pQueueCreateInfos = &queueInfo;
		VK_ASSERT(vkCreateDevice(_physicalDevice, &deviceInfo, nullptr, &_device));

		vkGetDeviceQueue(_device, _queueFamilyIndex, 0, &_queue);

		bool surfaceCreateSuccess = SDL_Vulkan_CreateSurface(_window, _vkInstance, nullptr, &_surface);
		Assert(surfaceCreateSuccess);

		VkCommandPoolCreateInfo commandPoolInfo{};
		commandPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		commandPoolInfo.queueFamilyIndex = _queueFamilyIndex;
		commandPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		VK_ASSERT(vkCreateCommandPool(_device, &commandPoolInfo, nullptr, &_commandPool));
	}
#pragma endregion

	RecreateSwapchain(&_swapchain);

#pragma region DescriptorSets/PipelineLayouts
	{
		VkDescriptorPoolSize texPoolSize{};
		texPoolSize.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
		texPoolSize.descriptorCount = MAX_TEXTURE_COUNT;

		VkDescriptorPoolSize samplerPoolSize{};
		samplerPoolSize.type = VK_DESCRIPTOR_TYPE_SAMPLER;
		samplerPoolSize.descriptorCount = sizeof(_samplers)/sizeof(VkSampler);

		VkDescriptorPoolSize uboPoolSize{};
		uboPoolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
		uboPoolSize.descriptorCount = 1;

		VkDescriptorPoolSize ssboPoolSize{};
		ssboPoolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
		ssboPoolSize.descriptorCount = 1;

		VkDescriptorPoolSize sizes[]
		{
			texPoolSize,
			samplerPoolSize,
			uboPoolSize,
			ssboPoolSize
		};
		
		VkDescriptorPoolCreateInfo poolInfo{};
		poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
		poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
		poolInfo.maxSets = 2;
		poolInfo.poolSizeCount = sizeof(sizes) / sizeof(VkDescriptorPoolSize);
		poolInfo.pPoolSizes = sizes;
		VK_ASSERT(vkCreateDescriptorPool(_device, &poolInfo, nullptr, &_persistentDescriptorPool));

		{	//Global Descriptor Set

			VkDescriptorSetLayoutBinding textureArrayBinding{};
			textureArrayBinding.binding = 0;
			textureArrayBinding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
			textureArrayBinding.descriptorCount = MAX_TEXTURE_COUNT;
			textureArrayBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

			VkDescriptorSetLayoutBinding samplerArrayBinding{};
			samplerArrayBinding.binding = 1;
			samplerArrayBinding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
			samplerArrayBinding.descriptorCount = sizeof(_samplers) / sizeof(VkSampler);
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
			VK_ASSERT(vkCreateDescriptorSetLayout(_device, &layoutInfo, nullptr, &_globalDescriptorSetLayout));
		}

		{	//Geometry Descriptr Set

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

			VkDescriptorSetLayoutBinding bindings[]
			{
				drawDataBinding,
				uboBinding,
			};

			VkDescriptorSetLayoutCreateInfo layoutInfo{};
			layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
			layoutInfo.bindingCount = sizeof(bindings) / sizeof(VkDescriptorSetLayoutBinding);
			layoutInfo.pBindings = bindings;
			VK_ASSERT(vkCreateDescriptorSetLayout(_device, &layoutInfo, nullptr, &_geometryDescriptorSetLayout));
		}

		VkDescriptorSetLayout layouts[]
		{
			_globalDescriptorSetLayout,
			_geometryDescriptorSetLayout
		};
		u32 layoutCount = sizeof(layouts) / sizeof(VkDescriptorSet);

		VkDescriptorSet* allocatedSets = (VkDescriptorSet*)Memory::Arena_Alloc(_gameMemory.FrameArena, layoutCount);

		VkDescriptorSetAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocInfo.descriptorSetCount = layoutCount;
		allocInfo.pSetLayouts = layouts;
		allocInfo.descriptorPool = _persistentDescriptorPool;
		VK_ASSERT(vkAllocateDescriptorSets(_device, &allocInfo, allocatedSets));

		_globalDescriptorSet = allocatedSets[0];
		_geometryDescriptorSet = allocatedSets[1];

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = layoutCount;
		pipelineLayoutInfo.pSetLayouts = layouts;
		VK_ASSERT(vkCreatePipelineLayout(_device, &pipelineLayoutInfo, nullptr, &_geometryPipelineLayout));
	}
#pragma endregion

#pragma region Pipelines
	{
		//Pipeline Common
		VkViewport viewport{};
		viewport.x = 0.0f;
		viewport.y = 0.0f;
		viewport.width = (f32)_swapchain.Extents.width;
		viewport.height = (f32)_swapchain.Extents.height;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;

		VkRect2D scissor{};
		scissor.offset = VkOffset2D{ 0, 0 };
		scissor.extent = _swapchain.Extents;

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
		};

		VkPipelineDynamicStateCreateInfo dynamicStateInfo{};
		dynamicStateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		dynamicStateInfo.dynamicStateCount = sizeof(dynamicState) / sizeof(VkDynamicState);
		dynamicStateInfo.pDynamicStates = dynamicState;

#pragma region Opaque + Transparent Pipelines
		{
			//Shaders
			Shader* shader = LoadShader(
				UniIO::Path_Format(Str_FromCStr("Assets/shader.vert.spirv"), _gameMemory.FrameArena),
				UniIO::Path_Format(Str_FromCStr("Assets/shader.frag.spirv"), _gameMemory.FrameArena),
				_gameMemory.FrameArena);

			VkShaderModule vertexShaderModule;
			VkShaderModuleCreateInfo vertexModuleInfo{};
			vertexModuleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
			vertexModuleInfo.codeSize = shader->VertexSize;
			vertexModuleInfo.pCode = (u32*)shader->VertexBytes;
			vkCreateShaderModule(_device, &vertexModuleInfo, nullptr, &vertexShaderModule);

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
			vkCreateShaderModule(_device, &fragmentModuleInfo, nullptr, &fragmentShaderModule);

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

			VkVertexInputAttributeDescription uvVertexAttribute{};
			uvVertexAttribute.binding = 0;
			uvVertexAttribute.location = 2;
			uvVertexAttribute.format = VK_FORMAT_R32G32_SFLOAT;
			uvVertexAttribute.offset = offsetof(GeometryVertex, UV);

			VkVertexInputAttributeDescription vertexAttributes[]
			{
				positionVertexAttribute,
				normalVertexAttribute,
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
				_swapchain.ColorFormat,
				_swapchain.IdPickFormat
			};

			VkPipelineRenderingCreateInfo renderingInfo{};
			renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
			renderingInfo.colorAttachmentCount = sizeof(colorAttachmentFormats) / sizeof(VkFormat);
			renderingInfo.pColorAttachmentFormats = colorAttachmentFormats;
			renderingInfo.depthAttachmentFormat = _swapchain.DepthFormat;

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
			pipelineInfo.layout = _geometryPipelineLayout;

			VK_ASSERT(vkCreateGraphicsPipelines(_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &_opaquePipeline));

			colorBlendAttachment.blendEnable = VK_TRUE;
			blendAttachments[0] = colorBlendAttachment;
			depthStencilInfo.depthWriteEnable = VK_FALSE;

			VK_ASSERT(vkCreateGraphicsPipelines(_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &_transparentPipeline));

			depthStencilInfo.depthWriteEnable = VK_TRUE;
			depthStencilInfo.depthTestEnable = VK_TRUE;

			VK_ASSERT(vkCreateGraphicsPipelines(_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &_afterTransparentPipeline));

			vkDestroyShaderModule(_device, vertexShaderModule, nullptr);
			vkDestroyShaderModule(_device, fragmentShaderModule, nullptr);
		}
#pragma endregion

#pragma region Debug Lines Pipeline
		{
			//Shaders
			Shader* shader = LoadShader(
				UniIO::Path_Format(Str_FromCStr("Assets/debugLine.vert.spirv"), _gameMemory.FrameArena),
				UniIO::Path_Format(Str_FromCStr("Assets/debugLine.frag.spirv"), _gameMemory.FrameArena),
				_gameMemory.FrameArena);

			VkShaderModule vertexShaderModule;
			VkShaderModuleCreateInfo vertexModuleInfo{};
			vertexModuleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
			vertexModuleInfo.codeSize = shader->VertexSize;
			vertexModuleInfo.pCode = (u32*)shader->VertexBytes;
			vkCreateShaderModule(_device, &vertexModuleInfo, nullptr, &vertexShaderModule);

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
			vkCreateShaderModule(_device, &fragmentModuleInfo, nullptr, &fragmentShaderModule);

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
			binding.stride = sizeof(DebugLineVertex);

			VkVertexInputAttributeDescription positionVertexAttribute{};
			positionVertexAttribute.binding = 0;
			positionVertexAttribute.location = 0;
			positionVertexAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
			positionVertexAttribute.offset = offsetof(DebugLineVertex, Position);

			VkVertexInputAttributeDescription colorVertexAttribute{};
			colorVertexAttribute.binding = 0;
			colorVertexAttribute.location = 1;
			colorVertexAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
			colorVertexAttribute.offset = offsetof(DebugLineVertex, Color);


			VkVertexInputAttributeDescription vertexAttributes[]
			{
				positionVertexAttribute,
				colorVertexAttribute,
			};

			VkPipelineVertexInputStateCreateInfo vertexInfo{};
			vertexInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
			vertexInfo.vertexBindingDescriptionCount = 1;
			vertexInfo.pVertexBindingDescriptions = &binding;
			vertexInfo.vertexAttributeDescriptionCount = sizeof(vertexAttributes) / sizeof(VkVertexInputAttributeDescription);
			vertexInfo.pVertexAttributeDescriptions = vertexAttributes;

			VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
			inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
			inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;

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

			VkPipelineDepthStencilStateCreateInfo depthStencilInfo{};
			depthStencilInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
			depthStencilInfo.depthTestEnable = VK_FALSE;
			depthStencilInfo.depthWriteEnable = VK_TRUE;
			depthStencilInfo.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
			depthStencilInfo.depthBoundsTestEnable = VK_FALSE;
			depthStencilInfo.minDepthBounds = 0.0f;
			depthStencilInfo.maxDepthBounds = 1.0f;
			depthStencilInfo.stencilTestEnable = VK_FALSE;
			depthStencilInfo.front = {};
			depthStencilInfo.back = {};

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

			VkPipelineColorBlendAttachmentState blendAttachments[]
			{
				colorBlendAttachment,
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
				_swapchain.ColorFormat
			};

			VkPipelineRenderingCreateInfo renderingInfo{};
			renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
			renderingInfo.colorAttachmentCount = sizeof(colorAttachmentFormats) / sizeof(VkFormat);
			renderingInfo.pColorAttachmentFormats = colorAttachmentFormats;
			renderingInfo.depthAttachmentFormat = _swapchain.DepthFormat;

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
			pipelineInfo.layout = _geometryPipelineLayout;

			VK_ASSERT(vkCreateGraphicsPipelines(_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &_debugLinePipeline));

			vkDestroyShaderModule(_device, vertexShaderModule, nullptr);
			vkDestroyShaderModule(_device, fragmentShaderModule, nullptr);
		}
#pragma endregion

	}
#pragma endregion

#pragma region GPU Arenas/Buffers/Samplers
	{
		//Global Texture Arena
		{	
			_textureArena.Slots = MAX_TEXTURE_COUNT;
			_textureArena.Allocated = 0;
			_textureArena.StagingBufferSize = MAX_TEXTURE_SIZE;

			//Staging Buffer
			VkBufferCreateInfo stagingBufferInfo{};
			stagingBufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			stagingBufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			stagingBufferInfo.size = _textureArena.StagingBufferSize;
			stagingBufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
			VK_ASSERT(vkCreateBuffer(_device, &stagingBufferInfo, nullptr, &_textureArena.StagingBuffer));
			VK_DEBUG_NAME(_textureArena.StagingBuffer, "TextureArenaStaging");

			VkMemoryRequirements stagingMemoryRequirements{};
			vkGetBufferMemoryRequirements(_device, _textureArena.StagingBuffer, &stagingMemoryRequirements);

			VkMemoryPropertyFlags stagingMemoryFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

			VkMemoryAllocateInfo stagingAllocInfo{};
			stagingAllocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			stagingAllocInfo.allocationSize = stagingMemoryRequirements.size;
			stagingAllocInfo.memoryTypeIndex = FindMemoryType(_physicalDevice, stagingMemoryRequirements.memoryTypeBits, stagingMemoryFlags);;
			VK_ASSERT(vkAllocateMemory(_device, &stagingAllocInfo, nullptr, &_textureArena.StagingMemory));
			VK_ASSERT(vkBindBufferMemory(_device, _textureArena.StagingBuffer, _textureArena.StagingMemory, 0));
			VK_ASSERT(vkMapMemory(_device, _textureArena.StagingMemory, 0, VK_WHOLE_SIZE, 0, &_textureArena.MappedStagingMemory));
		}

		//Samplers
		{	
			VkSamplerCreateInfo linearRepeat{};
			linearRepeat.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
			linearRepeat.magFilter = VK_FILTER_LINEAR;
			linearRepeat.minFilter = VK_FILTER_LINEAR;
			linearRepeat.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;

			linearRepeat.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
			linearRepeat.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
			linearRepeat.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;

			linearRepeat.mipLodBias = 0.0f;
			linearRepeat.minLod = 0.0f;
			linearRepeat.maxLod = VK_LOD_CLAMP_NONE;

			linearRepeat.anisotropyEnable = VK_TRUE;
			linearRepeat.maxAnisotropy = 8.0f;

			linearRepeat.compareEnable = VK_FALSE;
			linearRepeat.compareOp = VK_COMPARE_OP_ALWAYS;

			linearRepeat.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
			linearRepeat.unnormalizedCoordinates = VK_FALSE;
			VK_ASSERT(vkCreateSampler(_device, &linearRepeat, nullptr, &_samplers[0]));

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
			VK_ASSERT(vkCreateSampler(_device, &nearestRepeat, nullptr, &_samplers[1]));

			VkDescriptorImageInfo samplers[sizeof(_samplers)/sizeof(VkSampler)]{};
			for (u32 i = 0; i < sizeof(_samplers) / sizeof(VkSampler); i++)
			{
				samplers[i].sampler = _samplers[i];
			}

			VkWriteDescriptorSet write{};
			write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			write.dstSet = _globalDescriptorSet;
			write.dstBinding = 1;
			write.dstArrayElement = 0;
			write.descriptorCount = sizeof(_samplers) / sizeof(VkSampler);
			write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
			write.pImageInfo = samplers;
			vkUpdateDescriptorSets(_device, 1, &write, 0, nullptr);
		}

		//Uniform Buffer
		{	
			VkPhysicalDeviceProperties props{};
			vkGetPhysicalDeviceProperties(_physicalDevice, &props);

			VkDeviceSize alignment = props.limits.minUniformBufferOffsetAlignment;
			VkDeviceSize stride = (sizeof(UniformData) + alignment - 1) & ~(alignment - 1);

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = stride * FRAMES_IN_FLIGHT;
			bufferInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(_device, &bufferInfo, nullptr, &_uniformBuffer.Buffer));
			VK_DEBUG_NAME(_uniformBuffer.Buffer, "UniformBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(_device, _uniformBuffer.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = stride * FRAMES_IN_FLIGHT;
			allocInfo.memoryTypeIndex = FindMemoryType(
				_physicalDevice,
				memoryRequirements.memoryTypeBits,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
				VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

			VK_ASSERT(vkAllocateMemory(_device, &allocInfo, nullptr, &_uniformBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(_device, _uniformBuffer.Buffer, _uniformBuffer.Memory, 0));

			for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
			{
				_uniformBuffer.Offsets[i] = i * stride;
			}

			VK_ASSERT(vkMapMemory(_device, _uniformBuffer.Memory, 0, VK_WHOLE_SIZE, 0, &_uniformBuffer.MappedMemory));

			VkDescriptorBufferInfo uniformBufferInfo{};
			uniformBufferInfo.buffer = _uniformBuffer.Buffer;
			uniformBufferInfo.offset = 0;
			uniformBufferInfo.range = stride;

			VkWriteDescriptorSet uniformWrite{};
			uniformWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			uniformWrite.dstSet = _geometryDescriptorSet;
			uniformWrite.dstBinding = 0;
			uniformWrite.descriptorCount = 1;
			uniformWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
			uniformWrite.pBufferInfo = &uniformBufferInfo;

			vkUpdateDescriptorSets(_device, 1, &uniformWrite, 0, nullptr);
		}

		//Geometry Arena
		{	
			_geometryArena.VertexBufferSize = MAX_MESH_COUNT * MAX_MESH_VERTICES * sizeof(GeometryVertex);
			_geometryArena.VertexBufferAllocated = 0;
			_geometryArena.IndexBufferSize = MAX_MESH_COUNT * MAX_MESH_VERTICES * sizeof(VertexIndex);
			_geometryArena.IndexBufferAllocated = 0;
			_geometryArena.StagingBufferSize = (MAX_MESH_VERTICES * sizeof(GeometryVertex)) + (MAX_MESH_VERTICES * sizeof(VertexIndex));

			{	//Vertex Buffer

				VkBufferCreateInfo bufferInfo{};
				bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
				bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
				bufferInfo.size = _geometryArena.VertexBufferSize;
				bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
				VK_ASSERT(vkCreateBuffer(_device, &bufferInfo, nullptr, &_geometryArena.VertexBuffer));
				VK_DEBUG_NAME(_geometryArena.VertexBuffer, "GeometryVertexBuffer");

				VkMemoryRequirements memoryRequirements{};
				vkGetBufferMemoryRequirements(_device, _geometryArena.VertexBuffer, &memoryRequirements);

				VkMemoryPropertyFlags stagingMemoryFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

				VkMemoryAllocateInfo allocInfo{};
				allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
				allocInfo.allocationSize = memoryRequirements.size;
				allocInfo.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, stagingMemoryFlags);
				VK_ASSERT(vkAllocateMemory(_device, &allocInfo, nullptr, &_geometryArena.VertexMemory));
				VK_ASSERT(vkBindBufferMemory(_device, _geometryArena.VertexBuffer, _geometryArena.VertexMemory, 0));
			}

			{	//Index Buffer

				VkBufferCreateInfo bufferInfo{};
				bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
				bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
				bufferInfo.size = _geometryArena.IndexBufferSize;
				bufferInfo.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
				VK_ASSERT(vkCreateBuffer(_device, &bufferInfo, nullptr, &_geometryArena.IndexBuffer));
				VK_DEBUG_NAME(_geometryArena.IndexBuffer, "GeometryIndexBuffer");

				VkMemoryRequirements memoryRequirements{};
				vkGetBufferMemoryRequirements(_device, _geometryArena.IndexBuffer, &memoryRequirements);

				VkMemoryPropertyFlags stagingMemoryFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

				VkMemoryAllocateInfo allocInfo{};
				allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
				allocInfo.allocationSize = memoryRequirements.size;
				allocInfo.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, stagingMemoryFlags);
				VK_ASSERT(vkAllocateMemory(_device, &allocInfo, nullptr, &_geometryArena.IndexMemory));
				VK_ASSERT(vkBindBufferMemory(_device, _geometryArena.IndexBuffer, _geometryArena.IndexMemory, 0));
			}

			{	//Staging Buffer

				VkBufferCreateInfo bufferInfo{};
				bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
				bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
				bufferInfo.size = _geometryArena.StagingBufferSize;
				bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
				VK_ASSERT(vkCreateBuffer(_device, &bufferInfo, nullptr, &_geometryArena.StagingBuffer));
				VK_DEBUG_NAME(_geometryArena.StagingBuffer, "GeometryStagingBuffer");

				VkMemoryRequirements memoryRequirements{};
				vkGetBufferMemoryRequirements(_device, _geometryArena.StagingBuffer, &memoryRequirements);

				VkMemoryPropertyFlags stagingMemoryFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

				VkMemoryAllocateInfo allocInfo{};
				allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
				allocInfo.allocationSize = memoryRequirements.size;
				allocInfo.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, stagingMemoryFlags);
				VK_ASSERT(vkAllocateMemory(_device, &allocInfo, nullptr, &_geometryArena.StagingMemory));
				VK_ASSERT(vkBindBufferMemory(_device, _geometryArena.StagingBuffer, _geometryArena.StagingMemory, 0));
				VK_ASSERT(vkMapMemory(_device, _geometryArena.StagingMemory, 0, VK_WHOLE_SIZE, 0, &_geometryArena.MappedStagingMemory));
			}
		}

		//Draw Data Buffer
		{	
			_drawBuffer.PartitionCount = FRAMES_IN_FLIGHT;
			_drawBuffer.PartitionSize = MAX_DRAWS_TOTAL * sizeof(DrawData);

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = _drawBuffer.PartitionSize * _drawBuffer.PartitionCount;
			bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(_device, &bufferInfo, nullptr, &_drawBuffer.Buffer));
			VK_DEBUG_NAME(_drawBuffer.Buffer, "DrawDataBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(_device, _drawBuffer.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_ASSERT(vkAllocateMemory(_device, &allocInfo, nullptr, &_drawBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(_device, _drawBuffer.Buffer, _drawBuffer.Memory, 0));
			VK_ASSERT(vkMapMemory(_device, _drawBuffer.Memory, 0, VK_WHOLE_SIZE, 0, &_drawBuffer.MappedBuffer));

			VkDescriptorBufferInfo drawDataBufferInfo{};
			drawDataBufferInfo.buffer = _drawBuffer.Buffer;
			drawDataBufferInfo.offset = 0;
			drawDataBufferInfo.range = _drawBuffer.PartitionSize;

			VkWriteDescriptorSet drawDataWrite{};
			drawDataWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			drawDataWrite.dstSet = _geometryDescriptorSet;
			drawDataWrite.dstBinding = 1;
			drawDataWrite.descriptorCount = 1;
			drawDataWrite.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			drawDataWrite.pBufferInfo = &drawDataBufferInfo;
			vkUpdateDescriptorSets(_device, 1, &drawDataWrite, 0, nullptr);
		}

		//Indirect Command Buffer
		{	
			_indirectBuffer.PartitionCount = FRAMES_IN_FLIGHT;
			_indirectBuffer.PartitionSize = MAX_DRAWS_TOTAL * sizeof(VkDrawIndexedIndirectCommand);

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = _indirectBuffer.PartitionSize * _indirectBuffer.PartitionCount;
			bufferInfo.usage = VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(_device, &bufferInfo, nullptr, &_indirectBuffer.Buffer));
			VK_DEBUG_NAME(_indirectBuffer.Buffer, "IndirectCommandBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(_device, _indirectBuffer.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_ASSERT(vkAllocateMemory(_device, &allocInfo, nullptr, &_indirectBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(_device, _indirectBuffer.Buffer, _indirectBuffer.Memory, 0));
			VK_ASSERT(vkMapMemory(_device, _indirectBuffer.Memory, 0, VK_WHOLE_SIZE, 0, (void**)&_indirectBuffer.MappedMemory));
		}

		//Id Read Back Buffer
		{	
			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = sizeof(u32);
			bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
			VK_ASSERT(vkCreateBuffer(_device, &bufferInfo, nullptr, &_idPickBuffer.Buffer));
			VK_DEBUG_NAME(_idPickBuffer.Buffer, "IdReadBackBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(_device, _idPickBuffer.Buffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			VK_ASSERT(vkAllocateMemory(_device, &allocInfo, nullptr, &_idPickBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(_device, _idPickBuffer.Buffer, _idPickBuffer.Memory, 0));
			VK_ASSERT(vkMapMemory(_device, _idPickBuffer.Memory, 0, VK_WHOLE_SIZE, 0, (void**)&_idPickBuffer.MappedBuffer));
		}

		//Debug Line Buffer
		{	
			_debugLineBuffer.PartitionCount = FRAMES_IN_FLIGHT;
			_debugLineBuffer.PartitionSize = sizeof(DebugLineVertex) * 2 * MAX_DEBUG_LINES_PER_FRAME;
			_debugLineBuffer.CpuSideBuffer = (DebugLineVertex*)Memory::Arena_Alloc(_gameMemory.PermanentArena, _debugLineBuffer.PartitionSize);

			VkBufferCreateInfo bufferInfo{};
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			bufferInfo.size = _debugLineBuffer.PartitionCount * _debugLineBuffer.PartitionSize;
			bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
			VK_ASSERT(vkCreateBuffer(_device, &bufferInfo, nullptr, &_debugLineBuffer.VertexBuffer));
			VK_DEBUG_NAME(_debugLineBuffer.VertexBuffer, "DebugLineVertexBuffer");

			VkMemoryRequirements memoryRequirements{};
			vkGetBufferMemoryRequirements(_device, _debugLineBuffer.VertexBuffer, &memoryRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memoryRequirements.size;
			allocInfo.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

			VK_ASSERT(vkAllocateMemory(_device, &allocInfo, nullptr, &_debugLineBuffer.Memory));
			VK_ASSERT(vkBindBufferMemory(_device, _debugLineBuffer.VertexBuffer, _debugLineBuffer.Memory, 0));

			for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
			{
				_debugLineBuffer.Offsets[i] = i * _debugLineBuffer.PartitionSize;
			}

			VK_ASSERT(vkMapMemory(_device, _debugLineBuffer.Memory, 0, VK_WHOLE_SIZE, 0, &_debugLineBuffer.MappedBuffer));
		}
	}
#pragma endregion

	VkPipelineRenderingCreateInfo renderingInfo{};
	renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
	renderingInfo.colorAttachmentCount = 1;
	renderingInfo.pColorAttachmentFormats = &_swapchain.ColorFormat;
	renderingInfo.depthAttachmentFormat = _swapchain.DepthFormat;

	ImGui_ImplVulkan_InitInfo imguiInfo{};
	imguiInfo.Instance = _vkInstance;
	imguiInfo.PhysicalDevice = _physicalDevice;
	imguiInfo.Device = _device;
	imguiInfo.QueueFamily = _queueFamilyIndex;
	imguiInfo.Queue = _queue;
	imguiInfo.UseDynamicRendering = true;
	imguiInfo.PipelineRenderingCreateInfo = renderingInfo;
	imguiInfo.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_IMAGE_SAMPLER_POOL_SIZE;
	imguiInfo.MinImageCount = _swapchain.ImageCount;
	imguiInfo.ImageCount = _swapchain.ImageCount;
	ImGui_ImplVulkan_Init(&imguiInfo);
}

void Renderer_Dispose()
{
	vkDeviceWaitIdle(_device);

	if (_swapchain.ImageCount != 0)
	{
		DestroySwapchain(&_swapchain);
	}

	vkDestroyDevice(_device, nullptr);

	auto vkDestroyDebugUtilsMessengerEXT = (PFN_vkDestroyDebugUtilsMessengerEXT) vkGetInstanceProcAddr(_vkInstance, "vkDestroyDebugUtilsMessengerEXT");
	vkDestroyDebugUtilsMessengerEXT(_vkInstance, _debugMessenger, nullptr);

	vkDestroyInstance(_vkInstance, nullptr);
}

void Renderer_EnqueueDraw(RenderPacket* packets, u32 packetCount, RenderStage stage)
{
	RenderList* list = stage == RenderStage_Opaque || stage == RenderStage_AfterOpaque
		? &_opaqueRenderList
		: &_transparentRenderList;

	Assert(list->LeftCount + list->RightCount + packetCount <= list->Capacity && "Render list capacity hit!");

	if (stage == RenderStage_AfterOpaque || stage == RenderStage_AfterTransparent)
	{
		for (u32 i = 0; i < packetCount; i++)
		{
			list->Packets[list->Capacity - 1 - list->RightCount++] = packets[i];
		}
	}
	else
	{
		memcpy(&list->Packets[list->LeftCount], packets, sizeof(RenderPacket)*packetCount);
		list->LeftCount += packetCount;
	}
}

void Renderer_RenderFrame(Camera* camera) //this might just take the world state pointer in the future
{
	u32 frameIndex = _currentFrame % FRAMES_IN_FLIGHT;
	vkWaitForFences(_device, 1, &_swapchain.FrameFences[frameIndex], VK_TRUE, UINT64_MAX);
	
	u32 framebufferIndex = 0;
	const VkResult acquireNextImageResult = vkAcquireNextImageKHR(
		_device, 
		_swapchain.VkSwapchain, 
		UINT64_MAX, 
		_swapchain.ImageAvailableSemaphores[frameIndex],
		VK_NULL_HANDLE, 
		&framebufferIndex);
	if (acquireNextImageResult == VK_ERROR_OUT_OF_DATE_KHR || acquireNextImageResult == VK_SUBOPTIMAL_KHR)
	{
		RecreateSwapchain(&_swapchain);
		return;
	}
	Assert(acquireNextImageResult == VK_SUCCESS);

	VkCommandBuffer cmd = _swapchain.CommandBuffers[frameIndex];
	vkResetFences(_device, 1, &_swapchain.FrameFences[frameIndex]);
	vkResetCommandBuffer(cmd, 0);

	{	//Updating Uniforms

		UniformData uniformData{};
		uniformData.CameraWorldPosition = camera->Position;

		glm::mat4 cameraTranslation = glm::translate(glm::mat4(1.0f), -camera->Position);
		glm::mat4 cameraRotation = glm::mat4_cast(glm::conjugate(camera->Orientation));
		glm::mat4 view = cameraRotation * cameraTranslation;

		glm::vec2 viewportSize = camera->Viewport.Max - camera->Viewport.Min;

		glm::mat4 projection = glm::perspectiveFovRH_ZO<f32>(glm::radians(camera->FovDegrees), viewportSize.x, viewportSize.y, 0.1f, 1000.0f);
		projection[1][1] *= -1;
		uniformData.ViewProjectionMatrix = projection * view;

		memcpy(
			(u8*)_uniformBuffer.MappedMemory + _uniformBuffer.Offsets[frameIndex],
			&uniformData,
			sizeof(UniformData));
	}

	VkCommandBufferBeginInfo beginInfo{};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	VK_ASSERT(vkBeginCommandBuffer(cmd, &beginInfo));

	TransitionImageLayout(cmd, 
		_swapchain.Images[framebufferIndex], 
		VK_IMAGE_LAYOUT_UNDEFINED, 
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	TransitionImageLayout(cmd,
		_swapchain.IdPickImage,
		VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	//Geometry Draw + Id Pick Draw + Gizmos + Debug Line Draw
	{	
		u32 drawCount = 0;
		u32 opaqueCount = 0;
		u32 transparentCount = 0;
		u32 afterTransparentCount = 0;

		// Packing draw calls
		{
			VkDrawIndexedIndirectCommand* indirectCommands = _indirectBuffer.MappedMemory + (frameIndex * _indirectBuffer.PartitionSize / sizeof(VkDrawIndexedIndirectCommand));
			DrawData* drawData = (DrawData*)((u8*)_drawBuffer.MappedBuffer + frameIndex * _drawBuffer.PartitionSize);

			for (u32 i = 0; i < _opaqueRenderList.LeftCount; i++)
			{
				PackSubDrawCall(indirectCommands, drawData, _opaqueRenderList.Packets + i, drawCount++);
			}

			for (u32 i = _opaqueRenderList.Capacity - 1; i > _opaqueRenderList.Capacity - 1 - _opaqueRenderList.RightCount; i--)
			{
				PackSubDrawCall(indirectCommands, drawData, _opaqueRenderList.Packets + i, drawCount++);
			}

			opaqueCount = drawCount;

			for (u32 i = 0; i < _transparentRenderList.LeftCount; i++)
			{
				PackSubDrawCall(indirectCommands, drawData, _transparentRenderList.Packets + i, drawCount++);
			}

			transparentCount = drawCount - opaqueCount;

			for (u32 i = _transparentRenderList.Capacity - 1; i > _transparentRenderList.Capacity - 1 - _transparentRenderList.RightCount; i--)
			{
				PackSubDrawCall(indirectCommands, drawData, _transparentRenderList.Packets + i, drawCount++);
			}

			afterTransparentCount = drawCount - (opaqueCount + transparentCount);

			_opaqueRenderList.LeftCount = 0;
			_opaqueRenderList.RightCount = 0;
			_transparentRenderList.LeftCount = 0;
			_transparentRenderList.RightCount = 0;
		}

		VkRenderingAttachmentInfo colorAttachment{};
		colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorAttachment.imageView = _swapchain.ImageViews[framebufferIndex];
		colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		colorAttachment.clearValue.color = { 0.781f, 0.434f, 0.184f, 1.0f };

		VkRenderingAttachmentInfo idPickAttachment{};
		idPickAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		idPickAttachment.imageView = _swapchain.IdPickView;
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
		depthAttachment.imageView = _swapchain.DepthBufferView;
		depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
		depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		depthAttachment.clearValue.depthStencil = {1, 0};

		VkRenderingInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.colorAttachmentCount = sizeof(colorAttachments)/sizeof(VkRenderingAttachmentInfo);
		renderingInfo.pColorAttachments = colorAttachments;
		renderingInfo.pDepthAttachment = &depthAttachment;
		renderingInfo.renderArea = { {0, 0}, _swapchain.Extents };
		renderingInfo.layerCount = 1;

		VkViewport viewport{};
		viewport.x = camera->Viewport.Min.x;
		viewport.y = camera->Viewport.Min.y;
		viewport.width = camera->Viewport.Max.x - camera->Viewport.Min.x;
		viewport.height = camera->Viewport.Max.y - camera->Viewport.Min.y;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;

		VkRect2D scissor{};
		scissor.offset = VkOffset2D{ 0, 0 };
		scissor.extent = _swapchain.Extents;

		vkCmdBeginRendering(cmd, &renderingInfo);
		vkCmdSetViewport(cmd, 0, 1, &viewport);
		vkCmdSetScissor(cmd, 0, 1, &scissor);
		vkCmdSetLineWidth(cmd, 1);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _geometryPipelineLayout, 0, 1, &_globalDescriptorSet, 0, nullptr);

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _opaquePipeline);
		
		u32 uniformsOffset = _uniformBuffer.Offsets[frameIndex];
		u32 drawBufferOffset = frameIndex * _drawBuffer.PartitionSize;
		u32 dynamicOffsets[] = 
		{
			uniformsOffset,
			drawBufferOffset
		};
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _geometryPipelineLayout, 
			1, 1, &_geometryDescriptorSet, sizeof(dynamicOffsets)/sizeof(u32), (const u32*)dynamicOffsets);

		VkDeviceSize vertexOffsets[] = { 0 };
		vkCmdBindVertexBuffers(cmd, 0, 1, &_geometryArena.VertexBuffer, vertexOffsets);
		vkCmdBindIndexBuffer(cmd, _geometryArena.IndexBuffer, 0, sizeof(VertexIndex) == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);

		vkCmdDrawIndexedIndirect(cmd, // Opaque draws
			_indirectBuffer.Buffer, 
			frameIndex*_indirectBuffer.PartitionSize, 
			opaqueCount, 
			sizeof(VkDrawIndexedIndirectCommand));
		
		if (transparentCount > 0)
		{
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _transparentPipeline);

			vkCmdDrawIndexedIndirect(cmd, // Transparent draws
				_indirectBuffer.Buffer,
				(frameIndex*_indirectBuffer.PartitionSize) + (sizeof(VkDrawIndexedIndirectCommand)*opaqueCount),
				transparentCount,
				sizeof(VkDrawIndexedIndirectCommand)); 
		}

		vkCmdEndRendering(cmd);

		// Gizmo + Debug Rendering
		if (afterTransparentCount > 0 || _debugLineBuffer.LineCount > 0)
		{
			VkRenderingAttachmentInfo colorAttachment{};
			colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			colorAttachment.imageView = _swapchain.ImageViews[framebufferIndex];
			colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
			colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
			colorAttachment.clearValue.color = { 0.781f, 0.434f, 0.184f, 1.0f };

			VkRenderingAttachmentInfo idPickAttachment{};
			idPickAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			idPickAttachment.imageView = _swapchain.IdPickView;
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
			depthAttachment.imageView = _swapchain.DepthBufferView;
			depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
			depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
			depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
			depthAttachment.clearValue.depthStencil = { 1, 0 };

			VkRenderingInfo renderingInfo{};
			renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
			renderingInfo.colorAttachmentCount = sizeof(colorAttachments)/sizeof(VkRenderingAttachmentInfo);
			renderingInfo.pColorAttachments = colorAttachments;
			renderingInfo.pDepthAttachment = &depthAttachment;
			renderingInfo.renderArea = { {0, 0}, _swapchain.Extents };
			renderingInfo.layerCount = 1;

			vkCmdBeginRendering(cmd, &renderingInfo);

			// Gizmo draws
			if (afterTransparentCount > 0)
			{
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _afterTransparentPipeline);

				vkCmdDrawIndexedIndirect(cmd,
					_indirectBuffer.Buffer,
					(frameIndex * _indirectBuffer.PartitionSize) + (sizeof(VkDrawIndexedIndirectCommand) * (opaqueCount + transparentCount)),
					afterTransparentCount,
					sizeof(VkDrawIndexedIndirectCommand));
			}

			if (_debugLineBuffer.LineCount > 0)
			{
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, _debugLinePipeline);

				memcpy((u8*)_debugLineBuffer.MappedBuffer + _debugLineBuffer.Offsets[frameIndex],
					_debugLineBuffer.CpuSideBuffer,
					_debugLineBuffer.LineCount * 2 * sizeof(DebugLineVertex));

				vkCmdBindVertexBuffers(cmd, 0, 1, &_debugLineBuffer.VertexBuffer, &_debugLineBuffer.Offsets[frameIndex]);

				vkCmdDraw(cmd, _debugLineBuffer.LineCount * 2, 1, 0, 0);
				_debugLineBuffer.LineCount = 0;
			}

			vkCmdEndRendering(cmd);
		}
	}

	{	//Id Pick Readback

		TransitionImageLayout(cmd,
			_swapchain.IdPickImage,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		
		f32 mouseX=0, mouseY=0;
		SDL_GetMouseState(&mouseX, &mouseY);
		
		if (mouseX > 0 && mouseY > 0 && mouseX < _swapchain.Extents.width && mouseY < _swapchain.Extents.height)
		{
			VkBufferImageCopy copyInfo{};
			copyInfo.bufferOffset = 0;
			copyInfo.bufferRowLength = 0;
			copyInfo.bufferImageHeight = 0;
			copyInfo.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			copyInfo.imageSubresource.mipLevel = 0;
			copyInfo.imageSubresource.baseArrayLayer = 0;
			copyInfo.imageSubresource.layerCount = 1;
			copyInfo.imageOffset.x = (int32_t)mouseX;
			copyInfo.imageOffset.y = (int32_t)mouseY;
			copyInfo.imageOffset.z = 0;
			copyInfo.imageExtent.width = 1;
			copyInfo.imageExtent.height = 1;
			copyInfo.imageExtent.depth = 1;
			vkCmdCopyImageToBuffer(cmd, _swapchain.IdPickImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, _idPickBuffer.Buffer, 1, &copyInfo);
		}
	}

	{	//ImGui Draw

		VkRenderingAttachmentInfo colorAttachment{};
		colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorAttachment.imageView = _swapchain.ImageViews[framebufferIndex];
		colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		colorAttachment.clearValue.color = { 0.781f, 0.434f, 0.184f, 1.0f };
		
		VkRenderingInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.colorAttachmentCount = 1;
		renderingInfo.pColorAttachments = &colorAttachment;
		renderingInfo.renderArea = { {0, 0}, _swapchain.Extents };
		renderingInfo.layerCount = 1;
		renderingInfo.colorAttachmentCount = 1;
		
		vkCmdBeginRendering(cmd, &renderingInfo);
		
		ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
		
		vkCmdEndRendering(cmd);
	}

	TransitionImageLayout(cmd,
		_swapchain.Images[framebufferIndex],
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);

	VK_ASSERT(vkEndCommandBuffer(cmd));

	const VkSemaphore waitSemaphores[] = { _swapchain.ImageAvailableSemaphores[frameIndex] };
	constexpr VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
	const VkSemaphore signalSemaphores[] = { _swapchain.RenderFinishedSemaphores[frameIndex] };

	VkSubmitInfo submitInfo{};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.waitSemaphoreCount = 1;
	submitInfo.pWaitSemaphores = waitSemaphores;
	submitInfo.pWaitDstStageMask = waitStages;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &cmd;
	submitInfo.signalSemaphoreCount = 1;
	submitInfo.pSignalSemaphores = signalSemaphores;

	VK_ASSERT(vkQueueSubmit(_queue, 1, &submitInfo, _swapchain.FrameFences[frameIndex]));
	
	VkPresentInfoKHR presentInfo{};
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = signalSemaphores;
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = &_swapchain.VkSwapchain;
	presentInfo.pImageIndices = &framebufferIndex;

	const VkResult queuePresentResult = vkQueuePresentKHR(_queue, &presentInfo);
	if (queuePresentResult == VK_ERROR_OUT_OF_DATE_KHR || queuePresentResult == VK_SUBOPTIMAL_KHR)
	{
		RecreateSwapchain(&_swapchain);
	}
	else Assert(queuePresentResult == VK_SUCCESS);

	_currentFrame++;
}

void DestroySwapchain(Swapchain* swapchain)
{
	vkDeviceWaitIdle(_device);

	vkFreeCommandBuffers(_device, _commandPool, swapchain->ImageCount, swapchain->CommandBuffers);

	vkDestroyImageView(_device, swapchain->DepthBufferView, nullptr);
	vkDestroyImage(_device, swapchain->DepthBufferImage, nullptr);
	vkFreeMemory(_device, swapchain->DepthBufferMemory, nullptr);

	vkDestroyImageView(_device, swapchain->IdPickView, nullptr);
	vkDestroyImage(_device, swapchain->IdPickImage, nullptr);
	vkFreeMemory(_device, swapchain->IdPickMemory, nullptr);

	for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
	{
		vkDestroyImageView(_device, swapchain->ImageViews[i], nullptr);

		vkDestroySemaphore(_device, swapchain->ImageAvailableSemaphores[i], nullptr);
		vkDestroySemaphore(_device, swapchain->RenderFinishedSemaphores[i], nullptr);
		vkDestroyFence(_device, swapchain->FrameFences[i], nullptr);
	}

	vkDestroySwapchainKHR(_device, swapchain->VkSwapchain, nullptr);
	*swapchain = Swapchain{};
}

void RecreateSwapchain(Swapchain* swapchain)
{
	vkDeviceWaitIdle(_device);
	SDL_Log("Rebuilding the framebuffer\n");
	
	if (swapchain->ImageCount != 0)
	{
		DestroySwapchain(swapchain);
	}

	VkSurfaceCapabilitiesKHR surfaceCapabilities{};
	VK_ASSERT(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(_physicalDevice, _surface, &surfaceCapabilities));
	u32 imageCount = Min(Max(FRAMES_IN_FLIGHT, surfaceCapabilities.minImageCount), surfaceCapabilities.maxImageCount);

	u32 presentModeCount = 0;
	vkGetPhysicalDeviceSurfacePresentModesKHR(_physicalDevice, _surface, &presentModeCount, nullptr);
	VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
	VkPresentModeKHR* availablePresentModes = (VkPresentModeKHR*)Memory::Arena_Alloc(_gameMemory.FrameArena, sizeof(VkPresentModeKHR) * presentModeCount);
	vkGetPhysicalDeviceSurfacePresentModesKHR(_physicalDevice, _surface, &presentModeCount, availablePresentModes);
	for (u32 i = 0; i < presentModeCount; i++)
	{
		if (availablePresentModes[i] == VK_PRESENT_MODE_MAILBOX_KHR)
		{
			presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
			break;
		}
	}

	u32 surfaceFormatCount = 0;
	VK_ASSERT(vkGetPhysicalDeviceSurfaceFormatsKHR(_physicalDevice, _surface, &surfaceFormatCount, nullptr));
	VkSurfaceFormatKHR* surfaceFormats = (VkSurfaceFormatKHR*)Memory::Arena_Alloc(_gameMemory.FrameArena, sizeof(VkSurfaceFormatKHR) * surfaceFormatCount);
	VK_ASSERT(vkGetPhysicalDeviceSurfaceFormatsKHR(_physicalDevice, _surface, &surfaceFormatCount, surfaceFormats));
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
	swapchain->ColorFormat = swapchainFormat.format;

	i32 windowWidth = 0, windowHeight = 0;
	SDL_GetWindowSizeInPixels(_window, &windowWidth, &windowHeight);
	Assert(windowWidth > 0 & windowHeight > 0);
	swapchain->Extents.width = windowWidth;
	swapchain->Extents.height = windowHeight;

	VkSwapchainCreateInfoKHR swapchainInfo{};
	swapchainInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	swapchainInfo.surface = _surface;
	swapchainInfo.oldSwapchain = VK_NULL_HANDLE;
	swapchainInfo.presentMode = presentMode;
	swapchainInfo.clipped = VK_TRUE;
	swapchainInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	swapchainInfo.imageArrayLayers = 1;
	swapchainInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	swapchainInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	swapchainInfo.imageArrayLayers = 1;
	swapchainInfo.minImageCount = imageCount;
	swapchainInfo.imageFormat = swapchainFormat.format;
	swapchainInfo.imageColorSpace = swapchainFormat.colorSpace;
	swapchainInfo.imageExtent = swapchain->Extents;
	swapchainInfo.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	VK_ASSERT(vkCreateSwapchainKHR(_device, &swapchainInfo, nullptr, &swapchain->VkSwapchain));

	//copying swapchain images and creating views for them
	VK_ASSERT(vkGetSwapchainImagesKHR(_device, swapchain->VkSwapchain, &swapchain->ImageCount, nullptr));
	VkImage* images = (VkImage*)Memory::Arena_Alloc(_gameMemory.FrameArena, sizeof(VkImage) * swapchain->ImageCount);
	VK_ASSERT(vkGetSwapchainImagesKHR(_device, swapchain->VkSwapchain, &swapchain->ImageCount, images));
	u32 imagesCapacity = sizeof(swapchain->Images) / sizeof(VkImage);
	Assert(swapchain->ImageCount <= imagesCapacity);
	memcpy(swapchain->Images, images, sizeof(VkImage) * swapchain->ImageCount);

	for (u32 i = 0; i < swapchain->ImageCount; i++)
	{
		VkImageViewCreateInfo viewInfo{};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = swapchain->Images[i];
		viewInfo.format = swapchain->ColorFormat;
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
		VK_ASSERT(vkCreateImageView(_device, &viewInfo, nullptr, &swapchain->ImageViews[i]));
	}

	VkCommandBufferAllocateInfo commandAllocInfo{};
	commandAllocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	commandAllocInfo.commandPool = _commandPool;
	commandAllocInfo.commandBufferCount = swapchain->ImageCount;
	commandAllocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	VK_ASSERT(vkAllocateCommandBuffers(_device, &commandAllocInfo, swapchain->CommandBuffers));

	for (u32 i = 0; i < FRAMES_IN_FLIGHT; i++)
	{
		VkSemaphoreCreateInfo semaphoreInfo{};
		semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		VK_ASSERT(vkCreateSemaphore(_device, &semaphoreInfo, nullptr, &swapchain->ImageAvailableSemaphores[i]));
		VK_ASSERT(vkCreateSemaphore(_device, &semaphoreInfo, nullptr, &swapchain->RenderFinishedSemaphores[i]));

		VkFenceCreateInfo fenceInfo{};
		fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		VK_ASSERT(vkCreateFence(_device, &fenceInfo, nullptr, &swapchain->FrameFences[i]));
	}

	{	//Depth Buffer

		VkFormat candidates[] = { VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT };

		for (u32 i = 0; i < sizeof(candidates)/sizeof(VkFormat); i++)
		{
			VkFormatProperties properties;
			vkGetPhysicalDeviceFormatProperties(_physicalDevice, candidates[i], &properties);
			if ((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) == VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
			{
				swapchain->DepthFormat = candidates[i];
				break;
			}
		}
		Assert(swapchain->DepthFormat != VK_FORMAT_UNDEFINED);

		VkImageCreateInfo depthImageInfo{};
		depthImageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		depthImageInfo.imageType = VK_IMAGE_TYPE_2D;
		depthImageInfo.format = swapchain->DepthFormat;
		depthImageInfo.extent = { swapchain->Extents.width, swapchain->Extents.height, 1 };
		depthImageInfo.mipLevels = 1;
		depthImageInfo.arrayLayers = 1;
		depthImageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
		depthImageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
		depthImageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
		depthImageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		VK_ASSERT(vkCreateImage(_device, &depthImageInfo, nullptr, &swapchain->DepthBufferImage));

		VkMemoryRequirements memoryRequirements;
		vkGetImageMemoryRequirements(_device, swapchain->DepthBufferImage, &memoryRequirements);

		VkMemoryAllocateInfo alloc{};
		alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		alloc.allocationSize = memoryRequirements.size;
		alloc.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

		vkAllocateMemory(_device, &alloc, nullptr, &swapchain->DepthBufferMemory);
		vkBindImageMemory(_device, swapchain->DepthBufferImage, swapchain->DepthBufferMemory, 0);

		VkCommandBuffer cmd = BeginSingleTimeCommands();

		TransitionImageLayout(
			cmd,
			swapchain->DepthBufferImage,
			VK_IMAGE_LAYOUT_UNDEFINED,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			VK_IMAGE_ASPECT_DEPTH_BIT);

		EndSingleTimeCommands(cmd);

		VkImageViewCreateInfo viewInfo{};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = swapchain->DepthBufferImage;
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = swapchain->DepthFormat;
		viewInfo.subresourceRange =
		{
			VK_IMAGE_ASPECT_DEPTH_BIT,
			0, 1,
			0, 1
		};
		VK_ASSERT(vkCreateImageView(_device, &viewInfo, nullptr, &swapchain->DepthBufferView));
	}

	{	//Id Pick Buffer

		swapchain->IdPickFormat = VK_FORMAT_R32_UINT;

		VkImageCreateInfo idPickImageInfo{};
		idPickImageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		idPickImageInfo.imageType = VK_IMAGE_TYPE_2D;
		idPickImageInfo.format = swapchain->IdPickFormat;
		idPickImageInfo.extent = { swapchain->Extents.width, swapchain->Extents.height, 1 };
		idPickImageInfo.mipLevels = 1;
		idPickImageInfo.arrayLayers = 1;
		idPickImageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
		idPickImageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
		idPickImageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
		idPickImageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		VK_ASSERT(vkCreateImage(_device, &idPickImageInfo, nullptr, &swapchain->IdPickImage));

		VkMemoryRequirements memoryRequirements;
		vkGetImageMemoryRequirements(_device, swapchain->IdPickImage, &memoryRequirements);

		VkMemoryAllocateInfo alloc{};
		alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		alloc.allocationSize = memoryRequirements.size;
		alloc.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

		vkAllocateMemory(_device, &alloc, nullptr, &swapchain->IdPickMemory);
		vkBindImageMemory(_device, swapchain->IdPickImage, swapchain->IdPickMemory, 0);

		VkCommandBuffer cmd = BeginSingleTimeCommands();

		TransitionImageLayout(
			cmd,
			swapchain->IdPickImage,
			VK_IMAGE_LAYOUT_UNDEFINED,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

		EndSingleTimeCommands(cmd);

		VkImageViewCreateInfo viewInfo{};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = swapchain->IdPickImage;
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = swapchain->IdPickFormat;
		viewInfo.subresourceRange =
		{
			VK_IMAGE_ASPECT_COLOR_BIT,
			0, 1,
			0, 1
		};
		VK_ASSERT(vkCreateImageView(_device, &viewInfo, nullptr, &swapchain->IdPickView));
	}
}

void Renderer_UploadTexture(Texture* texture, u8* pixels, u64 pixelsSize, bool createImTextureRef)
{
	static u32 tex = 0;
	SDL_Log("Uploaded textures: %d\n", ++tex);
	Assert(_textureArena.Allocated < _textureArena.Slots);
	Assert(pixelsSize <= _textureArena.StagingBufferSize);
	memcpy(_textureArena.MappedStagingMemory, pixels, pixelsSize);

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
	VK_ASSERT(vkCreateImage(_device, &imageInfo, nullptr, &texture->Image));

	VkMemoryRequirements memoryRequirements;
	vkGetImageMemoryRequirements(_device, texture->Image, &memoryRequirements);

	VkMemoryAllocateInfo alloc{};
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = memoryRequirements.size;
	alloc.memoryTypeIndex = FindMemoryType(_physicalDevice, memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

	vkAllocateMemory(_device, &alloc, nullptr, &texture->Memory);
	vkBindImageMemory(_device, texture->Image, texture->Memory, 0);
	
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
		_textureArena.StagingBuffer, 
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
	VK_ASSERT(vkCreateImageView(_device, &viewInfo, nullptr, &texture->View));

	VkDescriptorImageInfo descriptorInfo{};
	descriptorInfo.imageView = texture->View;
	descriptorInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	VkWriteDescriptorSet write{};
	write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.dstSet = _globalDescriptorSet;
	write.dstBinding = 0;
	write.dstArrayElement = _textureArena.Allocated;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
	write.pImageInfo = &descriptorInfo;

	vkUpdateDescriptorSets(_device, 1, &write, 0, nullptr);

	if (createImTextureRef)
	{
		texture->ImSize.x = texture->Width;
		texture->ImSize.y = texture->Height;
		texture->ImTextureRef._TexID = (ImTextureID)ImGui_ImplVulkan_AddTexture(_samplers[0], texture->View, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	}

	texture->GpuArrayIndex = _textureArena.Allocated++;
}

void Renderer_UploadMesh(Mesh* mesh, GeometryVertex* vertices, u64 vertexCount, VertexIndex* indices, u64 indexCount)
{
	mesh->GpuVertexSize = sizeof(GeometryVertex) * vertexCount;
	mesh->GpuIndexSize = sizeof(VertexIndex) * indexCount;

	Assert(_geometryArena.VertexBufferAllocated + mesh->GpuVertexSize <= _geometryArena.VertexBufferSize);
	Assert(_geometryArena.IndexBufferAllocated + mesh->GpuIndexSize <= _geometryArena.IndexBufferSize);

	memcpy(_geometryArena.MappedStagingMemory, vertices, mesh->GpuVertexSize);
	memcpy((u8*)_geometryArena.MappedStagingMemory + mesh->GpuVertexSize, indices, mesh->GpuIndexSize);

	VkCommandBuffer cmd = BeginSingleTimeCommands();

	VkBufferCopy vertexCopy{};
	vertexCopy.size = mesh->GpuVertexSize;
	vertexCopy.srcOffset = 0;
	vertexCopy.dstOffset = _geometryArena.VertexBufferAllocated;
	vkCmdCopyBuffer(cmd, _geometryArena.StagingBuffer, _geometryArena.VertexBuffer, 1, &vertexCopy);
	mesh->GpuVertexOffset = _geometryArena.VertexBufferAllocated;
	_geometryArena.VertexBufferAllocated += mesh->GpuVertexSize;

	VkBufferCopy indexCopy{};
	indexCopy.size = mesh->GpuIndexSize;
	indexCopy.srcOffset = mesh->GpuVertexSize;
	indexCopy.dstOffset = _geometryArena.IndexBufferAllocated;
	mesh->GpuIndexOffset = _geometryArena.IndexBufferAllocated;
	_geometryArena.IndexBufferAllocated += mesh->GpuIndexSize;

	vkCmdCopyBuffer(cmd, _geometryArena.StagingBuffer, _geometryArena.IndexBuffer, 1, &indexCopy);

	EndSingleTimeCommands(cmd);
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
	VkCommandBuffer cmd;
	VkCommandBufferAllocateInfo cmdAllocInfo{};
	cmdAllocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	cmdAllocInfo.commandBufferCount = 1;
	cmdAllocInfo.commandPool = _commandPool;
	cmdAllocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	VK_ASSERT(vkAllocateCommandBuffers(_device, &cmdAllocInfo, &cmd));

	VkCommandBufferBeginInfo beginInfo{};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

	VK_ASSERT(vkBeginCommandBuffer(cmd, &beginInfo));

	return cmd;
}

void EndSingleTimeCommands(VkCommandBuffer commandBuffer)
{
	vkEndCommandBuffer(commandBuffer);

	VkSubmitInfo submitInfo{};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &commandBuffer;

	vkQueueSubmit(_queue, 1, &submitInfo, VK_NULL_HANDLE);
	vkQueueWaitIdle(_queue);

	vkFreeCommandBuffers(_device, _commandPool, 1, &commandBuffer);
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

void PackSubDrawCall(VkDrawIndexedIndirectCommand* commands, DrawData* drawData, RenderPacket* packet, u32 index)
{
	commands[index].firstIndex = packet->Mesh->GpuIndexOffset / sizeof(VertexIndex);
	commands[index].indexCount = packet->Mesh->IndexCount;
	commands[index].vertexOffset = packet->Mesh->GpuVertexOffset / sizeof(GeometryVertex);
	commands[index].instanceCount = 1;
	commands[index].firstInstance = index;
	 
	Texture* texture = &Assets_Get(packet->Material->TextureId, AssetType_Texture)->Texture;
	drawData[index].AlbedoTexIndex = texture->GpuArrayIndex;
	drawData[index].Colour = packet->Material->Colour;
	drawData[index].EntityHandle = packet->EntityHandle;
	drawData[index].ModelMat = packet->Transform;
}

void Debug_Line(glm::vec3 positionA, glm::vec3 positionB, glm::vec3 color)
{
	u32 vertexIndex = 2*_debugLineBuffer.LineCount % (2 * MAX_DEBUG_LINES_PER_FRAME);

	_debugLineBuffer.CpuSideBuffer[vertexIndex].Position = positionA;
	_debugLineBuffer.CpuSideBuffer[vertexIndex].Color = color;
	_debugLineBuffer.CpuSideBuffer[vertexIndex+1].Position = positionB;
	_debugLineBuffer.CpuSideBuffer[vertexIndex+1].Color = color;

	_debugLineBuffer.LineCount++;
}

static void PackPrefabRenderPacketsRecursive(EntityHandle prefabHandle, glm::mat4* parentWorldTRS, RenderPacket* buffer, u32* index)
{
	Entity* prefab = Prefab_Get(prefabHandle);
	if (prefab->Handle == PREFAB_NIL_HANDLE) return;

	glm::mat4 trs = *parentWorldTRS * Transform_ToTRSMatrix(&prefab->Transform);

	if (prefab->ModelId != ASSET_NIL_ID)
	{
		Model* model = &Assets_Get(prefab->ModelId, AssetType_Model)->Model;

		for (i32 i = 0; i < model->MeshCount; i++)
		{
			RenderPacket packet = RenderPacket{};
			packet.Mesh = &Assets_Get(model->Meshes[i], AssetType_Mesh)->Mesh;
			packet.Material = &Assets_Get(prefab->MaterialsIds[i], AssetType_Material)->Material;
			packet.Transform = trs;
			buffer[(*index)++] = packet;
		}
	}

	PackPrefabRenderPacketsRecursive(prefab->NextSibling, &trs, buffer, index);
	PackPrefabRenderPacketsRecursive(prefab->FirstChild, &trs, buffer, index);
}

u32 Renderer_PickBufferValue()
{
	return *_idPickBuffer.MappedBuffer;
}

RenderPacket* Renderer_PackPrefabRenderPackets(EntityHandle prefabHandle, glm::mat4* worldTRS, Memory::Arena* arena, u32* outCount)
{
	*outCount = 0;
	PrefabIterator prefabIterator = Prefab_Iterator(prefabHandle);
	do
	{
		if (prefabIterator.Current->ModelId != ASSET_NIL_ID)
		{
			*outCount += Assets_Get(prefabIterator.Current->ModelId, AssetType_Model)->Model.MeshCount;
		}
	} 
	while (Prefab_IteratorNext(&prefabIterator));

	RenderPacket* packets = (RenderPacket*)Memory::Arena_Alloc(arena, sizeof(RenderPacket) * *outCount);

	u32 index = 0;
	PackPrefabRenderPacketsRecursive(prefabHandle, worldTRS, packets, &index);

	return packets;
}

Ray Camera_MousePixelPositionToWorldRay(Camera* camera, glm::vec2 mouse)
{
	float width = _swapchain.Extents.width;
	float height = _swapchain.Extents.height;

	// NDC
	float x = (2.0f * mouse.x) / width - 1.0f;
	float y = (2.0f * mouse.y) / height - 1.0f;

	glm::vec4 rayClip = glm::vec4(x, y, 1.0f, 1.0f);

	glm::mat4 projection =
		glm::perspectiveFovRH_ZO(
			glm::radians(camera->FovDegrees),
			width, height,
			0.1f, 1000.0f
		);

	projection[1][1] *= -1;

	glm::vec4 rayView = glm::inverse(projection) * rayClip;
	rayView /= rayView.w;
	rayView.w = 0.0f;

	glm::mat4 view =
		glm::mat4_cast(glm::conjugate(camera->Orientation)) *
		glm::translate(glm::mat4(1.0f), -camera->Position);

	glm::vec3 rayDir =
		glm::normalize(glm::vec3(glm::inverse(view) * rayView));

	Ray ray;
	ray.Origin = camera->Position;
	ray.Direction = rayDir;

	return ray;
}
