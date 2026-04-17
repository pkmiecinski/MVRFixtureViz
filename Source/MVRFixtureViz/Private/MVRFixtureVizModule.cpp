// Copyright 2026. All Rights Reserved.

#include "MVRFixtureVizModule.h"

#define LOCTEXT_NAMESPACE "FMVRFixtureVizModule"

void FMVRFixtureVizModule::StartupModule()
{
	UE_LOG(LogTemp, Log, TEXT("MVRFixtureViz: Module loaded (v1.5.0)"));
#if PLATFORM_MAC
	UE_LOG(LogTemp, Log, TEXT("MVRFixtureViz: NDI receiver support enabled (macOS)"));
#endif
}

void FMVRFixtureVizModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FMVRFixtureVizModule, MVRFixtureViz)
