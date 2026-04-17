// Copyright 2026. All Rights Reserved.
// Plugin v1.3 - Fix: Body/Pigtail stay stationary, only Head children tilt

#include "MVRDMXFixtureComponent.h"

// DMX includes
#include "Game/DMXComponent.h"
#include "Library/DMXEntityFixturePatch.h"
#include "Library/DMXEntityFixtureType.h"
#include "DMXAttribute.h"
#include "DMXTypes.h"

// DMX Protocol - for raw buffer reading
#include "IO/DMXInputPort.h"
#include "IO/DMXPortManager.h"
#include "DMXProtocolTypes.h"

// Engine includes
#include "Components/SpotLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Engine.h"
#include "GameFramework/Actor.h"

// =========================================================================
// Static attribute name cache
// =========================================================================
const FName UMVRDMXFixtureComponent::AttrDimmer  (TEXT("Dimmer"));
const FName UMVRDMXFixtureComponent::AttrRed     (TEXT("Red"));
const FName UMVRDMXFixtureComponent::AttrGreen   (TEXT("Green"));
const FName UMVRDMXFixtureComponent::AttrBlue    (TEXT("Blue"));
const FName UMVRDMXFixtureComponent::AttrWhite   (TEXT("White"));
const FName UMVRDMXFixtureComponent::AttrAmber   (TEXT("Amber"));
const FName UMVRDMXFixtureComponent::AttrPan     (TEXT("Pan"));
const FName UMVRDMXFixtureComponent::AttrTilt    (TEXT("Tilt"));
const FName UMVRDMXFixtureComponent::AttrZoom    (TEXT("Zoom"));
const FName UMVRDMXFixtureComponent::AttrShutter (TEXT("Shutter"));
const FName UMVRDMXFixtureComponent::AttrFocus   (TEXT("Focus")); 

// =========================================================================
// Constructor
// =========================================================================
UMVRDMXFixtureComponent::UMVRDMXFixtureComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	bTickInEditor = false;

	EmissiveMeshNameFilters = {
		TEXT("lens"), TEXT("led"), TEXT("light"),
		TEXT("beam"), TEXT("emitter"), TEXT("glass"), TEXT("diffuser"),
		TEXT("pixel")
	};
	PanComponentNameFilters  = { TEXT("yoke"), TEXT("base"), TEXT("pan") };
	TiltComponentNameFilters = { TEXT("head"), TEXT("tilt") };
	ZoneComponentNameFilters = { TEXT("array") }; 
}

// =========================================================================
// Lifecycle
// =========================================================================

void UMVRDMXFixtureComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bAutoDiscoverComponents)
	{
		DiscoverComponents();
	}

	DetectPixelLayout();
	DiscoverExistingLights();
	DiscoverZoneComponents();
	AssignPixelsToZones();

	if (bCreateLightsIfMissing)
	{
		CreatePixelLights();
	}

	SetupDynamicMaterials();
	BindDMXComponentDelegate();

	// Resolve tilt axis
	ResolvedTiltAxis = (TiltAxis == EMVRTiltAxis::Auto) ? DetectTiltAxis() : TiltAxis;

	// Start dark
	ApplyDimmer(0.f);

	// ---- Init log ----
	const FString OwnerName = GetOwner() ? GetOwner()->GetName() : TEXT("NULL");
	UE_LOG(LogTemp, Warning, TEXT("===== MVRFixture INIT [%s] ====="), *OwnerName);
	UE_LOG(LogTemp, Warning, TEXT("  DMXComponent:   %s"),
		DMXComponent ? *DMXComponent->GetName() : TEXT("NOT FOUND"));

	if (DMXComponent)
	{
		UDMXEntityFixturePatch* Patch = DMXComponent->GetFixturePatch();
		if (Patch)
		{
			UE_LOG(LogTemp, Warning, TEXT("  FixturePatch:   %s  (Universe %d, StartCh %d)"),
				*Patch->Name, Patch->GetUniverseID(), Patch->GetStartingChannel());
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("  FixturePatch:   NULL - assign a Fixture Patch on the DMXComponent!"));
		}
	}

	UE_LOG(LogTemp, Warning, TEXT("  bIsMatrix:      %s"), bIsMatrixFixture ? TEXT("YES") : TEXT("NO"));
	UE_LOG(LogTemp, Warning, TEXT("  bRawDMXPixels:  %s"), bUseRawDMXForPixels ? TEXT("YES") : TEXT("NO"));
	UE_LOG(LogTemp, Warning, TEXT("  PixelCount:     %d"), DetectedPixelCount);
	UE_LOG(LogTemp, Warning, TEXT("  PixelStartCh:   %d  (ChPerPixel=%d)"), ResolvedPixelStartChannel, ChannelsPerPixel);
	UE_LOG(LogTemp, Warning, TEXT("  ZoneCount:      %d"), DetectedZoneCount);
	UE_LOG(LogTemp, Warning, TEXT("  TiltAxis:       %s"),
		ResolvedTiltAxis == EMVRTiltAxis::Roll ? TEXT("Roll") :
		ResolvedTiltAxis == EMVRTiltAxis::Pitch ? TEXT("Pitch") : TEXT("Yaw"));
	UE_LOG(LogTemp, Warning, TEXT("  EmissiveMeshes: %d"), EmissiveMeshes.Num());

	for (int32 i = 0; i < Pixels.Num(); ++i)
	{
		const FMVRPixelState& P = Pixels[i];
		UE_LOG(LogTemp, Warning, TEXT("  Pixel[%d]: Light=%s  Mesh=%s  Materials=%d  Zone=%d"),
			i,
			P.Light ? *P.Light->GetName() : TEXT("NONE"),
			P.Mesh ? *P.Mesh->GetName() : TEXT("NONE"),
			P.Materials.Num(),
			P.ZoneIndex);
	}

	for (int32 z = 0; z < Zones.Num(); ++z)
	{
		const FMVRZoneState& Z = Zones[z];
		FString PixelList;
		for (int32 pi : Z.PixelIndices) { PixelList += FString::Printf(TEXT("%d "), pi); }
		UE_LOG(LogTemp, Warning, TEXT("  Zone[%d]: Component=%s  Pixels=[%s]"),
			z,
			Z.ZoneComponent ? *Z.ZoneComponent->GetName() : TEXT("NONE"),
			*PixelList);
	}

	UE_LOG(LogTemp, Warning, TEXT("  TiltTarget:     %s"), TiltTarget ? *TiltTarget->GetName() : TEXT("NONE"));
	UE_LOG(LogTemp, Warning, TEXT("  PanTarget:      %s"), PanTarget ? *PanTarget->GetName() : TEXT("NONE"));
	UE_LOG(LogTemp, Warning, TEXT("===== MVRFixture INIT COMPLETE ====="));
}

void UMVRDMXFixtureComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindDMXComponentDelegate();
	Super::EndPlay(EndPlayReason);
}

// =========================================================================
// Tick
// =========================================================================

void UMVRDMXFixtureComponent::TickComponent(
	float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	DebugTickCount++;
	PollDMXAndApply();

	// Periodic debug
	if (bDebugLogDMX)
	{
		DebugLogTimer += DeltaTime;
		if (DebugLogTimer >= DebugLogInterval)
		{
			DebugLogTimer = 0.f;
			const FString OwnerName = GetOwner() ? GetOwner()->GetName() : TEXT("NULL");

			if (!DMXComponent)
			{
				UE_LOG(LogTemp, Warning, TEXT("MVRDebug [%s] tick#%d: NO DMXComponent"),
					*OwnerName, DebugTickCount);
				return;
			}

			UDMXEntityFixturePatch* Patch = DMXComponent->GetFixturePatch();
			if (!Patch)
			{
				UE_LOG(LogTemp, Warning, TEXT("MVRDebug [%s] tick#%d: Patch=NULL"),
					*OwnerName, DebugTickCount);
				return;
			}

			TMap<FDMXAttributeName, int32> RawVals;
			Patch->GetAttributeValues(RawVals);

			FString ZoomState;
			for (int32 z = 0; z < Zones.Num(); ++z)
			{
				ZoomState += FString::Printf(TEXT("Z%d=%.1f%% "), z, Zones[z].CurrentZoom * 100.f);
			}

			UE_LOG(LogTemp, Warning,
				TEXT("MVRDebug [%s] tick#%d: Patch='%s' U%d Ch%d | Attrs=%d | Pixels=%d | Dimmer=%.2f | Tilt=%.1f deg | %s"),
				*OwnerName, DebugTickCount,
				*Patch->Name, Patch->GetUniverseID(), Patch->GetStartingChannel(),
				RawVals.Num(),
				DetectedPixelCount,
				CurrentDimmer,
				CurrentTilt,
				*ZoomState);
		}
	}
}

// =========================================================================
// Component discovery
// =========================================================================

void UMVRDMXFixtureComponent::DiscoverComponents()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	const FString OwnerName = Owner->GetName();

	// ---- DMXComponent ----
	if (!DMXComponent)
	{
		DMXComponent = Owner->FindComponentByClass<UDMXComponent>();
		if (DMXComponent)
		{
			UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Found DMXComponent"), *OwnerName);
		}
		else
		{
			UE_LOG(LogTemp, Warning,
				TEXT("MVRFixture [%s]: No DMXComponent found - add one and assign a Fixture Patch"),
				*OwnerName);
		}
	}

	// ---- Emissive meshes (pixel meshes from Datasmith) ----
	if (EmissiveMeshes.Num() == 0)
	{
		TArray<UStaticMeshComponent*> AllMeshes;
		Owner->GetComponents<UStaticMeshComponent>(AllMeshes);

		// Pass 1: match by component name ("beam", "pixel", "led", etc.)
		for (UStaticMeshComponent* Mesh : AllMeshes)
		{
			const FString MeshName = Mesh->GetName().ToLower();
			for (const FString& Filter : EmissiveMeshNameFilters)
			{
				if (MeshName.Contains(Filter.ToLower()))
				{
					EmissiveMeshes.AddUnique(Mesh);
					break;
				}
			}
		}

		// Pass 2: match by material name
		for (UStaticMeshComponent* Mesh : AllMeshes)
		{
			if (EmissiveMeshes.Contains(Mesh)) continue;
			for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
			{
				UMaterialInterface* Mat = Mesh->GetMaterial(i);
				if (Mat)
				{
					const FString MatName = Mat->GetName().ToLower();
					if (MatName.Contains(TEXT("pixel")) || MatName.Contains(TEXT("beam")) ||
					    MatName.Contains(TEXT("led"))   || MatName.Contains(TEXT("emissive")))
					{
						EmissiveMeshes.AddUnique(Mesh);
						break;
					}
				}
			}
		}

		// Fallback: use all meshes if the actor has very few
		if (EmissiveMeshes.Num() == 0 && AllMeshes.Num() > 0)
		{
			EmissiveMeshes = AllMeshes;
			UE_LOG(LogTemp, Log,
				TEXT("MVRFixture [%s]: No name-matched meshes - using all %d as emissive (fallback)"),
				*OwnerName, AllMeshes.Num());
		}
	}

	// ---- Pan / Tilt targets ----
	auto FindByName = [Owner](const TArray<FString>& Filters) -> USceneComponent*
	{
		TArray<USceneComponent*> Comps;
		Owner->GetComponents<USceneComponent>(Comps);
		for (USceneComponent* C : Comps)
		{
			const FString Name = C->GetName().ToLower();
			for (const FString& F : Filters)
			{
				if (Name.Contains(F.ToLower()))
				{
					return C;
				}
			}
		}
		return nullptr;
	};

	if (!PanTarget)
	{
		PanTarget = FindByName(PanComponentNameFilters);
		if (PanTarget)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("MVRFixture [%s]: Found PanTarget by name: '%s'"),
				*OwnerName, *PanTarget->GetName());
		}
	}

	if (!TiltTarget)
	{
		TiltTarget = FindByName(TiltComponentNameFilters);

		if (TiltTarget)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("MVRFixture [%s]: Found TiltTarget by name: '%s' (class: %s)"),
				*OwnerName, *TiltTarget->GetName(), *TiltTarget->GetClass()->GetName());
		}
		else
		{
			// FALLBACK: if no named tilt target, use the root component
			TiltTarget = Owner->GetRootComponent();
			UE_LOG(LogTemp, Warning,
				TEXT("MVRFixture [%s]: No named tilt target found - using root component '%s'"),
				*OwnerName, TiltTarget ? *TiltTarget->GetName() : TEXT("NULL"));
		}
	}

	// Ensure all components we'll be moving at runtime have Movable mobility
	// (Datasmith imports them as Static by default)
	{
		TArray<USceneComponent*> AllComps;
		Owner->GetComponents<USceneComponent>(AllComps);
		for (USceneComponent* C : AllComps)
		{
			if (C && C->Mobility != EComponentMobility::Movable)
			{
				C->SetMobility(EComponentMobility::Movable);
			}
		}
	}

	// GDTF defines a clear hierarchy: Body (stationary) > Head/Axis (tilts) > Beams/Pixels.
	// Datasmith may flatten this into siblings. We use a WHITELIST approach:
	// Only reparent components that POSITIVELY match known moving parts
	// (pixels, beams, arrays, lights). Everything else stays where it is.
	if (TiltTarget && TiltTarget != Owner->GetRootComponent())
	{
		// Whitelist: component name patterns that should move with the head
		const TArray<FString> MovingPartNameFilters = {
			TEXT("pixel"), TEXT("beam"), TEXT("array"), TEXT("lens"),
			TEXT("led"), TEXT("spot"), TEXT("light"), TEXT("diffuser"),
			TEXT("emitter"), TEXT("glass")
		};

		TArray<USceneComponent*> AllComps;
		Owner->GetComponents<USceneComponent>(AllComps);

		for (USceneComponent* C : AllComps)
		{
			if (!C || C == TiltTarget || C == Owner->GetRootComponent() || C == PanTarget)
				continue;

			// Skip if already a child (direct or indirect) of TiltTarget
			bool bAlreadyChild = false;
			for (USceneComponent* P = C->GetAttachParent(); P; P = P->GetAttachParent())
			{
				if (P == TiltTarget) { bAlreadyChild = true; break; }
			}
			if (bAlreadyChild)
				continue;

			// Only reparent if the component positively matches our moving-parts whitelist
			const FString Name = C->GetName().ToLower();
			bool bIsMovingPart = C->IsA<ULightComponent>(); // All lights should move with head

			if (!bIsMovingPart)
			{
				for (const FString& F : MovingPartNameFilters)
				{
					if (Name.Contains(F.ToLower())) { bIsMovingPart = true; break; }
				}
			}

			if (bIsMovingPart)
			{
				C->AttachToComponent(TiltTarget, FAttachmentTransformRules::KeepWorldTransform);
				UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Reparented '%s' under TiltTarget '%s'"),
					*OwnerName, *C->GetName(), *TiltTarget->GetName());
			}
			else
			{
				UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Keeping '%s' in place (not whitelisted for tilt)"),
					*OwnerName, *C->GetName());
			}
		}
	}

	// Log ALL scene component hierarchy for debugging
	{
		TArray<USceneComponent*> AllComps;
		Owner->GetComponents<USceneComponent>(AllComps);
		UE_LOG(LogTemp, Warning, TEXT("MVRFixture [%s]: === Component Hierarchy (%d total) ==="), *OwnerName, AllComps.Num());
		for (USceneComponent* C : AllComps)
		{
			USceneComponent* Parent = C->GetAttachParent();
			UE_LOG(LogTemp, Warning, TEXT("  %s [%s] -> parent: %s"),
				*C->GetName(), *C->GetClass()->GetName(),
				Parent ? *Parent->GetName() : TEXT("ROOT"));
		}
	}

	// Store initial rotations so DMX tilt/pan is additive
	if (TiltTarget)
	{
		InitialTiltRotation = TiltTarget->GetRelativeRotation();
	}
	if (PanTarget)
	{
		InitialPanRotation = PanTarget->GetRelativeRotation();
	}
}

// =========================================================================
// Discover existing SpotLights from Datasmith import
// =========================================================================

void UMVRDMXFixtureComponent::DiscoverExistingLights()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	const FString OwnerName = Owner->GetName();

	// Gather all SpotLights on the actor
	TArray<USpotLightComponent*> AllSpots;
	Owner->GetComponents<USpotLightComponent>(AllSpots);

	if (AllSpots.Num() == 0)
	{
		UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: No existing SpotLights found"), *OwnerName);
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Found %d existing SpotLights"), *OwnerName, AllSpots.Num());

	// Map lights to pixels by examining parent component names.
	// Datasmith hierarchy: Beam_Pixel_N_001 -> Spot_NNN (SpotLight child)
	for (USpotLightComponent* Spot : AllSpots)
	{
		// Walk up to find the pixel mesh parent
		USceneComponent* Parent = Spot->GetAttachParent();
		while (Parent)
		{
			const FString ParentName = Parent->GetName();
			const int32 PixelIdx = ParsePixelIndex(ParentName);
			if (PixelIdx >= 0 && PixelIdx < DetectedPixelCount)
			{
				if (Pixels.IsValidIndex(PixelIdx))
				{
					Pixels[PixelIdx].Light = Spot;

					// Also record the mesh if it is a static mesh
					UStaticMeshComponent* MeshComp = Cast<UStaticMeshComponent>(Parent);
					if (MeshComp)
					{
						Pixels[PixelIdx].Mesh = MeshComp;
					}

					UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Mapped %s -> Pixel %d (via parent %s)"),
						*OwnerName, *Spot->GetName(), PixelIdx, *ParentName);
				}
				break;
			}
			Parent = Parent->GetAttachParent();
		}
	}

	// Collect unassigned spots for fallback
	TArray<USpotLightComponent*> UnassignedSpots;
	TSet<USpotLightComponent*> AssignedSpots;
	for (const FMVRPixelState& P : Pixels)
	{
		if (P.Light) AssignedSpots.Add(P.Light.Get());
	}
	for (USpotLightComponent* Spot : AllSpots)
	{
		if (!AssignedSpots.Contains(Spot)) UnassignedSpots.Add(Spot);
	}

	// Assign unassigned spots to pixels that lack lights, in order
	int32 UnassignedIdx = 0;
	for (int32 i = 0; i < Pixels.Num() && UnassignedIdx < UnassignedSpots.Num(); ++i)
	{
		if (!Pixels[i].Light)
		{
			Pixels[i].Light = UnassignedSpots[UnassignedIdx++];
			UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Fallback-assigned %s -> Pixel %d"),
				*OwnerName, *Pixels[i].Light->GetName(), i);
		}
	}
}

// =========================================================================
// Discover zone (Array) components
// =========================================================================

void UMVRDMXFixtureComponent::DiscoverZoneComponents()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	const FString OwnerName = Owner->GetName();

	TArray<USceneComponent*> AllComps;
	Owner->GetComponents<USceneComponent>(AllComps);

	// Find components matching zone filters (e.g. "array")
	TArray<USceneComponent*> ZoneComps;
	for (USceneComponent* C : AllComps)
	{
		const FString Name = C->GetName().ToLower();
		for (const FString& Filter : ZoneComponentNameFilters)
		{
			if (Name.Contains(Filter.ToLower()))
			{
				ZoneComps.Add(C);
				UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Found zone component '%s'"),
					*OwnerName, *C->GetName());
				break;
			}
		}
	}

	// Sort by name to get consistent ordering (Array_1 before Array_2)
	ZoneComps.Sort([](const USceneComponent& A, const USceneComponent& B)
	{
		return A.GetName() < B.GetName();
	});

	DetectedZoneCount = ZoneComps.Num();
	Zones.SetNum(DetectedZoneCount);

	for (int32 z = 0; z < DetectedZoneCount; ++z)
	{
		Zones[z].ZoneComponent = ZoneComps[z];
	}

	UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Detected %d zones"), *OwnerName, DetectedZoneCount);
}

// =========================================================================
// Assign each pixel to a zone based on component hierarchy
// =========================================================================

void UMVRDMXFixtureComponent::AssignPixelsToZones()
{
	if (DetectedZoneCount == 0 || DetectedPixelCount == 0) return;

	const FString OwnerName = GetOwner() ? GetOwner()->GetName() : TEXT("?");

	for (int32 i = 0; i < DetectedPixelCount; ++i)
	{
		FMVRPixelState& Pixel = Pixels[i];
		bool bAssigned = false;

		// Walk up from the pixel's light or mesh to find which zone it belongs to
		USceneComponent* CheckComp = nullptr;
		if (Pixel.Light)
		{
			CheckComp = Pixel.Light->GetAttachParent();
		}
		else if (Pixel.Mesh)
		{
			CheckComp = Pixel.Mesh.Get();
		}

		while (CheckComp && !bAssigned)
		{
			for (int32 z = 0; z < Zones.Num(); ++z)
			{
				if (CheckComp == Zones[z].ZoneComponent.Get())
				{
					Pixel.ZoneIndex = z;
					Zones[z].PixelIndices.Add(i);
					bAssigned = true;
					break;
				}
			}
			CheckComp = CheckComp->GetAttachParent();
		}

		// Fallback: assign by pixel index (DOTLINE: 0-5=zone0, 6-11=zone1)
		if (!bAssigned && DetectedZoneCount >= 2)
		{
			const int32 PixelsPerZone = DetectedPixelCount / DetectedZoneCount;
			const int32 ZoneIdx = FMath::Min(i / PixelsPerZone, DetectedZoneCount - 1);
			Pixel.ZoneIndex = ZoneIdx;
			Zones[ZoneIdx].PixelIndices.Add(i);

			UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Pixel %d fallback assigned to zone %d"),
				*OwnerName, i, ZoneIdx);
		}
		else if (!bAssigned)
		{
			Pixel.ZoneIndex = 0;
			if (Zones.Num() > 0)
			{
				Zones[0].PixelIndices.Add(i);
			}
		}
	}
}

// =========================================================================
// Pixel layout detection
// =========================================================================

void UMVRDMXFixtureComponent::DetectPixelLayout()
{
	const FString OwnerName = GetOwner() ? GetOwner()->GetName() : TEXT("?");

	// ---- Override pixel count if set ----
	if (OverridePixelCount > 0)
	{
		DetectedPixelCount = OverridePixelCount;
		Pixels.SetNum(DetectedPixelCount);
		UE_LOG(LogTemp, Warning,
			TEXT("MVRFixture [%s]: Using override pixel count: %d"),
			*OwnerName, DetectedPixelCount);
	}

	if (!DMXComponent)
	{
		// No DMX: detect pixel count from mesh names
		if (DetectedPixelCount == 0)
		{
			int32 MaxFromMesh = -1;
			for (UStaticMeshComponent* Mesh : EmissiveMeshes)
			{
				if (Mesh)
				{
					const int32 Idx = ParsePixelIndex(Mesh->GetName());
					if (Idx >= 0) MaxFromMesh = FMath::Max(MaxFromMesh, Idx);
				}
			}
			DetectedPixelCount = (MaxFromMesh >= 0) ? (MaxFromMesh + 1) : FMath::Max(1, EmissiveMeshes.Num());
			Pixels.SetNum(DetectedPixelCount);
		}
		return;
	}

	UDMXEntityFixturePatch* Patch = DMXComponent->GetFixturePatch();
	if (!Patch)
	{
		if (DetectedPixelCount == 0) { DetectedPixelCount = 1; Pixels.SetNum(1); }
		return;
	}

	// ---- Examine fixture type for matrix configuration ----
	UDMXEntityFixtureType* FixtureType = Patch->GetFixtureType();
	int32 ModeIdx = Patch->GetActiveModeIndex();

	if (FixtureType && FixtureType->Modes.IsValidIndex(ModeIdx))
	{
		const FDMXFixtureMode& Mode = FixtureType->Modes[ModeIdx];

		UE_LOG(LogTemp, Warning,
			TEXT("MVRFixture [%s]: Mode '%s' - %d functions, matrix=%s, matrixFirstCell=%d, XCells=%d, YCells=%d"),
			*OwnerName, *Mode.ModeName, Mode.Functions.Num(),
			Mode.bFixtureMatrixEnabled ? TEXT("YES") : TEXT("NO"),
			Mode.FixtureMatrixConfig.FirstCellChannel,
			Mode.FixtureMatrixConfig.XCells,
			Mode.FixtureMatrixConfig.YCells);

		// Log all functions
		for (const FDMXFixtureFunction& Func : Mode.Functions)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("  Function: '%s'  Attr='%s'  Ch=%d  DataType=%d"),
				*Func.FunctionName, *Func.Attribute.Name.ToString(),
				Func.Channel, (int32)Func.DataType);
		}

		// ---- Try UE matrix mode first ----
		if (Mode.bFixtureMatrixEnabled)
		{
			TArray<FDMXCell> Cells;
			if (Patch->GetAllMatrixCells(Cells) && Cells.Num() > 1)
			{
				bIsMatrixFixture = true;
				bUseRawDMXForPixels = false;
				if (DetectedPixelCount == 0)
				{
					DetectedPixelCount = Cells.Num();
					Pixels.SetNum(DetectedPixelCount);
				}

				UE_LOG(LogTemp, Warning,
					TEXT("MVRFixture [%s]: MATRIX mode - %d cells detected from fixture type"),
					*OwnerName, Cells.Num());

				// Store resolved pixel start channel
				ResolvedPixelStartChannel = Mode.FixtureMatrixConfig.FirstCellChannel;
				if (ChannelsPerPixel == 4 && Mode.FixtureMatrixConfig.CellAttributes.Num() > 0)
				{
					int32 CellChannelCount = 0;
					for (const FDMXFixtureCellAttribute& CA : Mode.FixtureMatrixConfig.CellAttributes)
					{
						CellChannelCount += CA.GetNumChannels();
					}
					if (CellChannelCount > 0) ChannelsPerPixel = CellChannelCount;
				}

				goto PixelLayoutDone;
			}
			else
			{
				UE_LOG(LogTemp, Warning,
					TEXT("MVRFixture [%s]: Matrix enabled but GetAllMatrixCells returned %d - falling back to raw DMX"),
					*OwnerName, Cells.Num());
			}
		}

		// ---- Matrix not available: configure raw DMX pixel reading ----
		bIsMatrixFixture = false;
		bUseRawDMXForPixels = true;

		// Auto-detect pixel start channel from fixture type
		if (PixelDataStartChannel == 0)
		{
			if (Mode.bFixtureMatrixEnabled && Mode.FixtureMatrixConfig.FirstCellChannel > 0)
			{
				ResolvedPixelStartChannel = Mode.FixtureMatrixConfig.FirstCellChannel;
			}
			else
			{
				// Find first color function in the mode
				for (const FDMXFixtureFunction& Func : Mode.Functions)
				{
					const FString AttrName = Func.Attribute.Name.ToString();
					if (AttrName == TEXT("Red") || AttrName == TEXT("ColorAdd_R"))
					{
						ResolvedPixelStartChannel = Func.Channel;
						break;
					}
				}
			}
		}
		else
		{
			ResolvedPixelStartChannel = PixelDataStartChannel;
		}

		// Auto-detect pixel count from mesh names if not already set
		if (DetectedPixelCount == 0)
		{
			// First try: count from matrix config
			if (Mode.bFixtureMatrixEnabled)
			{
				int32 MatrixPixels = Mode.FixtureMatrixConfig.XCells * Mode.FixtureMatrixConfig.YCells;
				if (MatrixPixels > 1)
				{
					DetectedPixelCount = MatrixPixels;
					UE_LOG(LogTemp, Warning,
						TEXT("MVRFixture [%s]: %d pixels from matrix config (raw DMX mode)"),
						*OwnerName, DetectedPixelCount);
				}
			}

			// Second try: count from mesh component names
			if (DetectedPixelCount == 0)
			{
				int32 MaxFromMesh = -1;
				for (UStaticMeshComponent* Mesh : EmissiveMeshes)
				{
					if (Mesh)
					{
						const int32 Idx = ParsePixelIndex(Mesh->GetName());
						if (Idx >= 0) MaxFromMesh = FMath::Max(MaxFromMesh, Idx);
					}
				}
				if (MaxFromMesh >= 0)
				{
					DetectedPixelCount = MaxFromMesh + 1;
					UE_LOG(LogTemp, Warning,
						TEXT("MVRFixture [%s]: %d pixels from mesh names (raw DMX mode)"),
						*OwnerName, DetectedPixelCount);
				}
			}

			// Third try: calculate from total channel span
			if (DetectedPixelCount == 0 && ResolvedPixelStartChannel > 0 && ChannelsPerPixel > 0)
			{
				int32 ChannelSpan = Mode.bAutoChannelSpan ? 0 : Mode.ChannelSpan;
				if (ChannelSpan == 0)
				{
					// Estimate from last function
					for (const FDMXFixtureFunction& Func : Mode.Functions)
					{
						int32 LastCh = Func.Channel + Func.GetNumChannels() - 1;
						ChannelSpan = FMath::Max(ChannelSpan, LastCh);
					}
					if (Mode.bFixtureMatrixEnabled)
					{
						ChannelSpan = FMath::Max(ChannelSpan, Mode.FixtureMatrixConfig.GetLastChannel());
					}
				}

				if (ChannelSpan > ResolvedPixelStartChannel)
				{
					int32 PixelChannels = ChannelSpan - ResolvedPixelStartChannel + 1;
					DetectedPixelCount = PixelChannels / ChannelsPerPixel;
					UE_LOG(LogTemp, Warning,
						TEXT("MVRFixture [%s]: %d pixels from channel span (raw DMX mode, span=%d, pixelStart=%d)"),
						*OwnerName, DetectedPixelCount, ChannelSpan, ResolvedPixelStartChannel);
				}
			}

			if (DetectedPixelCount == 0)
			{
				DetectedPixelCount = 1;
				bUseRawDMXForPixels = false;
				UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Single-pixel fixture"), *OwnerName);
			}
		}

		Pixels.SetNum(DetectedPixelCount);
	}
	else
	{
		// No fixture type available
		if (DetectedPixelCount == 0) { DetectedPixelCount = 1; Pixels.SetNum(1); }
	}

PixelLayoutDone:

	UE_LOG(LogTemp, Warning,
		TEXT("MVRFixture [%s]: === Pixel Layout Result: %d pixels, matrix=%s, rawDMX=%s, pixelStartCh=%d, chPerPixel=%d ==="),
		*OwnerName, DetectedPixelCount,
		bIsMatrixFixture ? TEXT("YES") : TEXT("NO"),
		bUseRawDMXForPixels ? TEXT("YES") : TEXT("NO"),
		ResolvedPixelStartChannel, ChannelsPerPixel);

	// Pre-assign pixel meshes by component name
	for (int32 i = 0; i < DetectedPixelCount; ++i)
	{
		for (UStaticMeshComponent* Mesh : EmissiveMeshes)
		{
			if (Mesh && ParsePixelIndex(Mesh->GetName()) == i)
			{
				Pixels[i].Mesh = Mesh;
				break;
			}
		}
	}
}

// =========================================================================
// Auto-detect tilt rotation axis
// =========================================================================

EMVRTiltAxis UMVRDMXFixtureComponent::DetectTiltAxis() const
{
	// For bar-style fixtures (more than 2 pixels along one axis), use Roll.
	// The DOTLINE is a horizontal bar that tilts around its long axis.
	if (DetectedPixelCount > 2)
	{
		return EMVRTiltAxis::Roll;
	}

	// Single pixel or 2 pixels -> conventional Pitch tilt
	return EMVRTiltAxis::Pitch;
}

// =========================================================================
// Per-pixel light creation (only for pixels not found from Datasmith)
// =========================================================================

void UMVRDMXFixtureComponent::CreatePixelLights()
{
	AActor* Owner = GetOwner();
	if (!Owner || DetectedPixelCount < 1) return;

	int32 MissingCount = 0;
	for (const FMVRPixelState& P : Pixels)
	{
		if (!P.Light) MissingCount++;
	}

	if (MissingCount == 0)
	{
		UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: All %d pixels already have lights"),
			*Owner->GetName(), DetectedPixelCount);
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("MVRFixture [%s]: Creating lights for %d/%d pixels missing lights"),
		*Owner->GetName(), MissingCount, DetectedPixelCount);

	// Compute combined mesh bounds
	FBox TotalBounds(ForceInit);
	for (UStaticMeshComponent* Mesh : EmissiveMeshes)
	{
		if (Mesh) TotalBounds += Mesh->Bounds.GetBox();
	}

	const FVector BoundsSize   = TotalBounds.GetSize();
	const FVector BoundsCenter = TotalBounds.GetCenter();

	// Bar axis = longest dimension
	int32 BarAxis = 0;
	if (BoundsSize.Y > BoundsSize.X && BoundsSize.Y > BoundsSize.Z) BarAxis = 1;
	if (BoundsSize.Z > BoundsSize.X && BoundsSize.Z > BoundsSize.Y) BarAxis = 2;

	const float BarLength    = BoundsSize[BarAxis];
	const float PixelSpacing = DetectedPixelCount > 1 ? BarLength / DetectedPixelCount : 0.f;

	USceneComponent* AttachParent = TiltTarget.Get() ? TiltTarget.Get() : Owner->GetRootComponent();

	for (int32 i = 0; i < DetectedPixelCount; ++i)
	{
		FMVRPixelState& Pixel = Pixels[i];
		if (Pixel.Light) continue;  // Already has a light

		const FString LightName = FString::Printf(TEXT("MVR_PixelLight_%d"), i);
		USpotLightComponent* Light = NewObject<USpotLightComponent>(
			Owner, USpotLightComponent::StaticClass(), *LightName);
		if (!Light) continue;

		// If pixel has a mesh, attach to it; otherwise attach to tilt target
		USceneComponent* PixelParent = Pixel.Mesh ? Cast<USceneComponent>(Pixel.Mesh.Get()) : AttachParent;
		Light->SetupAttachment(PixelParent);
		Light->SetMobility(EComponentMobility::Movable);
		Light->RegisterComponent();

		if (Pixel.Mesh)
		{
			Light->SetRelativeLocation(FVector::ZeroVector);
			Light->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		}
		else
		{
			FVector WorldPos = BoundsCenter;
			if (DetectedPixelCount > 1)
			{
				WorldPos[BarAxis] = TotalBounds.Min[BarAxis]
					+ PixelSpacing * 0.5f
					+ PixelSpacing * i;
			}
			const FVector LocalPos = AttachParent->GetComponentTransform().InverseTransformPosition(WorldPos);
			Light->SetRelativeLocation(LocalPos);
			Light->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		}

		Light->SetIntensity(0.f);
		Light->SetLightColor(FLinearColor::White);
		Light->SetOuterConeAngle(MaxBeamAngle);
		Light->SetInnerConeAngle(MaxBeamAngle * 0.7f);
		Light->SetAttenuationRadius(LightAttenuationRadius);
		Light->CastShadows = false;

		Pixel.Light = Light;

		UE_LOG(LogTemp, Log,
			TEXT("MVRFixture [%s]: Created pixel light %d on %s"),
			*Owner->GetName(), i, *PixelParent->GetName());
	}
}

// =========================================================================
// Dynamic materials - assign to pixels
// =========================================================================

void UMVRDMXFixtureComponent::SetupDynamicMaterials()
{
	for (FMVRPixelState& Pixel : Pixels)
	{
		Pixel.Materials.Empty();
	}

	for (UStaticMeshComponent* Mesh : EmissiveMeshes)
	{
		if (!Mesh) continue;

		const int32 NumMats = Mesh->GetNumMaterials();
		for (int32 i = 0; i < NumMats; ++i)
		{
			UMaterialInterface* Mat = Mesh->GetMaterial(i);
			if (!Mat) continue;

			UMaterialInstanceDynamic* DynMat = Mesh->CreateDynamicMaterialInstance(i, Mat);
			if (!DynMat) continue;

			// Try to determine pixel index from material name OR mesh component name
			const FString MatName = Mat->GetName();
			const FString MeshName = Mesh->GetName();
			int32 PixelIndex = ParsePixelIndex(MatName);

			if (PixelIndex < 0)
			{
				PixelIndex = ParsePixelIndex(MeshName);
			}

			if (DetectedPixelCount > 1)
			{
				if (PixelIndex >= 0 && PixelIndex < Pixels.Num())
				{
					Pixels[PixelIndex].Materials.Add(DynMat);
					UE_LOG(LogTemp, Log, TEXT("MVRFixture: Material '%s' on '%s' -> Pixel %d"),
						*MatName, *MeshName, PixelIndex);
				}
				else
				{
					UE_LOG(LogTemp, Log, TEXT("MVRFixture: Material '%s' on '%s' -> (not a pixel material)"),
						*MatName, *MeshName);
				}
			}
			else
			{
				if (Pixels.Num() > 0) Pixels[0].Materials.Add(DynMat);
			}
		}
	}
}

// =========================================================================
// DMX polling (tick-based)
// =========================================================================

void UMVRDMXFixtureComponent::PollDMXAndApply()
{
	if (!DMXComponent) return;

	UDMXEntityFixturePatch* Patch = DMXComponent->GetFixturePatch();
	if (!Patch) return;

	FDMXNormalizedAttributeValueMap NormAttrMap;
	Patch->GetNormalizedAttributeValues(NormAttrMap);

	if (NormAttrMap.Map.Num() == 0) return;

	// Convert FDMXAttributeName keys -> FName keys
	TMap<FName, float> MasterValues;
	for (const auto& Pair : NormAttrMap.Map)
	{
		MasterValues.Add(Pair.Key.Name, Pair.Value);
	}

	// ---- Master controls ----
	const float Dimmer  = GetAttr(MasterValues, AttrDimmer);
	const float Tilt    = GetAttr(MasterValues, AttrTilt);
	const float Pan     = GetAttr(MasterValues, AttrPan);

	// Shutter: try "Shutter" then "Shutter1" (DOTLINE uses Shutter1)
	float ShutterVal = GetAttr(MasterValues, AttrShutter);
	if (ShutterVal < 0.f)
	{
		ShutterVal = GetAttr(MasterValues, FName(TEXT("Shutter1")));
	}

	if (Dimmer  >= 0.f) ApplyDimmer(Dimmer);
	if (Tilt    >= 0.f) ApplyTilt(Tilt);
	if (Pan     >= 0.f) ApplyPan(Pan);
	if (ShutterVal >= 0.f) ApplyShutter(ShutterVal, GetWorld()->GetDeltaSeconds());

	// ---- Per-zone zoom ----
	for (int32 z = 0; z < Zones.Num(); ++z)
	{
		const float ZoomVal = GetSuffixedAttr(MasterValues, AttrZoom, z);
		if (ZoomVal >= 0.f) ApplyZoneZoom(z, ZoomVal);
	}

	// If no zones but Zoom attribute exists, apply to all pixels
	if (Zones.Num() == 0)
	{
		const float ZoomVal = GetAttr(MasterValues, AttrZoom);
		if (ZoomVal >= 0.f) ApplyZoneZoom(-1, ZoomVal);
	}

	// ---- Per-pixel attributes ----
	if (bUseRawDMXForPixels && DetectedPixelCount > 1)
	{
		// Use raw DMX buffer reading for per-pixel colors
		ReadRawPixelColors();
	}
	else if (bIsMatrixFixture)
	{
		TArray<FDMXCell> Cells;
		if (Patch->GetAllMatrixCells(Cells))
		{
			const int32 Count = FMath::Min(Cells.Num(), DetectedPixelCount);
			for (int32 i = 0; i < Count; ++i)
			{
				TMap<FDMXAttributeName, float> CellValues;
				if (Patch->GetNormalizedMatrixCellValues(Cells[i].Coordinate, CellValues))
				{
					TMap<FName, float> CV;
					for (const auto& P : CellValues) CV.Add(P.Key.Name, P.Value);

					ApplyPixelRGBW(i,
						GetAttr(CV, AttrRed,   0.f),
						GetAttr(CV, AttrGreen, 0.f),
						GetAttr(CV, AttrBlue,  0.f),
						GetAttr(CV, AttrWhite, 0.f));
				}
			}
		}
	}
	else if (DetectedPixelCount > 1)
	{
		// Non-matrix multi-pixel: using GetSuffixedAttr to handle both naming styles
		for (int32 i = 0; i < DetectedPixelCount; ++i)
		{
			const float R = GetSuffixedAttr(MasterValues, AttrRed,   i, 0.f);
			const float G = GetSuffixedAttr(MasterValues, AttrGreen, i, 0.f);
			const float B = GetSuffixedAttr(MasterValues, AttrBlue,  i, 0.f);
			const float W = GetSuffixedAttr(MasterValues, AttrWhite, i, 0.f);

			ApplyPixelRGBW(i, R, G, B, W);
		}
	}
	else if (DetectedPixelCount == 1)
	{
		float R = GetAttr(MasterValues, AttrRed,   0.f);
		float G = GetAttr(MasterValues, AttrGreen, 0.f);
		float B = GetAttr(MasterValues, AttrBlue,  0.f);
		float W = GetAttr(MasterValues, AttrWhite, 0.f);
		const float Amber = GetAttr(MasterValues, AttrAmber, 0.f);

		R = FMath::Clamp(R + Amber, 0.f, 1.f);
		G = FMath::Clamp(G + Amber * 0.5f, 0.f, 1.f);

		ApplyPixelRGBW(0, R, G, B, W);
	}
}

// =========================================================================
// Delegate handler
// =========================================================================

void UMVRDMXFixtureComponent::OnFixturePatchReceivedDMX(
	UDMXEntityFixturePatch* FixturePatch,
	const FDMXNormalizedAttributeValueMap& NormalizedValuePerAttribute)
{
	bDelegateReceived = true;
}

void UMVRDMXFixtureComponent::BindDMXComponentDelegate()
{
	if (DMXComponent)
	{
		DMXComponent->OnFixturePatchReceived.AddDynamic(
			this, &UMVRDMXFixtureComponent::OnFixturePatchReceivedDMX);
	}
}

void UMVRDMXFixtureComponent::UnbindDMXComponentDelegate()
{
	if (DMXComponent)
	{
		DMXComponent->OnFixturePatchReceived.RemoveDynamic(
			this, &UMVRDMXFixtureComponent::OnFixturePatchReceivedDMX);
	}
}

// =========================================================================
// Raw DMX pixel color reading (bypasses attribute mapping)
// =========================================================================

void UMVRDMXFixtureComponent::ReadRawPixelColors()
{
	if (!DMXComponent || ResolvedPixelStartChannel <= 0 || ChannelsPerPixel <= 0)
	{
		return;
	}

	UDMXEntityFixturePatch* Patch = DMXComponent->GetFixturePatch();
	if (!Patch) return;

	const int32 UniverseID = Patch->GetUniverseID();
	const int32 PatchStartChannel = Patch->GetStartingChannel(); // 1-based

	// Find the input port managing this universe
	const TArray<FDMXInputPortSharedRef>& InputPorts = FDMXPortManager::Get().GetInputPorts();

	FDMXSignalSharedPtr Signal;
	for (const FDMXInputPortSharedRef& Port : InputPorts)
	{
		if (Port->IsExternUniverseInPortRange(UniverseID))
		{
			const int32 LocalID = Port->ConvertExternToLocalUniverseID(UniverseID);
			if (Port->GameThreadGetDMXSignal(LocalID, Signal))
			{
				break;
			}
		}
	}

	if (!Signal.IsValid() || Signal->ChannelData.Num() < 1)
	{
		return;
	}

	const TArray<uint8>& ChannelData = Signal->ChannelData;

	// Base index in the 512-byte buffer (0-indexed)
	// PatchStartChannel is 1-based absolute, ResolvedPixelStartChannel is 1-based within fixture
	const int32 BaseIndex = (PatchStartChannel - 1) + (ResolvedPixelStartChannel - 1);

	static bool bLoggedOnce = false;
	if (!bLoggedOnce)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("MVRFixture ReadRawPixelColors: Universe=%d, PatchStart=%d, PixelStart=%d, Base=%d, ChPerPixel=%d, Pixels=%d, BufferSize=%d"),
			UniverseID, PatchStartChannel, ResolvedPixelStartChannel,
			BaseIndex, ChannelsPerPixel, DetectedPixelCount, ChannelData.Num());
		bLoggedOnce = true;
	}

	for (int32 i = 0; i < DetectedPixelCount; ++i)
	{
		const int32 PixelBase = BaseIndex + i * ChannelsPerPixel;

		// Safety check: make sure we have enough data
		if (PixelBase + ChannelsPerPixel - 1 >= ChannelData.Num())
		{
			break;
		}

		const float R = (ChannelsPerPixel > 0) ? ChannelData[PixelBase + 0] / 255.f : 0.f;
		const float G = (ChannelsPerPixel > 1) ? ChannelData[PixelBase + 1] / 255.f : 0.f;
		const float B = (ChannelsPerPixel > 2) ? ChannelData[PixelBase + 2] / 255.f : 0.f;
		const float W = (ChannelsPerPixel > 3) ? ChannelData[PixelBase + 3] / 255.f : 0.f;

		ApplyPixelRGBW(i, R, G, B, W);
	}
}

// =========================================================================
// Apply: Master Dimmer
// =========================================================================

void UMVRDMXFixtureComponent::ApplyDimmer(float V)
{
	CurrentDimmer = FMath::Clamp(V, 0.f, 1.f);
	UpdateAllPixelVisuals();
}

// =========================================================================
// Apply: Per-pixel RGBW colour
// =========================================================================

void UMVRDMXFixtureComponent::ApplyPixelRGBW(int32 PixelIndex, float R, float G, float B, float W)
{
	if (!Pixels.IsValidIndex(PixelIndex)) return;

	FMVRPixelState& Pixel = Pixels[PixelIndex];

	// Mix RGBW -> linear colour  (White adds equally to all channels)
	Pixel.CurrentColor = FLinearColor(
		FMath::Clamp(R + W, 0.f, 1.f),
		FMath::Clamp(G + W, 0.f, 1.f),
		FMath::Clamp(B + W, 0.f, 1.f),
		1.f
	);

	// ---- Light ----
	if (Pixel.Light)
	{
		const float LuminanceScale = FMath::Max3(
			Pixel.CurrentColor.R,
			Pixel.CurrentColor.G,
			Pixel.CurrentColor.B);

		const float Intensity = CurrentDimmer * LuminanceScale * MaxLightIntensityPerPixel;

		Pixel.Light->SetIntensity(Intensity);
		Pixel.Light->SetVisibility(Intensity > 0.1f && bStrobeOpen);

		if (LuminanceScale > 0.001f)
		{
			const FLinearColor NormColor(
				Pixel.CurrentColor.R / LuminanceScale,
				Pixel.CurrentColor.G / LuminanceScale,
				Pixel.CurrentColor.B / LuminanceScale,
				1.f);
			Pixel.Light->SetLightColor(NormColor);
		}
	}

	// ---- Materials ----
	const float EmissiveStr = CurrentDimmer * MaxEmissiveIntensity;
	const FLinearColor EmissiveColor = Pixel.CurrentColor * EmissiveStr;

	for (UMaterialInstanceDynamic* M : Pixel.Materials)
	{
		if (!M) continue;

		M->SetVectorParameterValue(FName("EmissiveColor"),  EmissiveColor);
		M->SetVectorParameterValue(FName("Emissive Color"), EmissiveColor);
		M->SetVectorParameterValue(FName("DMX Color"),      Pixel.CurrentColor);
		M->SetVectorParameterValue(FName("BaseColor"),      Pixel.CurrentColor);
		M->SetVectorParameterValue(FName("Color"),          Pixel.CurrentColor);

		M->SetScalarParameterValue(FName("EmissiveIntensity"),  EmissiveStr);
		M->SetScalarParameterValue(FName("Emissive Intensity"), EmissiveStr);
		M->SetScalarParameterValue(FName("DMX Dimmer"),         CurrentDimmer);
		M->SetScalarParameterValue(FName("Brightness"),         CurrentDimmer);
		M->SetScalarParameterValue(FName("Opacity"),            CurrentDimmer);
	}
}

// =========================================================================
// Update all pixel visuals (called when master dimmer or shutter changes)
// =========================================================================

void UMVRDMXFixtureComponent::UpdateAllPixelVisuals()
{
	for (int32 i = 0; i < Pixels.Num(); ++i)
	{
		FMVRPixelState& Pixel = Pixels[i];

		if (Pixel.Light)
		{
			const float LuminanceScale = FMath::Max3(
				Pixel.CurrentColor.R, Pixel.CurrentColor.G, Pixel.CurrentColor.B);
			const float Intensity = CurrentDimmer * LuminanceScale * MaxLightIntensityPerPixel;
			Pixel.Light->SetIntensity(Intensity);
			Pixel.Light->SetVisibility(Intensity > 0.1f && bStrobeOpen);
		}

		const float EmissiveStr = CurrentDimmer * MaxEmissiveIntensity;
		for (UMaterialInstanceDynamic* M : Pixel.Materials)
		{
			if (!M) continue;
			M->SetScalarParameterValue(FName("EmissiveIntensity"), EmissiveStr);
			M->SetScalarParameterValue(FName("DMX Dimmer"),        CurrentDimmer);
			M->SetScalarParameterValue(FName("Brightness"),        CurrentDimmer);
		}
	}
}

// =========================================================================
// Apply: Tilt  (configurable axis: Roll for LED bars, Pitch otherwise)
// =========================================================================

void UMVRDMXFixtureComponent::ApplyTilt(float V)
{
	if (!TiltTarget) return;

	CurrentTilt = FMath::Lerp(-TiltRange * 0.5f, TiltRange * 0.5f, V);

	FRotator NewRot = InitialTiltRotation;

	switch (ResolvedTiltAxis)
	{
	case EMVRTiltAxis::Roll:
		NewRot.Roll += CurrentTilt;
		break;
	case EMVRTiltAxis::Yaw:
		NewRot.Yaw += CurrentTilt;
		break;
	case EMVRTiltAxis::Pitch:
	default:
		NewRot.Pitch += CurrentTilt;
		break;
	}

	TiltTarget->SetRelativeRotation(NewRot);
}

// =========================================================================
// Apply: Pan
// =========================================================================

void UMVRDMXFixtureComponent::ApplyPan(float V)
{
	if (!PanTarget) return;

	CurrentPan = FMath::Lerp(-PanRange * 0.5f, PanRange * 0.5f, V);

	FRotator NewRot = InitialPanRotation;
	NewRot.Yaw += CurrentPan;
	PanTarget->SetRelativeRotation(NewRot);
}

// =========================================================================
// Apply: Per-zone zoom (beam angle)
// =========================================================================

void UMVRDMXFixtureComponent::ApplyZoneZoom(int32 ZoneIndex, float V)
{
	const float Angle = FMath::Lerp(MinBeamAngle, MaxBeamAngle, V);

	if (ZoneIndex >= 0 && ZoneIndex < Zones.Num())
	{
		Zones[ZoneIndex].CurrentZoom = V;

		for (int32 PixIdx : Zones[ZoneIndex].PixelIndices)
		{
			if (Pixels.IsValidIndex(PixIdx) && Pixels[PixIdx].Light)
			{
				Pixels[PixIdx].Light->SetOuterConeAngle(Angle);
				Pixels[PixIdx].Light->SetInnerConeAngle(Angle * 0.7f);
			}
		}
	}
	else
	{
		// ZoneIndex == -1: apply to all pixels
		for (FMVRPixelState& Pixel : Pixels)
		{
			if (Pixel.Light)
			{
				Pixel.Light->SetOuterConeAngle(Angle);
				Pixel.Light->SetInnerConeAngle(Angle * 0.7f);
			}
		}
	}
}

// =========================================================================
// Apply: Shutter / Strobe
// =========================================================================

void UMVRDMXFixtureComponent::ApplyShutter(float V, float DeltaTime)
{
	if (V < 0.05f)
	{
		bStrobeOpen = false;
	}
	else if (V > 0.95f)
	{
		bStrobeOpen = true;
	}
	else
	{
		const float Freq = FMath::Lerp(1.f, 25.f, (V - 0.05f) / 0.9f);
		ShutterAccumulator += DeltaTime * Freq;
		bStrobeOpen = FMath::Fmod(ShutterAccumulator, 1.f) < 0.5f;
	}

	for (FMVRPixelState& Pixel : Pixels)
	{
		if (Pixel.Light)
		{
			Pixel.Light->SetVisibility(bStrobeOpen && CurrentDimmer > 0.001f);
		}
	}
}

// =========================================================================
// Blueprint API
// =========================================================================

void UMVRDMXFixtureComponent::ApplyNormalizedDMXValues(const TMap<FName, float>& V)
{
	const float Dimmer  = GetAttr(V, AttrDimmer);
	const float Tilt    = GetAttr(V, AttrTilt);
	const float Pan     = GetAttr(V, AttrPan);
	const float Shutter = GetAttr(V, AttrShutter);

	if (Dimmer  >= 0.f) ApplyDimmer(Dimmer);
	if (Tilt    >= 0.f) ApplyTilt(Tilt);
	if (Pan     >= 0.f) ApplyPan(Pan);
	if (Shutter >= 0.f && GetWorld()) ApplyShutter(Shutter, GetWorld()->GetDeltaSeconds());

	// Per-zone zoom
	for (int32 z = 0; z < Zones.Num(); ++z)
	{
		const float ZoomVal = GetSuffixedAttr(V, AttrZoom, z);
		if (ZoomVal >= 0.f) ApplyZoneZoom(z, ZoomVal);
	}
	if (Zones.Num() == 0)
	{
		const float ZoomVal = GetAttr(V, AttrZoom);
		if (ZoomVal >= 0.f) ApplyZoneZoom(-1, ZoomVal);
	}

	// Per-pixel
	for (int32 i = 0; i < DetectedPixelCount; ++i)
	{
		ApplyPixelRGBW(i,
			GetSuffixedAttr(V, AttrRed,   i, 0.f),
			GetSuffixedAttr(V, AttrGreen, i, 0.f),
			GetSuffixedAttr(V, AttrBlue,  i, 0.f),
			GetSuffixedAttr(V, AttrWhite, i, 0.f));
	}
}

void UMVRDMXFixtureComponent::RediscoverComponents()
{
	EmissiveMeshes.Empty();
	Pixels.Empty();
	Zones.Empty();
	PanTarget   = nullptr;
	TiltTarget  = nullptr;
	DMXComponent = nullptr;

	DiscoverComponents();
	DetectPixelLayout();
	DiscoverExistingLights();
	DiscoverZoneComponents();
	AssignPixelsToZones();

	if (bCreateLightsIfMissing) CreatePixelLights();
	SetupDynamicMaterials();

	ResolvedTiltAxis = (TiltAxis == EMVRTiltAxis::Auto) ? DetectTiltAxis() : TiltAxis;

	BindDMXComponentDelegate();
}

// =========================================================================
// Utility: GetAttr
// =========================================================================

float UMVRDMXFixtureComponent::GetAttr(
	const TMap<FName, float>& Map, const FName& Key, float DefaultValue)
{
	const float* Found = Map.Find(Key);
	return Found ? *Found : DefaultValue;
}

// =========================================================================
// Utility: GetSuffixedAttr
// Handles "Name", "Name N", "Name_N" conventions used by UE5 DMX
// =========================================================================

float UMVRDMXFixtureComponent::GetSuffixedAttr(
	const TMap<FName, float>& Map, const FName& BaseName, int32 Index, float DefaultValue)
{
	if (Index == 0)
	{
		// First pixel: try the unsuffixed name
		const float* Found = Map.Find(BaseName);
		if (Found) return *Found;
	}

	// Try "Name N" (UE5 space convention — most common)
	{
		const FName SpaceName = FName(*FString::Printf(TEXT("%s %d"), *BaseName.ToString(), Index));
		const float* Found = Map.Find(SpaceName);
		if (Found) return *Found;
	}

	// Try "Name_N" (underscore convention)
	{
		const FName UnderscoreName = FName(*FString::Printf(TEXT("%s_%d"), *BaseName.ToString(), Index));
		const float* Found = Map.Find(UnderscoreName);
		if (Found) return *Found;
	}

	return DefaultValue;
}

// =========================================================================
// Utility: ParsePixelIndex
// Parses names like "Beam_Pixel_7_001" -> 6 (0-based index)
// =========================================================================

int32 UMVRDMXFixtureComponent::ParsePixelIndex(const FString& Name)
{
	const FString LowerName = Name.ToLower();

	int32 PixelPos = LowerName.Find(TEXT("pixel"));
	if (PixelPos == INDEX_NONE) return -1;

	// Skip past "pixel"
	int32 SearchStart = PixelPos + 5;

	// Skip separator characters (_, space)
	while (SearchStart < LowerName.Len() &&
	       (LowerName[SearchStart] == TEXT('_') || LowerName[SearchStart] == TEXT(' ')))
	{
		SearchStart++;
	}

	// Parse the number
	FString NumStr;
	while (SearchStart < LowerName.Len() && FChar::IsDigit(LowerName[SearchStart]))
	{
		NumStr += LowerName[SearchStart];
		SearchStart++;
	}

	if (NumStr.Len() == 0) return -1;

	// GDTF/Datasmith pixel names are 1-based; convert to 0-based
	const int32 ParsedValue = FCString::Atoi(*NumStr);
	return ParsedValue - 1;
}