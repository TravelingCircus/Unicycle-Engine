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
		"../Vendored/sdl3/include",
		"../Vendored/glm/glm",
		"../Vendored/imgui",
		"../Vendored/reactphysics3d/include",
		"../Common",
	}

	libdirs {
		outputdir .. "/bin"
	}

	links {
		"Common",
		"ImGui",
		"reactphysics3d",
	}

	filter "action:vs*"
		require('vstudio')
        premake.override(premake.vstudio.vc2010,"propertyGroup",
            function(base, cfg, context)
                base(cfg, context)

                if context == "Globals" then --NOTE(yarik): If you wanna understand this, then open .vcxproj of this project
                    premake.w('<DateTime>$([System.DateTime]::Now.ToString("yyyyMMdd_HHmmss"))</DateTime>')
                end
            end)

        symbolspath "$(OutDir)$(TargetName)_$(DateTime).pdb" --NOTE(yarik): Internal path for VS project (.vcxproj) config

	filter {}