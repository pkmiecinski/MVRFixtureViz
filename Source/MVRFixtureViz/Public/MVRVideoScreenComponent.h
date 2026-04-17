// Copyright 2026. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "MVRVideoScreenComponent.generated.h"

class UNDIReceiverComponent;
class UMaterialInstanceDynamic;

/**
 * Spawns a flat screen plane with configurable dimensions and material.
 * Attach to any actor, set ScreenWidth/ScreenHeight, assign a material
 * (e.g. NDI media material), and position in the editor.
 *
 * Usage:
 *   1. Add this component to an actor
 *   2. Set ScreenWidthMM / ScreenHeightMM for physical size
 *   3. Assign ScreenMaterial (media texture material, test pattern, etc.)
 *   4. Position the actor on the back wall
 */
UCLASS(ClassGroup=(VirtualProduction), meta=(BlueprintSpawnableComponent),
       HideCategories=(Collision, Physics, Navigation))
class MVRFIXTUREVIZ_API UMVRVideoScreenComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UMVRVideoScreenComponent();

	// ── Screen dimensions ────────────────────────────────────────

	/** Screen width in millimeters (default: 3840mm for 3840x1080 projection). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Screen",
	          meta = (ClampMin = "100.0", UIMin = "100.0"))
	float ScreenWidthMM = 3840.0f;

	/** Screen height in millimeters (default: 1080mm for 3840x1080 projection). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Screen",
	          meta = (ClampMin = "100.0", UIMin = "100.0"))
	float ScreenHeightMM = 1080.0f;

	// ── Material ─────────────────────────────────────────────────

	/** Material to display on the screen. Use a material with a MediaTexture
	 *  parameter for NDI/Spout/video playback. If None, creates a default
	 *  emissive white material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Screen")
	TObjectPtr<UMaterialInterface> ScreenMaterial;

	/** Emissive intensity multiplier (how bright the screen glows). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Screen",
	          meta = (ClampMin = "0.0", UIMin = "0.0", ClampMax = "100.0"))
	float EmissiveIntensity = 5.0f;

	// ── NDI Auto-Wire ────────────────────────────────────────────

	/** Name of the Texture parameter in ScreenMaterial that receives the NDI video.
	 *  Must match the TextureSampleParameter2D name in your material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NDI")
	FName NDITextureParameterName = TEXT("VideoTexture");

	// ── Runtime access ───────────────────────────────────────────

	/** The spawned mesh representing the screen plane. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Screen")
	TObjectPtr<UStaticMeshComponent> ScreenMesh;

	/** Update screen dimensions at runtime. Recreates the mesh scale. */
	UFUNCTION(BlueprintCallable, Category = "Screen")
	void UpdateScreenSize(float NewWidthMM, float NewHeightMM);

	/** Swap the screen material at runtime. */
	UFUNCTION(BlueprintCallable, Category = "Screen")
	void SetScreenMaterial(UMaterialInterface* NewMaterial);

protected:
	virtual void OnRegister() override;
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	void CreateScreenMesh();
	void ApplyMaterial();
	void ApplyScale();
	void UpdateNDITexture();

	UPROPERTY(Transient)
	TObjectPtr<UNDIReceiverComponent> CachedNDIReceiver;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> NDIDynamicMaterial;

	/** Tracks the last texture pointer so we only update MID when it changes. */
	UPROPERTY(Transient)
	TObjectPtr<UTexture> LastBoundTexture;
};
