// Copyright 2026. All Rights Reserved.

#include "NDIReceiverComponent.h"
#include "HAL/PlatformProcess.h"
#include "Engine/Texture2DDynamic.h"
#include "TextureResource.h"
#include "RHICommandList.h"

#if PLATFORM_MAC
#include "NDIAPI.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogNDIReceiver, Log, All);

// ─── NDI Library Loader (singleton) ──────────────────────────────────────────

namespace NDILoader
{
#if PLATFORM_MAC
	static void* LibHandle = nullptr;
	static const NDIlib_v5* Lib = nullptr;
	static bool bAttempted = false;

	static const NDIlib_v5* Load()
	{
		if (bAttempted)
		{
			return Lib;
		}
		bAttempted = true;

		// Search order:
		//   1. NDI Advanced SDK for Apple (installed by Vizrt)
		//   2. Standard NDI runtime (libndi.dylib in DYLD paths)
		static const TCHAR* CandidatePaths[] = {
			TEXT("/Library/NDI Advanced SDK for Apple/lib/macOS/libndi_advanced.dylib"),
			TEXT("libndi.dylib"),
		};

		for (const TCHAR* Path : CandidatePaths)
		{
			LibHandle = FPlatformProcess::GetDllHandle(Path);
			if (LibHandle)
			{
				UE_LOG(LogNDIReceiver, Log, TEXT("Loaded NDI library: %s"), Path);
				break;
			}
		}

		if (!LibHandle)
		{
			UE_LOG(LogNDIReceiver, Warning,
			       TEXT("NDI library not found. Install 'NDI Advanced SDK for Apple' to enable NDI receive."));
			return nullptr;
		}

		// Get the v5 load entry point
		NDIlib_v5_load_fn LoadFn = reinterpret_cast<NDIlib_v5_load_fn>(
			FPlatformProcess::GetDllExport(LibHandle, TEXT("NDIlib_v5_load")));

		if (!LoadFn)
		{
			UE_LOG(LogNDIReceiver, Error, TEXT("NDI library missing NDIlib_v5_load export."));
			FPlatformProcess::FreeDllHandle(LibHandle);
			LibHandle = nullptr;
			return nullptr;
		}

		Lib = LoadFn();
		if (!Lib)
		{
			UE_LOG(LogNDIReceiver, Error, TEXT("NDIlib_v5_load returned null."));
			FPlatformProcess::FreeDllHandle(LibHandle);
			LibHandle = nullptr;
			return nullptr;
		}

		if (!Lib->initialize())
		{
			UE_LOG(LogNDIReceiver, Error, TEXT("NDIlib_initialize failed."));
			Lib = nullptr;
			FPlatformProcess::FreeDllHandle(LibHandle);
			LibHandle = nullptr;
			return nullptr;
		}

		UE_LOG(LogNDIReceiver, Log, TEXT("NDI SDK initialized: %s"),
		       UTF8_TO_TCHAR(Lib->version()));
		return Lib;
	}
#else
	static const void* Load() { return nullptr; }
#endif
}

// ─── Component ───────────────────────────────────────────────────────────────

UNDIReceiverComponent::UNDIReceiverComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 1.0f / 60.0f; // 60 Hz poll
	bAutoActivate = true;
}

void UNDIReceiverComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bAutoConnect)
	{
		Connect();
	}
}

void UNDIReceiverComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Disconnect();
	Super::EndPlay(EndPlayReason);
}

void UNDIReceiverComponent::Connect()
{
#if PLATFORM_MAC
	ShutdownNDI();
	InitNDI();
#else
	UE_LOG(LogNDIReceiver, Warning, TEXT("NDI receiver is only supported on macOS."));
#endif
}

void UNDIReceiverComponent::Disconnect()
{
	ShutdownNDI();
}

void UNDIReceiverComponent::InitNDI()
{
#if PLATFORM_MAC
	NDILib = NDILoader::Load();
	if (!NDILib)
	{
		return;
	}

	// Create finder to discover sources
	NDIlib_find_create_t FindSettings;
	FindSettings.show_local_sources = true;
	FindSettings.p_groups = nullptr;
	FindSettings.p_extra_ips = nullptr;
	FindInstance = NDILib->find_create_v2(&FindSettings);

	if (!FindInstance)
	{
		UE_LOG(LogNDIReceiver, Error, TEXT("Failed to create NDI finder."));
		return;
	}

	UE_LOG(LogNDIReceiver, Log, TEXT("NDI finder created. Looking for source: '%s'"),
	       SourceName.IsEmpty() ? TEXT("(any)") : *SourceName);
#endif
}

void UNDIReceiverComponent::ShutdownNDI()
{
#if PLATFORM_MAC
	if (!NDILib)
	{
		return;
	}

	if (FrameSyncInstance)
	{
		NDILib->framesync_destroy(FrameSyncInstance);
		FrameSyncInstance = nullptr;
	}

	if (RecvInstance)
	{
		NDILib->recv_destroy(RecvInstance);
		RecvInstance = nullptr;
	}

	if (FindInstance)
	{
		NDILib->find_destroy(FindInstance);
		FindInstance = nullptr;
	}

	bReceiverCreated = false;
	bIsConnected = false;
	CurrentResolution = FIntPoint::ZeroValue;
#endif
}

void UNDIReceiverComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                          FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

#if PLATFORM_MAC
	if (!NDILib || !FindInstance)
	{
		return;
	}

	// ── Step 1: If no receiver yet, try to find and connect to a source ──
	if (!bReceiverCreated)
	{
		uint32_t NumSources = 0;
		const NDIlib_source_t* Sources = NDILib->find_get_sources(FindInstance, &NumSources, 0);

		if (NumSources == 0)
		{
			return;
		}

		// Pick the matching source, or first one if SourceName is empty
		const NDIlib_source_t* ChosenSource = nullptr;
		FString DesiredName = SourceName.TrimStartAndEnd();

		for (uint32_t i = 0; i < NumSources; ++i)
		{
			FString Name = UTF8_TO_TCHAR(Sources[i].p_ndi_name);
			UE_LOG(LogNDIReceiver, Verbose, TEXT("NDI source [%d]: %s"), i, *Name);

			if (DesiredName.IsEmpty() || Name.Contains(DesiredName))
			{
				ChosenSource = &Sources[i];
				break;
			}
		}

		if (!ChosenSource)
		{
			return;
		}

		UE_LOG(LogNDIReceiver, Log, TEXT("Connecting to NDI source: %s"),
		       UTF8_TO_TCHAR(ChosenSource->p_ndi_name));

		// Create receiver requesting BGRA format
		NDIlib_recv_create_v3_t RecvSettings;
		RecvSettings.source_to_connect_to = *ChosenSource;
		RecvSettings.color_format = NDIlib_recv_color_format_BGRX_BGRA;
		RecvSettings.bandwidth = NDIlib_recv_bandwidth_highest;
		RecvSettings.allow_video_fields = false;
		RecvSettings.p_ndi_recv_name = "MVRFixtureViz";

		RecvInstance = NDILib->recv_create_v3(&RecvSettings);
		if (!RecvInstance)
		{
			UE_LOG(LogNDIReceiver, Error, TEXT("Failed to create NDI receiver."));
			return;
		}

		// Create FrameSync for smooth playback
		FrameSyncInstance = NDILib->framesync_create(RecvInstance);

		bReceiverCreated = true;
		UE_LOG(LogNDIReceiver, Log, TEXT("NDI receiver created."));
	}

	// ── Step 2: Capture a video frame ────────────────────────────────────
	if (!FrameSyncInstance)
	{
		return;
	}

	NDIlib_video_frame_v2_t VideoFrame;
	NDILib->framesync_capture_video(FrameSyncInstance, &VideoFrame,
	                                NDIlib_frame_format_type_progressive);

	if (!VideoFrame.p_data || VideoFrame.xres <= 0 || VideoFrame.yres <= 0)
	{
		NDILib->framesync_free_video(FrameSyncInstance, &VideoFrame);
		return;
	}

	bIsConnected = true;

	const int32 Width = VideoFrame.xres;
	const int32 Height = VideoFrame.yres;

	// Resize texture if resolution changed
	EnsureTexture(Width, Height);

	if (!OutputTexture)
	{
		NDILib->framesync_free_video(FrameSyncInstance, &VideoFrame);
		return;
	}

	// Copy BGRA data into the texture
	const int32 SrcStride = VideoFrame.line_stride_in_bytes;
	const int32 DstStride = Width * 4;
	const int32 DataSize = DstStride * Height;

	// Allocate buffer and copy line by line (strides may differ)
	TArray<uint8> PixelData;
	PixelData.SetNumUninitialized(DataSize);

	const uint8* SrcPtr = VideoFrame.p_data;
	uint8* DstPtr = PixelData.GetData();

	if (SrcStride == DstStride)
	{
		FMemory::Memcpy(DstPtr, SrcPtr, DataSize);
	}
	else
	{
		const int32 CopyWidth = FMath::Min(SrcStride, DstStride);
		for (int32 Row = 0; Row < Height; ++Row)
		{
			FMemory::Memcpy(DstPtr + Row * DstStride, SrcPtr + Row * SrcStride, CopyWidth);
		}
	}

	// Release the NDI frame before the RHI update
	NDILib->framesync_free_video(FrameSyncInstance, &VideoFrame);

	// Update texture on render thread
	FTexture2DDynamicResource* TextureResource = static_cast<FTexture2DDynamicResource*>(
		OutputTexture->GetResource());

	if (TextureResource)
	{
		struct FUpdateData
		{
			TArray<uint8> Data;
			int32 Width;
			int32 Height;
		};

		FUpdateData* UpdateData = new FUpdateData();
		UpdateData->Data = MoveTemp(PixelData);
		UpdateData->Width = Width;
		UpdateData->Height = Height;

		ENQUEUE_RENDER_COMMAND(NDIUpdateTexture)(
			[TextureResource, UpdateData](FRHICommandListImmediate& RHICmdList)
			{
				FRHITexture* RHITexture = TextureResource->GetTexture2DRHI();
				if (RHITexture)
				{
					uint32 DestStride = 0;
					void* DestData = RHICmdList.LockTexture2D(
						RHITexture, 0, RLM_WriteOnly, DestStride, false);

					if (DestData)
					{
						const int32 SrcRowBytes = UpdateData->Width * 4;
						if ((int32)DestStride == SrcRowBytes)
						{
							FMemory::Memcpy(DestData, UpdateData->Data.GetData(),
							                SrcRowBytes * UpdateData->Height);
						}
						else
						{
							const uint8* Src = UpdateData->Data.GetData();
							uint8* Dst = static_cast<uint8*>(DestData);
							for (int32 Row = 0; Row < UpdateData->Height; ++Row)
							{
								FMemory::Memcpy(Dst + Row * DestStride,
								                Src + Row * SrcRowBytes,
								                SrcRowBytes);
							}
						}

						RHICmdList.UnlockTexture2D(RHITexture, 0, false);
					}
				}

				delete UpdateData;
			});
	}
#endif
}

void UNDIReceiverComponent::EnsureTexture(int32 Width, int32 Height)
{
	if (OutputTexture && CurrentResolution.X == Width && CurrentResolution.Y == Height)
	{
		return;
	}

	CurrentResolution = FIntPoint(Width, Height);

	FTexture2DDynamicCreateInfo CreateInfo(PF_B8G8R8A8, false, true);
	OutputTexture = UTexture2DDynamic::Create(Width, Height, CreateInfo);
	OutputTexture->UpdateResource();

	UE_LOG(LogNDIReceiver, Log, TEXT("NDI texture created: %d x %d"), Width, Height);
}
