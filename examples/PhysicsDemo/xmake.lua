if has_config("physics3d") and has_config("graphics") then
	target("PhysicsDemo")
		add_deps("NazaraGraphics", "NazaraPhysics3D")
		add_packages("entt")
		add_files("main.cpp")
		add_defines("NAZARA_ENTT")

		if is_plat("wasm") then
			add_ldflags("--preload-file assets/", { force = true })
		end
end
