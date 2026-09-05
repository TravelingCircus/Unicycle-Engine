project "Common"
	filename "Common"
	kind "StaticLib"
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

	filter "system:windows"
		libdirs {
			"../Vendored/sdl3/lib/x64"
		}
	filter {}

	externalincludedirs {
		"../Vendored/sdl3/include",
		"../Vendored/glm/glm",
		"../Vendored/single_headers",
	}

	libdirs {
		outputdir .. "/bin",
	}

	links {
	   "SDL3"
    }