project "Game"
	filename "Game"
	kind "SharedLib"
	language "C++"

	targetdir (outputdir .. "/bin")
	objdir    (outputdir .. "/obj/%{prj.name}")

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

	files {
        "./**.h",
		"./**.c",
		"./**.hpp",
		"./**.cpp",
    }

	VULKAN_SDK = os.getenv("VULKAN_SDK")

	filter "system:windows"
		libdirs {
			"%{VULKAN_SDK}/Lib/",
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
		"../Common"
	}

	libdirs {
		outputdir .. "/bin"
	}

	links {
		"Common"
	}