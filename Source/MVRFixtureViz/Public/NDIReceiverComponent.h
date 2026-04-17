// Copyright 2026. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/Texture2DDynamic.h"
#include "NDIReceiverComponent.generated.h"

// Forward declare opaque NDI types to avoid header pollution
struct NDIlib_v5;
typedef void* NDIlib_find_instance_t;
typedef void* NDIlib_recv_instance_t;
typedef void* NDIlib_framesync_instance_t;

/**
 *  Receives an NDI video stream and writes it to a dynamic texture.
 *
 *  Usage:
 *    1. Add to any actor
 *    2. Set SourceName to a sending NDI source (e.g. "MY-PC (Test Pattern)")
 *       or leave empty to auto-connect to the first found source
 *    3. Read OutputTexture (e.g. feed into a Material with a TextureSample)
 *
 *  The component dynamically loads libndi_advanced.dylib from the installed
 *  NDI Advanced SDK for Apple. If the SDK is not installed, it logs a warning
 *  and becomes a no-op.
 */
UCLASS(ClassGroup=(VirtualProduction), meta=(BlueprintSpawnableComponent))
class MVRFIXTUREVIZ_API UNDIReceiverComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UNDIReceiverComponent();

	// ── Configuration ────────────────────────────────────────────

	/** NDI source name to connect to (e.g. "MY-PC (Test Pattern)").
	 *  Leave empty to auto-connect to the first discovered source. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NDI")
	FString SourceName;

	/** Whether to start receiving on BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NDI")
	bool bAutoConnect = true;

	// ── Output ───────────────────────────────────────────────────

	/** The texture that receives the NDI video stream (BGRA). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NDI")
	TObjectPtr<UTexture2DDynamic> OutputTexture;

	/** True when a valid NDI connection is active and frames are being received. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NDI")
	bool bIsConnected = false;

	/** Resolution of the current NDI stream (0,0 if not connected). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NDI")
	FIntPoint CurrentResolution = FIntPoint::ZeroValue;

	// ── Blueprint API ────────────────────────────────────────────

	/** Start or restart the NDI receiver with the current SourceName. */
	UFUNCTION(BlueprintCallable, Category = "NDI")
	void Connect();

	/** Stop the NDI receiver. */
	UFUNCTION(BlueprintCallable, Category = "NDI")
	void Disconnect();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

private:
	void InitNDI();
	void ShutdownNDI();
	void EnsureTexture(int32 Width, int32 Height);

	// NDI state (opaque — types from NDIAPI.h used only in .cpp)
	const NDIlib_v5* NDILib = nullptr;
	NDIlib_find_instance_t FindInstance = nullptr;
	NDIlib_recv_instance_t RecvInstance = nullptr;
	NDIlib_framesync_instance_t FrameSyncInstance = nullptr;

	// Tracks whether we've found and connected to a source
	bool bReceiverCreated = false;
};
