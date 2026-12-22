// The usual order in a plugin: CommonLib comes first, through the precompiled header.
#include <RE/Skyrim.h>

#include <render/Async.h>
#include <render/Device.h>
#ifdef WITH_IMAGES
#	include <render/Save.h>
#endif
