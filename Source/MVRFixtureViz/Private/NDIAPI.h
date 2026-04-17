// Copyright 2026. All Rights Reserved.
//
// Wrapper for NDI SDK headers. On Mac, types are available at compile time;
// the actual library (libndi_advanced.dylib) is loaded at runtime via
// FPlatformProcess::GetDllHandle.

#pragma once

#include "CoreMinimal.h"

#if PLATFORM_MAC

// Suppress warnings from NDI headers
THIRD_PARTY_INCLUDES_START
#include <Processing.NDI.Lib.h>
THIRD_PARTY_INCLUDES_END

// Function pointer type for the entry point we load at runtime
typedef const NDIlib_v5* (*NDIlib_v5_load_fn)(void);

#endif // PLATFORM_MAC
