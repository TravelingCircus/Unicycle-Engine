project "bc7enc"
	kind "StaticLib"
	language "C++"
    staticruntime "off"

	targetdir (outputdir .. "/bin/%{prj.name}")
	objdir    (outputdir .. "/obj/%{prj.name}")

	files
	{
		"bc7decomp.cpp",
		"bc7decomp.h",
		"bc7enc.h",
		"bc7enc.c",
		"dds_defs.h",
		"lodepng.cpp",
		"lodepng.h",
		"rgbcx_table4.h",
		"rgbcx.h",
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

    filter "configurations:Dist"
		runtime "Release"
		optimize "on"
        symbols "off"
