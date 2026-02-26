project "Recast"
	kind "StaticLib"
	language "C++"
    staticruntime "off"

	targetdir (outputdir .. "/bin")
	objdir    (outputdir .. "/obj/%{prj.name}")

	includedirs {
		"../Recast/Include"
	}

	files
	{
		"../Recast/Include/*.h",
		"../Recast/Source/*.cpp"
	}

	filter "configurations:Debug"
		runtime "Debug"
		symbols "on"

	filter "configurations:Release"
		runtime "Release"
		optimize "on"