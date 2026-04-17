// Copyright 2026. All Rights Reserved.
//
// UMVRStageSetupComponent — Editor-time utility component.
// Add to a single "Stage Manager" actor. Provides a button in Details panel
// that scans the level for Datasmith-imported actors, adds DMXComponent +
// MVRDMXFixtureComponent to each, and tries to match them with Fixture
// Patches from the DMX Library.
//
// This is an optional convenience helper. You can always set up fixtures
// manually instead.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MVRStageSetupComponent.generated.h"

class UDMXLibrary;


/**
 * Editor helper: scans the level and wires up DMX fixture patches to
 * Datasmith-imported actors. Attach this to an empty "StageManager" actor,
 * assign the DMX Library reference, and call SetupAllFixtures.
 */
UCLASS(ClassGroup = (DMX), meta = (BlueprintSpawnableComponent, DisplayName = "MVR Stage Setup"))
class MVRFIXTUREVIZ_API UMVRStageSetupComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMVRStageSetupComponent();

	/** The DMX Library that holds all fixture patches imported from the MVR file */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Stage Setup")
	TObjectPtr<UDMXLibrary> DMXLibrary;

	/**
	 * Attempts to match fixture patches in the DMX Library with actors in the
	 * current level by comparing fixture names. For each match:
	 *   - Adds a UDMXComponent (if missing) and assigns the patch.
	 *   - Adds a UMVRDMXFixtureComponent (if missing).
	 *
	 * Call this from the Blueprint editor or via the Details panel button.
	 * Works best after both Datasmith and MVR imports are complete.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "MVR Stage Setup")
	void SetupAllFixtures();

	/**
	 * Removes all MVRDMXFixtureComponents and DMXComponents that were
	 * added by SetupAllFixtures. Useful for re-importing.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "MVR Stage Setup")
	void ClearAllFixtures();

	/**
	 * Lists all fixture patches in the DMX Library and all actors in the
	 * level to the Output Log, for debugging matching issues.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "MVR Stage Setup")
	void DebugPrintMatching();
};
