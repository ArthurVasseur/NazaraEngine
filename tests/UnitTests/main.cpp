#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>

#include <Nazara/Core/Core.hpp>
#include <Nazara/Core/Modules.hpp>

#ifdef NAZARA_UNITTESTS_AUDIO
#include <Nazara/Audio/Audio.hpp>
#endif

#ifdef NAZARA_UNITTESTS_NETWORK
#include <Nazara/Network/Network.hpp>
#endif

#ifdef NAZARA_UNITTESTS_PHYSICS2D
#include <Nazara/Physics2D/Physics2D.hpp>
#endif

#ifdef NAZARA_UNITTESTS_TEXTRENDERER
#include <Nazara/TextRenderer/TextRenderer.hpp>
#endif

int main(int argc, char* argv[])
{
#ifdef NAZARA_UNITTESTS_AUDIO
	Nz::Audio::Config audioConfig{ .noAudio = true };
#endif

	Nz::Modules<
#ifdef NAZARA_UNITTESTS_AUDIO
		Nz::Audio,
#endif
#ifdef NAZARA_UNITTESTS_NETWORK
		Nz::Network,
#endif
#ifdef NAZARA_UNITTESTS_PHYSICS2D
		Nz::Physics2D,
#endif
#ifdef NAZARA_UNITTESTS_TEXTRENDERER
		Nz::TextRenderer,
#endif
		Nz::Core
	> nazaza{
#ifdef NAZARA_UNITTESTS_AUDIO
		audioConfig
#endif
	};

	return Catch::Session().run(argc, argv);
}
