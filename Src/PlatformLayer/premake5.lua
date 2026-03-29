project "PlatformLayer"
	filename "PlatformLayer"
	kind "ConsoleApp"
	language "C++"

	targetdir (outputdir .. "/bin")
	objdir    (outputdir .. "/obj/%{prj.name}")

    files {
        "./**.h",
		"./**.c",
		"./**.hpp",
		"./**.cpp",
    }

	filter "system:windows"
		systemversion "latest"
		cppdialect "C++17"

	filter "system:linux"
		pic "On"
		systemversion "latest"
		cppdialect "C++17"

	filter "configurations:Debug"
		runtime "Debug"
		symbols "on"

	filter "configurations:Release"
		runtime "Release"
		optimize "on"

	filter{}

	VULKAN_SDK = os.getenv("VULKAN_SDK")

	filter "system:windows"
		libdirs {
			"%{VULKAN_SDK}/Lib/",
			"../Vendored/sdl3/lib/x64"
		}

		links {
			"vulkan-1"
		}

	filter "system:linux"
		libdirs {
			"%{VULKAN_SDK}/lib/",
		}

		links {
			"vulkan"
		}

	filter {}

	externalincludedirs {
		"%{VULKAN_SDK}/Include/",
		"../Vendored/glm/glm",
		"../Vendored/imgui",
		"../Vendored/imgui-node-editor",
		"../Vendored/Recast/Include",
		"../Vendored/Detour/Include",
		"../Vendored/sdl3/include",
		"../Vendored/single_headers",
		"../Vendored/bc7enc",
		"../Vendored/reactphysics3d/include",
		"../Common",
		"../Game",
	}

	libdirs {
		outputdir .. "bin",
	}

	links {
		"Common",
		"Recast",
		"Detour",
		"ImGui",
		"imgui-node-editor",
		"SDL3",
		"reactphysics3d",
	}