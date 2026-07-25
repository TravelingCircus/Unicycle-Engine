project "glm"
	kind "StaticLib"
	language "C++"

	targetdir (outputdir .. "/bin/%{prj.name}")
	objdir    (outputdir .. "/obj/%{prj.name}")

	files
	{
		"./glm/**"
	}
	includedirs {"./glm"}

	filter "system:linux"
		pic "On"
		systemversion "latest"
		staticruntime "On"

	filter "system:windows"
		systemversion "latest"
		staticruntime "On"

	filter "configurations:Debug"
		runtime "Debug"
		symbols "on"

	filter "configurations:Release"
		runtime "Release"
		optimize "on"
