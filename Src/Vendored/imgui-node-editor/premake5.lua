project "imgui-node-editor"
	kind "StaticLib"
	language "C++"
    staticruntime "off"

	targetdir (outputdir .. "/bin")
	objdir    (outputdir .. "/obj/%{prj.name}")

	files
	{
		"*.cpp",
		"*.h",
		"*.inl"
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

externalincludedirs {
	"../imgui",
}

libdirs {
	outputdir .. "/bin",
}

links {
	"ImGui",
}