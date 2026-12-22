// Core headers first on purpose: they must not pull in Windows before CommonLib.
#include <render/Async.h>
#include <render/Device.h>
#ifdef WITH_IMAGES
#	include <render/Save.h>
#endif

#include <RE/Skyrim.h>
