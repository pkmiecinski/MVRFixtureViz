// Copyright 2026. All Rights Reserved.

using UnrealBuildTool;

public class MVRFixtureViz : ModuleRules
{
	public MVRFixtureViz(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			// DMX modules — if "DMXRuntime" fails to resolve, try "DMXEngine" instead
			"DMXRuntime",
			"DMXProtocol"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"RenderCore",
			"RHI"
		});

		// NDI support via third-party headers (dynamic loading at runtime)
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PrivateDependencyModuleNames.Add("NDISDK");
		}
	}
}
