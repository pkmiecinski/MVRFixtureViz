// NDI SDK third-party module for MVRFixtureViz.
// Links against the NDI Advanced SDK for Apple (libndi_advanced.dylib).
// The dylib is loaded dynamically at runtime via FPlatformProcess::GetDllHandle.

using System.IO;
using UnrealBuildTool;

public class NDISDK : ModuleRules
{
	public NDISDK(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			string IncludePath = Path.Combine(ModuleDirectory, "Include");
			PublicIncludePaths.Add(IncludePath);

			// We use dynamic loading (FPlatformProcess::GetDllHandle) at runtime,
			// so no link-time dependency. Just define the enable flag.
			PublicDefinitions.Add("NDI_SDK_ENABLED=1");
		}
	}
}
