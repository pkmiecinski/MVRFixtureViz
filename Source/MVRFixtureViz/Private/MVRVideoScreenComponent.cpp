// Copyright 2026. All Rights Reserved.

#include "MVRVideoScreenComponent.h"
#include "NDIReceiverComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

UMVRVideoScreenComponent::UMVRVideoScreenComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	bWantsInitializeComponent = true;
}

void UMVRVideoScreenComponent::OnRegister()
{
	Super::OnRegister();
	CreateScreenMesh();
}

void UMVRVideoScreenComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!ScreenMesh)
	{
		CreateScreenMesh();
	}

	ApplyMaterial();
	ApplyScale();

	UE_LOG(LogTemp, Log, TEXT("MVRVideoScreen: '%s' — %.0f x %.0f mm, Emissive=%.1f"),
	       *GetOwner()->GetName(), ScreenWidthMM, ScreenHeightMM, EmissiveIntensity);
}

void UMVRVideoScreenComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                              FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UpdateNDITexture();
}

#if WITH_EDITOR
void UMVRVideoScreenComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropName = PropertyChangedEvent.GetPropertyName();

	if (PropName == GET_MEMBER_NAME_CHECKED(UMVRVideoScreenComponent, ScreenWidthMM) ||
	    PropName == GET_MEMBER_NAME_CHECKED(UMVRVideoScreenComponent, ScreenHeightMM))
	{
		ApplyScale();
	}
	else if (PropName == GET_MEMBER_NAME_CHECKED(UMVRVideoScreenComponent, ScreenMaterial) ||
	         PropName == GET_MEMBER_NAME_CHECKED(UMVRVideoScreenComponent, EmissiveIntensity))
	{
		ApplyMaterial();
	}
}
#endif

void UMVRVideoScreenComponent::UpdateScreenSize(float NewWidthMM, float NewHeightMM)
{
	ScreenWidthMM = FMath::Max(NewWidthMM, 100.0f);
	ScreenHeightMM = FMath::Max(NewHeightMM, 100.0f);
	ApplyScale();
}

void UMVRVideoScreenComponent::SetScreenMaterial(UMaterialInterface* NewMaterial)
{
	ScreenMaterial = NewMaterial;
	ApplyMaterial();
}

void UMVRVideoScreenComponent::CreateScreenMesh()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	// Reuse existing mesh if already created
	if (ScreenMesh)
	{
		ApplyScale();
		ApplyMaterial();
		return;
	}

	// Use engine's built-in plane mesh (100x100 UU = 1m x 1m)
	UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(
		nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));

	if (!PlaneMesh)
	{
		UE_LOG(LogTemp, Error, TEXT("MVRVideoScreen: Failed to load /Engine/BasicShapes/Plane"));
		return;
	}

	ScreenMesh = NewObject<UStaticMeshComponent>(Owner, TEXT("VideoScreenPlane"));
	ScreenMesh->SetStaticMesh(PlaneMesh);
	ScreenMesh->SetMobility(EComponentMobility::Movable);
	ScreenMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ScreenMesh->SetCastShadow(false);

	// Attach under this scene component so transform is inherited
	ScreenMesh->SetupAttachment(this);
	ScreenMesh->RegisterComponent();

	ApplyScale();
	ApplyMaterial();
}

void UMVRVideoScreenComponent::ApplyScale()
{
	if (!ScreenMesh)
	{
		return;
	}

	// Engine plane is 100x100 Unreal Units = 100x100 cm = 1m x 1m
	// We need ScreenWidthMM x ScreenHeightMM in mm
	// UE units: 1 UU = 1 cm, so 1mm = 0.1 UU
	// Scale factor: (dimension_mm / 10) / 100 = dimension_mm / 1000
	const float ScaleX = ScreenWidthMM / 1000.0f;   // width along X
	const float ScaleY = ScreenHeightMM / 1000.0f;   // height along Y
	ScreenMesh->SetRelativeScale3D(FVector(ScaleX, ScaleY, 1.0f));
}

void UMVRVideoScreenComponent::ApplyMaterial()
{
	if (!ScreenMesh)
	{
		return;
	}

	// Reset NDI dynamic material — it will be recreated in UpdateNDITexture()
	NDIDynamicMaterial = nullptr;
	LastBoundTexture = nullptr;

	if (ScreenMaterial)
	{
		ScreenMesh->SetMaterial(0, ScreenMaterial);
	}
	else
	{
		// Create a simple bright emissive white material as placeholder
		UMaterialInstanceDynamic* MID = ScreenMesh->CreateAndSetMaterialInstanceDynamic(0);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("EmissiveColor"),
			                             FLinearColor::White * EmissiveIntensity);
		}
	}
}

void UMVRVideoScreenComponent::UpdateNDITexture()
{
	if (!ScreenMesh || !ScreenMaterial)
	{
		return;
	}

	// Auto-find NDI receiver on the same actor
	if (!CachedNDIReceiver)
	{
		if (AActor* Owner = GetOwner())
		{
			CachedNDIReceiver = Owner->FindComponentByClass<UNDIReceiverComponent>();
		}
		if (!CachedNDIReceiver)
		{
			return;
		}
	}

	UTexture* NDITexture = CachedNDIReceiver->OutputTexture;
	if (!NDITexture)
	{
		return;
	}

	// Only update MID when the texture object changes (e.g. resolution change)
	if (NDITexture == LastBoundTexture && NDIDynamicMaterial)
	{
		return;
	}
	LastBoundTexture = NDITexture;

	// Create a MID from the assigned ScreenMaterial (once)
	if (!NDIDynamicMaterial)
	{
		NDIDynamicMaterial = UMaterialInstanceDynamic::Create(ScreenMaterial, this);
		ScreenMesh->SetMaterial(0, NDIDynamicMaterial);
		UE_LOG(LogTemp, Log, TEXT("MVRVideoScreen: Created dynamic material for NDI texture"));
	}

	NDIDynamicMaterial->SetTextureParameterValue(NDITextureParameterName, NDITexture);
	UE_LOG(LogTemp, Verbose, TEXT("MVRVideoScreen: Bound NDI texture to parameter '%s'"),
	       *NDITextureParameterName.ToString());
}
