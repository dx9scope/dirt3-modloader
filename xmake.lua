set_project("DiRT3Modloader")
set_version("1.0.0")

add_rules("mode.debug", "mode.release")

-- Set target platform and architecture (32-bit x86 Windows)
set_plat("windows")
set_arch("x86")
set_languages("c++20")

-- Add packages via xrepo
add_requires("minhook")

-- Target Steam Game Directory
local steam_game_dir = "D:/SteamLibrary/steamapps/common/DiRT 3 Complete Edition"

target("dinput8")
    set_kind("shared")
    set_filename("dinput8.dll")

    add_packages("minhook")

    -- Include directories
    add_includedirs("src", "src/core", "src/modules", "src/api")

    -- Source files
    add_files("src/core/**.cpp")
    add_files("src/modules/**.cpp")

    -- Windows system libraries
    add_syslinks("user32", "shell32", "shlwapi", "gdi32")

    -- Export DirectInput8Create without MSVC name mangling
    add_files("exports.def")

    -- Build configurations
    if is_mode("release") then
        set_optimize("fastest")
        set_symbols("debug")
    else
        set_symbols("debug")
        set_optimize("none")
    end

    -- Automatically deploy to Steam DiRT 3 directory after every build
    after_build(function (target)
        if os.isdir(steam_game_dir) then
            local target_dll = target:targetfile()
            local target_pdb = target:symbolfile()
            
            os.cp(target_dll, path.join(steam_game_dir, "dinput8.dll"))
            if target_pdb and os.isfile(target_pdb) then
                os.cp(target_pdb, path.join(steam_game_dir, "dinput8.pdb"))
            end
            
            -- Ensure mods/ directory exists in game folder
            local mods_dir = path.join(steam_game_dir, "mods")
            if not os.isdir(mods_dir) then
                os.mkdir(mods_dir)
            end
            
            cprint("${bright green}[Modloader] Successfully deployed dinput8.dll to Steam: %s", steam_game_dir)
        else
            cprint("${yellow}[Modloader] Steam directory not found: %s", steam_game_dir)
        end
    end)

target("script_bridge")
    set_kind("shared")
    set_filename("script_bridge.dll")

    add_includedirs("src/api")
    add_files("plugins/script_bridge/script_bridge.cpp")
    add_syslinks("user32")

    if is_mode("release") then
        set_optimize("fastest")
        set_symbols("debug")
    else
        set_symbols("debug")
        set_optimize("none")
    end

    after_build(function (target)
        if os.isdir(steam_game_dir) then
            local mods_dir = path.join(steam_game_dir, "mods")
            if not os.isdir(mods_dir) then
                os.mkdir(mods_dir)
            end
            os.cp(target:targetfile(), path.join(mods_dir, "script_bridge.dll"))
            local target_pdb = target:symbolfile()
            if target_pdb and os.isfile(target_pdb) then
                os.cp(target_pdb, path.join(mods_dir, "script_bridge.pdb"))
            end
            local ini_file = "plugins/script_bridge/script_bridge.ini"
            local ini_dst = path.join(mods_dir, "script_bridge.ini")
            if os.isfile(ini_file) and not os.isfile(ini_dst) then
                os.cp(ini_file, ini_dst)
            end
            local dotnet_dst = path.join(mods_dir, "dotnet")
            if not os.isdir(dotnet_dst) then
                os.mkdir(dotnet_dst)
            end
            local loose_src_dst = path.join(dotnet_dst, "src")
            if not os.isdir(loose_src_dst) then
                os.mkdir(loose_src_dst)
            end
            local host_bin = "dotnet/D3ML.Host/bin/Release/net9.0"
            if os.isdir(host_bin) then
                os.cp(path.join(host_bin, "*.exe"), dotnet_dst)
                os.cp(path.join(host_bin, "*.dll"), dotnet_dst)
                os.cp(path.join(host_bin, "*.json"), dotnet_dst)
            end
            local mods_src = "dotnet/D3ML.Mods"
            if os.isdir(mods_src) then
                os.cp(path.join(mods_src, "*.cs"), loose_src_dst)
            end
            cprint("${bright green}[ScriptBridge] Successfully deployed script_bridge.dll to %s", mods_dir)
        end
    end)



