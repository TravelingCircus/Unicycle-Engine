project "Detour"
	kind "StaticLib"
	language "C++"
    staticruntime "off"

	targetdir (outputdir .. "/bin")
	objdir    (outputdir .. "/obj/%{prj.name}")

	includedirs {
		"../Detour/Include"
	}

	files
	{
		"../Detour/Include/*.h",
		"../Detour/Source/*.cpp"
	}

	-- linux library cflags and libs
	filter {"system:linux", "toolset:gcc"}
		buildoptions {
			"-Wno-error=class-memaccess",
			"-Wno-error=maybe-uninitialized"
		}

	filter "configurations:Debug"
		runtime "Debug"
		symbols "on"

	filter "configurations:Release"
		runtime "Release"
		optimize "on"