// Copyright 2026. All Rights Reserved.
//
// UMVRDMXFixtureComponent - DMX fixture visualiser for MVR/GDTF actors.
//
// Built for multi-zone, multi-pixel fixtures like the ACME DOTLINE360.
// The DOTLINE has:
//   - 1 tilt motor for the whole head (ch 1-2, 16-bit)
//   - 2 zoom zones: Array 1 (ch 4, pixels 1-6) and Array 2 (ch 5, pixels 7-12)
//   - 12 individually-addressable RGBW pixels (ch 9-56, 4 ch each)
//   - Master dimmer (ch 6-7, 16-bit), shutter (ch 8)
//
// Discovers existing SpotLights and materials from the Datasmith import,
// maps them to pixel indices, and drives them via DMX.
//
// Tilt axis is configurable (Roll for bar-style fixtures like DOTLINE).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MVRDMXFixtureComponent.generated.h"

// Forward declarations - full headers in .cpp
class UDMXComponent;
class UDMXEntityFixturePatch;
struct FDMXNormalizedAttributeValueMap;
class USpotLightComponent;
class UPointLightComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class FDMXInputPort;

// =========================================================================

/** Which rotation axis to use for tilt. */
UENUM(BlueprintType)
enum class EMVRTiltAxis : uint8
{
	/** Auto-detect from fixture hierarchy (default: Roll for bars) */
	Auto    UMETA(DisplayName = "Auto"),
	/** Rotation around Y axis (nose up/down) */
	Pitch   UMETA(DisplayName = "Pitch"),
	/** Rotation around X axis (lean left/right, typical for LED bars) */
	Roll    UMETA(DisplayName = "Roll"),
	/** Rotation around Z axis */
	Yaw     UMETA(DisplayName = "Yaw"),
};

// =========================================================================

/**
 * Runtime state for a single pixel/cell in a multi-pixel fixture.
 */
USTRUCT()
struct FMVRPixelState
{
	GENERATED_BODY()

	/** SpotLight for this pixel (found from import or created at runtime) */
	UPROPERTY()
	TObjectPtr<USpotLightComponent> Light = nullptr;

	/** The mesh component this pixel lives on (e.g. Beam_Pixel_N cylinder) */
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Mesh = nullptr;

	/** Dynamic materials on mesh faces belonging to this pixel */
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

	/** Which zone (0-based) this pixel belongs to. 0 = Array 1, 1 = Array 2 */
	int32 ZoneIndex = 0;

	/** Current RGBW-mixed linear colour */
	FLinearColor CurrentColor = FLinearColor::Black;
};

// =========================================================================

/**
 * A zoom zone groups pixels that share a zoom channel.
 * ACME DOTLINE has 2 zones: Array 1 (pixels 0-5) and Array 2 (pixels 6-11).
 */
USTRUCT()
struct FMVRZoneState
{
	GENERATED_BODY()

	/** Scene component for this zone (Array_1, Array_2, etc.) */
	UPROPERTY()
	TObjectPtr<USceneComponent> ZoneComponent = nullptr;

	/** Pixel indices belonging to this zone */
	TArray<int32> PixelIndices;

	/** Current zoom value (0..1 normalised) */
	float CurrentZoom = 0.5f;
};

// =========================================================================

UCLASS(ClassGroup = (DMX), meta = (BlueprintSpawnableComponent, DisplayName = "MVR DMX Fixture"))
class MVRFIXTUREVIZ_API UMVRDMXFixtureComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMVRDMXFixtureComponent();

	// =====================================================================
	// Setup
	// =====================================================================

	/** Auto-discover sub-components (lights, meshes, DMX) at BeginPlay */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Setup")
	bool bAutoDiscoverComponents = true;

	/** Create SpotLights at BeginPlay if none exist on the actor */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Setup")
	bool bCreateLightsIfMissing = true;

	/** Substrings matching emissive/light-emitting mesh component names.
	 *  Also used to find per-pixel meshes (Beam_Pixel_N). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Setup")
	TArray<FString> EmissiveMeshNameFilters;

	/** Substrings matching pan (yoke/base) component names */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Setup")
	TArray<FString> PanComponentNameFilters;

	/** Substrings matching tilt (head) component names */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Setup")
	TArray<FString> TiltComponentNameFilters;

	/** Substrings matching zone/array component names (e.g. "array") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Setup")
	TArray<FString> ZoneComponentNameFilters;

	// =====================================================================
	// Physical light parameters
	// =====================================================================

	/** Peak intensity per pixel at full Dimmer + full RGBW (Lumens).
	 *  ACME Dotline TB-1230 QW: ~500 lm per pixel (from GDTF). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Light", meta = (ClampMin = "0"))
	float MaxLightIntensityPerPixel = 5000.f;

	/** Emissive multiplier on mesh materials at Dimmer=100% (glow strength) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Light", meta = (ClampMin = "0"))
	float MaxEmissiveIntensity = 50.f;

	/** Narrowest beam half-angle (Zoom = 0%).  DOTLINE: ~3.7° */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Light", meta = (ClampMin = "0.1", ClampMax = "90"))
	float MinBeamAngle = 3.7f;

	/** Widest beam half-angle (Zoom = 100%).  DOTLINE: ~35° */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Light", meta = (ClampMin = "0.1", ClampMax = "90"))
	float MaxBeamAngle = 35.f;

	/** Attenuation radius in cm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Light", meta = (ClampMin = "100"))
	float LightAttenuationRadius = 5000.f;

	// =====================================================================
	// Pixel / Raw DMX
	// =====================================================================

	/** First DMX channel (1-based, within fixture) where pixel color data starts.
	 *  0 = auto-detect from fixture type matrix config or fixture functions.
	 *  For DOTLINE: 9 (ch9 = first pixel Red). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Pixels", meta = (ClampMin = "0"))
	int32 PixelDataStartChannel = 0;

	/** Number of DMX channels per pixel. 4 = RGBW, 3 = RGB. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Pixels", meta = (ClampMin = "1", ClampMax = "8"))
	int32 ChannelsPerPixel = 4;

	/** Override pixel count (0 = auto-detect from fixture type or mesh names). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Pixels", meta = (ClampMin = "0"))
	int32 OverridePixelCount = 0;

	// =====================================================================
	// Rotation parameters
	// =====================================================================

	/** Total pan range in degrees (540 = +/-270) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Rotation")
	float PanRange = 540.f;

	/** Total tilt range in degrees (270 = +/-135).  DOTLINE360: 360° */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Rotation")
	float TiltRange = 360.f;

	/** Which rotation axis to use for tilt.
	 *  Auto = Roll for bar-style fixtures, Pitch otherwise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Rotation")
	EMVRTiltAxis TiltAxis = EMVRTiltAxis::Auto;

	// =====================================================================
	// Component references  (auto-discovered or set in Details panel)
	// =====================================================================

	/** The UDMXComponent on this actor - provides the Fixture Patch binding */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|References")
	TObjectPtr<UDMXComponent> DMXComponent;

	/** Mesh components whose materials emit light */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|References")
	TArray<TObjectPtr<UStaticMeshComponent>> EmissiveMeshes;

	/** Component to rotate for Pan (Yaw) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|References")
	TObjectPtr<USceneComponent> PanTarget;

	/** Component to rotate for Tilt.
	 *  Falls back to root component if no named target is found. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|References")
	TObjectPtr<USceneComponent> TiltTarget;

	// =====================================================================
	// Debug
	// =====================================================================

	/** Print DMX state to Output Log periodically */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Debug")
	bool bDebugLogDMX = false;

	/** Seconds between debug log prints */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MVR Fixture|Debug",
		meta = (ClampMin = "0", EditCondition = "bDebugLogDMX"))
	float DebugLogInterval = 1.0f;

	// =====================================================================
	// State  (read-only, visible in Details for debugging)
	// =====================================================================

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MVR Fixture|State")
	float CurrentDimmer = 0.f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MVR Fixture|State")
	float CurrentPan = 0.f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MVR Fixture|State")
	float CurrentTilt = 0.f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MVR Fixture|State")
	int32 DetectedPixelCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MVR Fixture|State")
	int32 DetectedZoneCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MVR Fixture|State")
	bool bIsMatrixFixture = false;

	/** True when per-pixel colors are read from raw DMX bytes (fallback from matrix) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MVR Fixture|State")
	bool bUseRawDMXForPixels = false;

	/** Resolved first pixel channel (1-based within fixture) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MVR Fixture|State")
	int32 ResolvedPixelStartChannel = 0;

	// =====================================================================
	// Blueprint API
	// =====================================================================

	/** Manually supply normalised DMX values (0-1). Keys = UE attribute names. */
	UFUNCTION(BlueprintCallable, Category = "MVR Fixture")
	void ApplyNormalizedDMXValues(const TMap<FName, float>& NormalizedValues);

	/** Force re-discovery of sub-components + pixel layout */
	UFUNCTION(BlueprintCallable, Category = "MVR Fixture")
	void RediscoverComponents();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

private:
	// Discovery
	void DiscoverComponents();
	void DiscoverExistingLights();
	void DiscoverZoneComponents();
	void DetectPixelLayout();
	void CreatePixelLights();
	void SetupDynamicMaterials();
	void AssignPixelsToZones();
	EMVRTiltAxis DetectTiltAxis() const;

	// DMX reception
	void PollDMXAndApply();
	void ReadRawPixelColors();

	UFUNCTION()
	void OnFixturePatchReceivedDMX(UDMXEntityFixturePatch* FixturePatch,
	                               const FDMXNormalizedAttributeValueMap& NormalizedValuePerAttribute);
	void BindDMXComponentDelegate();
	void UnbindDMXComponentDelegate();

	// Per-attribute applicators
	void ApplyDimmer(float NormalizedValue);
	void ApplyPixelRGBW(int32 PixelIndex, float R, float G, float B, float W);
	void ApplyPan(float NormalizedValue);
	void ApplyTilt(float NormalizedValue);
	void ApplyZoneZoom(int32 ZoneIndex, float NormalizedValue);
	void ApplyShutter(float NormalizedValue, float DeltaTime);
	void UpdateAllPixelVisuals();

	/** Lookup helper - returns DefaultValue when key is absent */
	static float GetAttr(const TMap<FName, float>& Map, const FName& Key, float DefaultValue = -1.f);

	/** Try multiple naming conventions for an attribute: "Name", "Name N", "Name_N" */
	static float GetSuffixedAttr(const TMap<FName, float>& Map, const FName& BaseName, int32 Index, float DefaultValue = -1.f);

	/** Parse pixel index from a component or material name like "Beam_Pixel_7_001" -> 6 (0-based) */
	static int32 ParsePixelIndex(const FString& Name);

	// Per-pixel state
	UPROPERTY()
	TArray<FMVRPixelState> Pixels;

	// Per-zone state
	UPROPERTY()
	TArray<FMVRZoneState> Zones;

	// Shutter / strobe
	float ShutterAccumulator = 0.f;
	bool  bStrobeOpen = true;

	// Resolved tilt axis (populated in BeginPlay from TiltAxis + auto-detect)
	EMVRTiltAxis ResolvedTiltAxis = EMVRTiltAxis::Roll;

	// Tilt baseline (so DMX tilt is additive to the import-time rotation)
	FRotator InitialTiltRotation = FRotator::ZeroRotator;
	FRotator InitialPanRotation  = FRotator::ZeroRotator;

	// Debug internals
	float DebugLogTimer = 0.f;
	bool  bDelegateReceived = false;
	int32 DebugTickCount = 0;

	// Cached attribute FNames (avoid per-tick construction)
	static const FName AttrDimmer;
	static const FName AttrRed;
	static const FName AttrGreen;
	static const FName AttrBlue;
	static const FName AttrWhite;
	static const FName AttrAmber;
	static const FName AttrPan;
	static const FName AttrTilt;
	static const FName AttrZoom;
	static const FName AttrShutter;
	static const FName AttrFocus;
};
