if has_config("audio") and has_config("physics3d") and has_config("physics2d") and has_config("widgets") then
	target("Tut00_EmptyProject")
		add_packages("entt")
		add_defines("NAZARA_ENTT")
		add_deps("NazaraAudio", "NazaraGraphics", "NazaraNetwork", "NazaraPhysics2D", "NazaraPhysics3D", "NazaraRenderer", "NazaraTextRenderer", "NazaraWidgets")
		add_files("main.cpp")
end