// Core headers first on purpose: they must not pull in Windows before CommonLib.
#include <render/Async.h>
#include <render/Device.h>
#ifdef WITH_IMAGES
#	include <render/Save.h>
#endif

#include <render/game/Capture.h>

#include <RE/Skyrim.h>

// The device converts without a cast.
auto MakeRenderer() { return render::Renderer::Create(render::game::Device()); }
