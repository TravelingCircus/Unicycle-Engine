workspace "Krisa"
    configurations { "Debug", "Release" }

	language "C++"
	cppdialect "C++17"
	staticruntime "Off"
    architecture "x86_64"

    flags { "MultiProcessorCompile" }

	defines {
	   "ASSERTIONS_ENABLED",
	   "VK_VERSION_1_3",
	   "GLM_ENABLE_EXPERIMENTAL"
	}

    filter "configurations:Debug"
        optimize "Off"
        symbols "On"
        defines { "VK_VALIDATION_LAYERS" }

    filter "configurations:Release"
		optimize "On"
		symbols "Default"

	filter "system:windows"
	   defines { "PLATFORM_WINDOWS" }

	filter "system:linux"
	   defines { "PLATFORM_LINUX" }

    filter{}

    outputdir = os.getcwd() .. "/Out/%{cfg.buildcfg}-%{cfg.system}-%{cfg.architecture}"

	targetdir (outputdir .. "/bin")

	debugdir (outputdir .. "/bin")

group "Dependencies"
include "Src/Vendored/imgui"
include "Src/Vendored/imgui-node-editor"
include "Src/Vendored/Recast"
include "Src/Vendored/Detour"
include "Src/Vendored/reactphysics3d"
group ""

include "Src/Common"
include "Src/Game"              --NOTE(yarik): *DO NOT REORDER!* Game should be included before PlatformLayer,
include "Src/PlatformLayer"     --             because *postbuildcommands* apply to the latest included project

-- Copy SDL3 DLL
filter "system:windows"
    postbuildcommands {
        "{COPYFILE} %[%{wks.location}/Src/Vendored/sdl3/lib/x64/SDL3.dll] %[%{cfg.targetdir}]",
    }
filter {}

-- Copy Engine Assets
postbuildcommands {
    "{COPYDIR} %[%{wks.location}/EngineAssets] %[%{cfg.targetdir}/EngineAssets]",
    "%[%{wks.location}/Tools/CookShaders.bat] %[%{wks.location}/EngineAssets] %[%{cfg.targetdir}/EngineAssets]",
}