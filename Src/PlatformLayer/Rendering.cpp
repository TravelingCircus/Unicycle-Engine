#include "Rendering.h"

struct Swapchain
{
	VkSwapchainKHR VkSwapchain;
	u32 ImageCount;
	VkImage Images[FRAMES_IN_FLIGHT + 1];
	VkImageView ImageViews[FRAMES_IN_FLIGHT + 1];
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

Swapchain _swapchain;

u64 _currentFrame = 0;

const char* _requiredExtensions[] =
{
	VK_KHR_SWAPCHAIN_EXTENSION_NAME,
	VK_KHR_SURFACE_EXTENSION_NAME,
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

#pragma region Vulkan Init (Instance/Device/Queue/Surface)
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

}

bool RecreateSwapchain(Swapchain* swapchain)
{
	VkSurfaceCapabilitiesKHR surfaceCapabilities{};
	VK_ASSERT(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(_physicalDevice, _surface, &surfaceCapabilities));
	u32 imageCount = Min(Max(FRAMES_IN_FLIGHT + 1, surfaceCapabilities.minImageCount), surfaceCapabilities.maxImageCount);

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

	return false;
}
