#include "Rendering.h"

struct Swapchain
{
	VkSwapchainKHR VkSwapchain;
	u32 ImageCount;
	VkImage Images[FRAMES_IN_FLIGHT];
	VkImageView ImageViews[FRAMES_IN_FLIGHT];
	VkCommandBuffer CommandBuffers[FRAMES_IN_FLIGHT];
	VkFormat Format;
	VkExtent2D Extents;
};

extern Application g_App;

SDL_Window* _window;

VkInstance _vkInstance;
VkPhysicalDevice _physicalDevice;
VkDevice _device;
i32 _queueFamilyIndex;
VkQueue _queue;
VkSurfaceKHR _surface;
VkCommandPool _commandPool;

Sampler _samplers[4];

VkDescriptorPool _persistentDescriptorPool;
VkDescriptorSetLayout _globalDescriptorSetLayout;
VkDescriptorSet _globalDescriptorSet;
VkDescriptorSetLayout _geometryDescriptorSetLayout;
VkDescriptorSet _geometryDescriptorSet;
VkPipelineLayout _geometryPipelineLayout;
VkPipeline _geometryPipeline;

Swapchain _swapchain;

u64 _currentFrame = 0;

const char* _requiredExtensions[] =
{
	VK_KHR_SWAPCHAIN_EXTENSION_NAME,
	VK_KHR_SURFACE_EXTENSION_NAME,
	VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME,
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


bool RecreateSwapchain(Swapchain* swapchain);

void Init(SDL_Window* window)
{
	_window = window;

#pragma region Vulkan Init (Instance/Device/Queue/Surface/CommandPool)
	{
		VkApplicationInfo applicationInfo{};
		applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		applicationInfo.pApplicationName = "Krisa";
		applicationInfo.apiVersion = VK_MAKE_API_VERSION(0, 1, 3, 0);

		u32 sdlExtensionCount = 0;
		const char* const* sdlExtensions = SDL_Vulkan_GetInstanceExtensions(&sdlExtensionCount);
		u32 declaredExtensionCount = sizeof(_requiredExtensions) / sizeof(char*);
		u32 totalExtensionCount = sdlExtensionCount + declaredExtensionCount;
		const char** requiredExtensions = (const char**)Memory::Arena_Alloc(g_App.FrameArena, sizeof(char*) * totalExtensionCount);
		memcpy(requiredExtensions, _requiredExtensions, sizeof(char*) * declaredExtensionCount);
		memcpy(requiredExtensions + declaredExtensionCount, sdlExtensions, sizeof(char*) * sdlExtensionCount);

		VkInstanceCreateInfo instanceInfo{};
		instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		instanceInfo.pApplicationInfo = &applicationInfo;
		instanceInfo.enabledExtensionCount = totalExtensionCount;
		instanceInfo.ppEnabledExtensionNames = requiredExtensions;
		instanceInfo.enabledLayerCount = sizeof(_validationLayers) / sizeof(char*);
		instanceInfo.ppEnabledLayerNames = _validationLayers;
		VK_ASSERT(vkCreateInstance(&instanceInfo, nullptr, &_vkInstance));

		u32 physicalDeviceCount = 0;
		VK_ASSERT(vkEnumeratePhysicalDevices(_vkInstance, &physicalDeviceCount, nullptr));
		VkPhysicalDevice* physicalDevices = (VkPhysicalDevice*)Memory::Arena_Alloc(g_App.FrameArena, sizeof(VkPhysicalDevice) * physicalDeviceCount);
		VK_ASSERT(vkEnumeratePhysicalDevices(_vkInstance, &physicalDeviceCount, physicalDevices));
		_physicalDevice = physicalDevices[0]; //TODO properly select device

		u32 queueFamilyPropertyCount = 0;
		vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &queueFamilyPropertyCount, nullptr);
		Assert(queueFamilyPropertyCount > 0);
		VkQueueFamilyProperties* queueFamilyProperties = (VkQueueFamilyProperties*)Memory::Arena_Alloc(g_App.FrameArena, sizeof(VkQueueFamilyProperties) * queueFamilyPropertyCount);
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

		VkPhysicalDeviceVulkan13Features features{};
		features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
		features.dynamicRendering = VK_TRUE;

		VkDeviceCreateInfo deviceInfo{};
		deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
		deviceInfo.pNext = &features;
		deviceInfo.enabledExtensionCount = totalExtensionCount;
		deviceInfo.ppEnabledExtensionNames = requiredExtensions;
		deviceInfo.enabledLayerCount = sizeof(_validationLayers) / sizeof(char*);
		deviceInfo.ppEnabledLayerNames = _validationLayers;
		deviceInfo.queueCreateInfoCount = 1;
		deviceInfo.pQueueCreateInfos = &queueInfo;
		VK_ASSERT(vkCreateDevice(_physicalDevice, &deviceInfo, nullptr, &_device));

		vkGetDeviceQueue(_device, _queueFamilyIndex, 0, &_queue);

		bool surfaceCreateSuccess = SDL_Vulkan_CreateSurface(_window, _vkInstance, nullptr, &_surface);
		Assert(surfaceCreateSuccess);

		VkCommandPoolCreateInfo commandPoolInfo{};
		commandPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		commandPoolInfo.queueFamilyIndex = _queueFamilyIndex;
		VK_ASSERT(vkCreateCommandPool(_device, &commandPoolInfo, nullptr, &_commandPool));
	}
#pragma endregion

#pragma region DescriptorSets/PipelineLayouts
	{
		VkDescriptorPoolSize texPoolSize{};
		texPoolSize.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
		texPoolSize.descriptorCount = MAX_TEXTURE_COUNT;

		VkDescriptorPoolSize samplerPoolSize{};
		samplerPoolSize.type = VK_DESCRIPTOR_TYPE_SAMPLER;
		samplerPoolSize.descriptorCount = sizeof(_samplers)/sizeof(Sampler);

		VkDescriptorPoolSize uboPoolSize{};
		uboPoolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
		uboPoolSize.descriptorCount = FRAMES_IN_FLIGHT;

		VkDescriptorPoolSize ssboPoolSize{};
		uboPoolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		uboPoolSize.descriptorCount = 1;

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
			samplerArrayBinding.descriptorCount = sizeof(_samplers) / sizeof(Sampler);
			samplerArrayBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

			VkDescriptorSetLayoutBinding uboBinding{};
			uboBinding.binding = 2;
			uboBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			uboBinding.descriptorCount = 1;
			uboBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_VERTEX_BIT;

			VkDescriptorSetLayoutBinding bindings[]
			{
				textureArrayBinding,
				samplerArrayBinding,
				uboBinding
			};

			VkDescriptorBindingFlags bindflags[]
			{
				VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT,
				VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT,
				0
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
			VkDescriptorSetLayoutBinding drawDataBinding{};
			drawDataBinding.binding = 0;
			drawDataBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
			drawDataBinding.descriptorCount = 1;
			drawDataBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_VERTEX_BIT;

			VkDescriptorSetLayoutBinding bindings[]
			{
				drawDataBinding,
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

		VkDescriptorSet* allocatedSets = (VkDescriptorSet*)Memory::Arena_Alloc(g_App.FrameArena, layoutCount);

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

#pragma region Geometry Pipeline
	{
		VkPipelineRenderingCreateInfo renderingInfo{};
		renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
		renderingInfo.colorAttachmentCount = 1;
		renderingInfo.pColorAttachmentFormats = &_swapchain.Format;

		//TODO(nashek): shader modules

		VkVertexInputBindingDescription binding{};
		binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
		binding.binding = 0;
		binding.stride = sizeof(GeometryVertex);

		VkVertexInputAttributeDescription positionVertexAttribute{};
		positionVertexAttribute.binding = 0;
		positionVertexAttribute.location = 0;
		positionVertexAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
		positionVertexAttribute.offset = offsetof(GeometryVertex, Position);

		VkVertexInputAttributeDescription uvVertexAttribute{};
		uvVertexAttribute.binding = 0;
		uvVertexAttribute.location = 1;
		uvVertexAttribute.format = VK_FORMAT_R32G32_SFLOAT;
		uvVertexAttribute.offset = offsetof(GeometryVertex, UV);

		VkVertexInputAttributeDescription vertexAttributes[]
		{
			positionVertexAttribute,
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

		VkPipelineMultisampleStateCreateInfo multisamplingInfo{};
		multisamplingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
		multisamplingInfo.sampleShadingEnable = VK_FALSE;
		multisamplingInfo.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
		multisamplingInfo.minSampleShading = 1.0f;
		multisamplingInfo.pSampleMask = nullptr;
		multisamplingInfo.alphaToCoverageEnable = VK_FALSE;
		multisamplingInfo.alphaToOneEnable = VK_FALSE;

		VkPipelineDepthStencilStateCreateInfo depthStencilInfo{};
		depthStencilInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
		depthStencilInfo.depthTestEnable = VK_FALSE;
		depthStencilInfo.depthWriteEnable = VK_FALSE;
		depthStencilInfo.depthCompareOp = VK_COMPARE_OP_ALWAYS;
		depthStencilInfo.depthBoundsTestEnable = VK_FALSE;
		depthStencilInfo.minDepthBounds = 0.0f;
		depthStencilInfo.maxDepthBounds = 1.0f;
		depthStencilInfo.stencilTestEnable = VK_FALSE;
		depthStencilInfo.front = {};
		depthStencilInfo.back = {};

		VkPipelineColorBlendAttachmentState colorBlendAttachment{};
		colorBlendAttachment.colorWriteMask =
			VK_COLOR_COMPONENT_R_BIT
			| VK_COLOR_COMPONENT_G_BIT
			| VK_COLOR_COMPONENT_B_BIT
			| VK_COLOR_COMPONENT_A_BIT;
		colorBlendAttachment.blendEnable = VK_TRUE;
		colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
		colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
		colorBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
		colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

		VkPipelineColorBlendStateCreateInfo colorBlendingInfo{};
		colorBlendingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
		colorBlendingInfo.logicOpEnable = VK_FALSE;
		colorBlendingInfo.logicOp = VK_LOGIC_OP_COPY;
		colorBlendingInfo.attachmentCount = 1;
		colorBlendingInfo.pAttachments = &colorBlendAttachment;
		colorBlendingInfo.blendConstants[0] = 0.0f;
		colorBlendingInfo.blendConstants[1] = 0.0f;
		colorBlendingInfo.blendConstants[2] = 0.0f;
		colorBlendingInfo.blendConstants[3] = 0.0f;

		VkDynamicState dynamicState[]
		{
			VK_DYNAMIC_STATE_VIEWPORT,
			VK_DYNAMIC_STATE_SCISSOR
		};

		VkPipelineDynamicStateCreateInfo dynamicStateInfo{};
		dynamicStateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		dynamicStateInfo.dynamicStateCount = sizeof(dynamicState) / sizeof(VkDynamicState);
		dynamicStateInfo.pDynamicStates = dynamicState;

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

		VK_ASSERT(vkCreateGraphicsPipelines(_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &_geometryPipeline));
	}
#pragma endregion
	
	bool createdSwapchain = RecreateSwapchain(&_swapchain);
}

void Dispose()
{
	vkDestroyDevice(_device, nullptr);
	vkDestroyInstance(_vkInstance, nullptr);
}

void RenderFrame()
{
	u32 swapchainIndex = _currentFrame % _swapchain.ImageCount;
	VkCommandBuffer cmd = _swapchain.CommandBuffers[swapchainIndex];

	VkRenderingAttachmentInfo colorAttachment{};
	colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	colorAttachment.imageView = _swapchain.ImageViews[swapchainIndex];
	colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	colorAttachment.clearValue.color = {0, 0, 0, 1};

	VkRenderingInfo renderingInfo{};
	renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
	renderingInfo.colorAttachmentCount = 1;
	renderingInfo.pColorAttachments = &colorAttachment;
	renderingInfo.renderArea = { {0, 0}, _swapchain.Extents };
	renderingInfo.layerCount = 1;
	renderingInfo.colorAttachmentCount = 1;

	vkCmdBeginRendering(cmd, &renderingInfo);

	vkCmdEndRendering(cmd);
}

bool RecreateSwapchain(Swapchain* swapchain)
{
	//TODO(nashek): destroy old swapchain

	VkSurfaceCapabilitiesKHR surfaceCapabilities{};
	VK_ASSERT(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(_physicalDevice, _surface, &surfaceCapabilities));
	u32 imageCount = Min(Max(FRAMES_IN_FLIGHT, surfaceCapabilities.minImageCount), surfaceCapabilities.maxImageCount);

	u32 presentModeCount = 0;
	vkGetPhysicalDeviceSurfacePresentModesKHR(_physicalDevice, _surface, &presentModeCount, nullptr);
	VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
	VkPresentModeKHR* availablePresentModes = (VkPresentModeKHR*)Memory::Arena_Alloc(g_App.FrameArena, sizeof(VkPresentModeKHR) * presentModeCount);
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
	VkSurfaceFormatKHR* surfaceFormats = (VkSurfaceFormatKHR*)Memory::Arena_Alloc(g_App.FrameArena, sizeof(VkSurfaceFormatKHR) * surfaceFormatCount);
	VK_ASSERT(vkGetPhysicalDeviceSurfaceFormatsKHR(_physicalDevice, _surface, &surfaceFormatCount, surfaceFormats));
	VkSurfaceFormatKHR swapchainFormat{};
	for (u32 i = 0; i < surfaceFormatCount; i++)
	{
		if (surfaceFormats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
			&& surfaceFormats[i].format == VK_FORMAT_B8G8R8A8_SRGB)
		{
			swapchainFormat = surfaceFormats[i];
			break;
		}
	}
	Assert(swapchainFormat != VkSurfaceFormatKHR{});
	swapchain->Format = swapchainFormat.format;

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
	VK_ASSERT(vkCreateSwapchainKHR(_device, &swapchainInfo, nullptr, &swapchain->VkSwapchain));

	//copying swapchain images and creating view for them
	VK_ASSERT(vkGetSwapchainImagesKHR(_device, swapchain->VkSwapchain, &swapchain->ImageCount, nullptr));
	VkImage* images = (VkImage*)Memory::Arena_Alloc(g_App.FrameArena, sizeof(VkImage) * swapchain->ImageCount);
	VK_ASSERT(vkGetSwapchainImagesKHR(_device, swapchain->VkSwapchain, &swapchain->ImageCount, images));
	u32 imagesCapacity = sizeof(swapchain->Images) / sizeof(VkImage);
	Assert(swapchain->ImageCount <= imagesCapacity);
	memcpy(swapchain->Images, images, sizeof(VkImage) * swapchain->ImageCount);

	for (u32 i = 0; i < swapchain->ImageCount; i++)
	{
		VkImageViewCreateInfo viewInfo{};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = swapchain->Images[i];
		viewInfo.format = swapchain->Format;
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

	return true;
}