project "reactphysics3d"
	kind "StaticLib"
	language "C++"
    cppdialect "C++17"
    staticruntime "off"

	targetdir (outputdir .. "/bin")
	objdir    (outputdir .. "/obj/%{prj.name}")

	files
	{
		"src/**.cpp",
	}

	includedirs
	{
	   "include",
	}

	removefiles { "source/foundation/unix/**.cpp" }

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

	filter "configurations:Tools_Debug"
		defines {
		"VCE_DEBUG",
		"VCE_TOOLS"
		}
		symbols "on"


	filter "configurations:Tools_Release"
		defines {
		"VCE_RELEASE",
		"VCE_TOOLS"
		}
		optimize "on"