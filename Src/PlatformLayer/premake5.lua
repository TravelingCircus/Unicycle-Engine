project "PlatformLayer"
	kind "ConsoleApp"
	language "C++"

	BIN_NAME = "PlatformLayer"
	filename(BIN_NAME)

	targetdir (outputdir .. "/bin")
	objdir    (outputdir .. "/obj/%{prj.name}")

    files {
        "./**.h",
		"./**.c",
		"./**.hpp",
		"./**.cpp",
    }

    defines {
    	"LLAMA_SHARED",
    }

	filter "system:windows"
		systemversion "latest"
		cppdialect "C++17"
	    files {
        	"./res/app.rc",
        	"./res/app.ico"
    	}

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

	VULKAN_SDK = os.getenv("VULKAN_SDK")

	filter "system:windows"
		libdirs {
			"%{VULKAN_SDK}/Lib/",
			"../Vendored/sdl3/lib/x64"
		}

		links {
			"vulkan-1"
		}

		defines {
			"BIN_NAME=\"" .. BIN_NAME .. ".exe\""
		}

	    do -- LLM Stuff. do|end are for scopes in Lua, instead of {|}
	        local llamaSourceDir = "../Vendored/llama.cpp"
	        local llamaBuildDir = llamaSourceDir .. "/build"

	        if not os.isdir(llamaBuildDir) then
	            print("Building llama.cpp at " .. llamaBuildDir)

				-- Use -DGGML_VULKAN=ON to build Vulkan backend
	            local llamaOptions =
	            '-DGGML_VULKAN=ON ' ..
	            '-DLLAMA_LLGUIDANCE=ON ' ..
	            '-DLLAMA_BUILD_TESTS=OFF ' ..
	            '-DLLAMA_BUILD_EXAMPLES=OFF ' ..
	            '-DLLAMA_BUILD_TOOLS=OFF ' ..
	            '-DLLAMA_BUILD_UI=OFF ' ..
	            '-DLLAMA_BUILD_APP=OFF ' ..
	            '-DLLAMA_BUILD_SERVER=OFF '

	            os.execute('cmake -S ' .. llamaSourceDir .. ' -B ' .. llamaBuildDir .. ' ' .. llamaOptions)
	            os.execute('cmake --build ' .. llamaBuildDir .. ' --config Release -j 8')
	        end

	        -- Copy LLM DLLs
	        postbuildcommands {
	            "{COPYFILE} %[%{wks.location}/Src/Vendored/llama.cpp/build/bin/Release/ggml-base.dll] %[%{cfg.targetdir}]",
	            "{COPYFILE} %[%{wks.location}/Src/Vendored/llama.cpp/build/bin/Release/ggml-cpu.dll] %[%{cfg.targetdir}]",
	            "{COPYFILE} %[%{wks.location}/Src/Vendored/llama.cpp/build/bin/Release/ggml-vulkan.dll] %[%{cfg.targetdir}]",
	            "{COPYFILE} %[%{wks.location}/Src/Vendored/llama.cpp/build/bin/Release/ggml.dll] %[%{cfg.targetdir}]",
	            "{COPYFILE} %[%{wks.location}/Src/Vendored/llama.cpp/build/bin/Release/llama-common.dll] %[%{cfg.targetdir}]",
	            "{COPYFILE} %[%{wks.location}/Src/Vendored/llama.cpp/build/bin/Release/llama.dll] %[%{cfg.targetdir}]",
	        }
	    end

	filter "system:linux"
		libdirs {
			"%{VULKAN_SDK}/lib/",
		}

		links {
			"vulkan"
		}

		defines {
			"BIN_NAME=\"" .. BIN_NAME .. "\""
		}

	filter {}

	externalincludedirs {
		"%{VULKAN_SDK}/Include/",
		"../Vendored/glm/glm",
		"../Vendored/imgui",
		"../Vendored/imgui-node-editor",
		"../Vendored/Recast/Include",
		"../Vendored/Detour/Include",
		"../Vendored/sdl3/include",
		"../Vendored/single_headers",
		"../Vendored/bc7enc",
		"../Vendored/reactphysics3d/include",
		"../Vendored/llama.cpp/include",
		"../Vendored/llama.cpp/common",
		"../Vendored/llama.cpp/ggml/include",
		"../Common",
		"../Game",
	}

	libdirs {
		outputdir .. "/bin",

		-- LLM Static/Import Libs
		"../Vendored/llama.cpp/build/ggml/src/Release",
		"../Vendored/llama.cpp/build/ggml/src/Release",
		"../Vendored/llama.cpp/build/ggml/src/Release",
		"../Vendored/llama.cpp/build/common/Release",
		"../Vendored/llama.cpp/build/src/Release",
	}

	links {
		"Common",
		"Recast",
		"Detour",
		"ImGui",
		"imgui-node-editor",
		"SDL3",
		"reactphysics3d",

		-- LLM Static/Import Libs
		"ggml-base",
		"ggml-cpu",
		"ggml",
		"llama-common",
		"llama",
	}