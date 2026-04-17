// Copyright 2026. All Rights Reserved.

#include "MVRStageSetupComponent.h"
#include "MVRDMXFixtureComponent.h"

// DMX includes
#include "Game/DMXComponent.h"
#include "Library/DMXLibrary.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"

// Engine
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"


UMVRStageSetupComponent::UMVRStageSetupComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}


void UMVRStageSetupComponent::SetupAllFixtures()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		UE_LOG(LogTemp, Error, TEXT("MVRStageSetup: No World context"));
		return;
	}

	if (!DMXLibrary)
	{
		UE_LOG(LogTemp, Error,
			TEXT("MVRStageSetup: No DMX Library assigned. Import your MVR file first."));
		return;
	}

	// ---- Gather all fixture patches from the DMX Library ----
	TArray<UDMXEntityFixturePatch*> Patches;
	DMXLibrary->ForEachEntityOfType<UDMXEntityFixturePatch>(
		[&Patches](UDMXEntityFixturePatch* Patch)
		{
			Patches.Add(Patch);
		});

	UE_LOG(LogTemp, Log, TEXT("MVRStageSetup: Found %d fixture patches in DMX Library"),
		Patches.Num());

	// ---- Gather all actors in the level ----
	TArray<AActor*> AllActors;
	UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(), AllActors);

	int32 SetupCount = 0;

	// ---- Try to match each patch to an actor by name ----
	for (UDMXEntityFixturePatch* Patch : Patches)
	{
		if (!Patch) continue;

		const FString PatchName = Patch->Name;

		// Try to find an actor whose name contains the patch/fixture name
		AActor* MatchedActor = nullptr;
		for (AActor* Actor : AllActors)
		{
			if (!Actor) continue;

			const FString ActorName  = Actor->GetName();
#if WITH_EDITOR
			const FString ActorLabel = Actor->GetActorLabel();
#else
			const FString ActorLabel = ActorName;
#endif

			// Match by: actor name contains patch name, OR patch name contains actor name
			if (ActorName.Contains(PatchName, ESearchCase::IgnoreCase) ||
				ActorLabel.Contains(PatchName, ESearchCase::IgnoreCase) ||
				PatchName.Contains(ActorName,  ESearchCase::IgnoreCase) ||
				PatchName.Contains(ActorLabel, ESearchCase::IgnoreCase))
			{
				MatchedActor = Actor;
				break;
			}
		}

		if (!MatchedActor)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("MVRStageSetup: No matching actor found for patch '%s'"),
				*PatchName);
			continue;
		}

		UE_LOG(LogTemp, Log,
			TEXT("MVRStageSetup: Matched patch '%s' -> actor '%s'"),
			*PatchName, *MatchedActor->GetName());

		// ---- Add DMXComponent if missing ----
		UDMXComponent* DMXComp = MatchedActor->FindComponentByClass<UDMXComponent>();
		if (!DMXComp)
		{
			DMXComp = NewObject<UDMXComponent>(MatchedActor, TEXT("DMXComponent"));
			DMXComp->RegisterComponent();
			MatchedActor->AddInstanceComponent(DMXComp);
			UE_LOG(LogTemp, Log, TEXT("  -> Added DMXComponent"));
		}

		// Assign the fixture patch
		DMXComp->SetFixturePatch(Patch);
		UE_LOG(LogTemp, Log, TEXT("  -> Assigned patch '%s' (Universe %d, Address %d)"),
			*PatchName,
			Patch->GetUniverseID(),
			Patch->GetStartingChannel());

		// ---- Add MVRDMXFixtureComponent if missing ----
		UMVRDMXFixtureComponent* FixtureComp =
			MatchedActor->FindComponentByClass<UMVRDMXFixtureComponent>();
		if (!FixtureComp)
		{
			FixtureComp = NewObject<UMVRDMXFixtureComponent>(
				MatchedActor, TEXT("MVRFixtureComponent"));
			FixtureComp->RegisterComponent();
			MatchedActor->AddInstanceComponent(FixtureComp);
			UE_LOG(LogTemp, Log, TEXT("  -> Added MVRDMXFixtureComponent"));
		}

		SetupCount++;
	}

	UE_LOG(LogTemp, Log,
		TEXT("MVRStageSetup: Setup complete — %d / %d patches matched to actors"),
		SetupCount, Patches.Num());
}


void UMVRStageSetupComponent::ClearAllFixtures()
{
	UWorld* World = GetWorld();
	if (!World) return;

	TArray<AActor*> AllActors;
	UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(), AllActors);

	int32 Cleared = 0;
	for (AActor* Actor : AllActors)
	{
		if (!Actor) continue;

		// Remove MVRDMXFixtureComponent
		UMVRDMXFixtureComponent* FC =
			Actor->FindComponentByClass<UMVRDMXFixtureComponent>();
		if (FC)
		{
			FC->DestroyComponent();
			Cleared++;
		}
	}

	UE_LOG(LogTemp, Log,
		TEXT("MVRStageSetup: Cleared fixture components from %d actors"), Cleared);
}


void UMVRStageSetupComponent::DebugPrintMatching()
{
	UWorld* World = GetWorld();
	if (!World) return;

	UE_LOG(LogTemp, Log, TEXT("========== MVR Stage Debug =========="));

	// Print patches
	if (DMXLibrary)
	{
		TArray<UDMXEntityFixturePatch*> Patches;
		DMXLibrary->ForEachEntityOfType<UDMXEntityFixturePatch>(
			[&Patches](UDMXEntityFixturePatch* P) { Patches.Add(P); });

		UE_LOG(LogTemp, Log, TEXT("DMX Library Patches (%d):"), Patches.Num());
		for (const UDMXEntityFixturePatch* P : Patches)
		{
			UE_LOG(LogTemp, Log, TEXT("  [U%d Ch%d] %s"),
				P->GetUniverseID(), P->GetStartingChannel(), *P->Name);
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("No DMX Library assigned."));
	}

	// Print actors
	TArray<AActor*> AllActors;
	UGameplayStatics::GetAllActorsOfClass(World, AActor::StaticClass(), AllActors);

	UE_LOG(LogTemp, Log, TEXT("Level Actors (%d):"), AllActors.Num());
	for (const AActor* A : AllActors)
	{
		if (!A) continue;
		const bool bHasDMX = A->FindComponentByClass<UDMXComponent>() != nullptr;
		const bool bHasMVR = A->FindComponentByClass<UMVRDMXFixtureComponent>() != nullptr;
		UE_LOG(LogTemp, Log, TEXT("  %s%s  (%s)"),
			bHasDMX ? TEXT("[DMX] ") : TEXT(""),
			bHasMVR ? TEXT("[MVR] ") : TEXT(""),
			*A->GetName());
	}

	UE_LOG(LogTemp, Log, TEXT("========================================"));
}
