project "ImGui"
	kind "StaticLib"
	language "C++"
    staticruntime "off"

	targetdir (outputdir .. "/bin")
	objdir    (outputdir .. "/obj/%{prj.name}")

	files
	{
		"backends/imgui_impl_sdl3.h",
		"backends/imgui_impl_sdl3.cpp",
		"backends/imgui_impl_vulkan.h",
		"backends/imgui_impl_vulkan.cpp",
		"imconfig.h",
		"imgui.h",
		"imgui.cpp",
		"imgui_draw.cpp",
		"imgui_internal.h",
		"imgui_tables.cpp",
		"imgui_widgets.cpp",
		"imstb_rectpack.h",
		"imstb_textedit.h",
		"imstb_truetype.h",
		"imgui_demo.cpp"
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

filter {}

VULKAN_SDK = os.getenv("VULKAN_SDK")

	filter "system:windows"
		libdirs {
			"%{VULKAN_SDK}/Lib/",
			"../sdl3/lib/x64"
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

	includedirs {
		"../imgui",
		"../imgui/backends",
		"%{VULKAN_SDK}/Include/",
		"../sdl3/include",
	}

	libdirs {
		outputdir .. "/bin",
	}

	links {
		"SDL3",
	}