#include "Rendering.h"

extern Application g_App;

SDL_Window* _window;

VkInstance _vkInstance;
VkPhysicalDevice _physicalDevice;
VkDevice _device;

VkDescriptorPool _globalTextureArrayDescriptorPool;

const char* _requiredExtensions[] =
{
	VK_KHR_SWAPCHAIN_EXTENSION_NAME,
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

void Init(SDL_Window* window)
{
	_window = window;

#pragma region Vulkan init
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

		VkDeviceQueueCreateInfo queueInfo{};
		

		VkDeviceCreateInfo deviceInfo{};
		deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
		deviceInfo.enabledExtensionCount = totalExtensionCount;
		deviceInfo.ppEnabledExtensionNames = requiredExtensions;
		deviceInfo.enabledLayerCount = sizeof(_validationLayers) / sizeof(char*);
		deviceInfo.ppEnabledLayerNames = _validationLayers;
		deviceInfo.
		vkCreateDevice(_physicalDevice,);
	}
#pragma endregion

	//Setup GlobalTextureArray descriptors
	vkCreateDescriptorPool();

}

void Dispose()
{
	vkDestroyDevice(_device, nullptr);
	vkDestroyInstance(_vkInstance, nullptr);
}

void UploadTexture(Texture* texture, u8* bytes, u64 size)
{

}
