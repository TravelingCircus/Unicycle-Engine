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
		"../Common",
		"../Game",
	}

	libdirs {
		outputdir .. "/bin",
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

	local llamaDirName = ""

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

			llamaDirName = ""

			local pfile = io.popen('dir "../Vendored" /B /AD')
			for filename in pfile:lines() do
				if filename:sub(1, #"llama.cpp") == "llama.cpp" then
					llamaDirName = filename
					print("Found "..llamaDirName.." at Scr/Vendored")
					break
				end
			end
			pfile:close()

			if #llamaDirName > 0 then
		        local llamaSourceDir = "../Vendored/" .. llamaDirName
		        local llamaBuildDir = llamaSourceDir .. "/build"

		        if not os.isdir(llamaBuildDir) then
		            print("Building llama.cpp at " .. llamaBuildDir)

					-- Use -DGGML_VULKAN=ON to build Vulkan backend
		            local llamaOptions =
		            --'-DGGML_VULKAN=ON ' ..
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
		    else
		    	print("Can't find llama.cpp folder. Skipping...")
	        end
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

	if #llamaDirName > 0 then

		local llamaPath = "../Vendored/" .. llamaDirName

		externalincludedirs {
			llamaPath.."/include",
			llamaPath.."/common",
			llamaPath.."/ggml/include",
		}

		libdirs {
			-- LLM Static/Import Libs
			llamaPath.."/build/ggml/src/Release",
			llamaPath.."/build/ggml/src/Release",
			llamaPath.."/build/ggml/src/Release",
			llamaPath.."/build/common/Release",
			llamaPath.."/build/src/Release",
		}

        -- Copy LLM DLLs
        postbuildcommands {
            "{COPYFILE} %[%{wks.location}/Src/Vendored/"..llamaDirName.."/build/bin/Release/ggml-base.dll] %[%{cfg.targetdir}]",
            "{COPYFILE} %[%{wks.location}/Src/Vendored/"..llamaDirName.."/build/bin/Release/ggml-cpu.dll] %[%{cfg.targetdir}]",
            --"{COPYFILE} %[%{wks.location}/Src/Vendored/"..llamaDirName.."/build/bin/Release/ggml-vulkan.dll] %[%{cfg.targetdir}]",
            "{COPYFILE} %[%{wks.location}/Src/Vendored/"..llamaDirName.."/build/bin/Release/ggml.dll] %[%{cfg.targetdir}]",
            "{COPYFILE} %[%{wks.location}/Src/Vendored/"..llamaDirName.."/build/bin/Release/llama-common.dll] %[%{cfg.targetdir}]",
            "{COPYFILE} %[%{wks.location}/Src/Vendored/"..llamaDirName.."/build/bin/Release/llama.dll] %[%{cfg.targetdir}]",
        }
	end