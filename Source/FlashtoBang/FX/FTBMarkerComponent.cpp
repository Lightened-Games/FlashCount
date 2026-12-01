// Flash to Bang - 3D world markers.

#include "FX/FTBMarkerComponent.h"
#include "World/FTBArt.h"
#include "Core/FTBWorld.h"
#include "Core/FTBRoundConfig.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

UFTBMarkerComponent::UFTBMarkerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UFTBMarkerComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UFTBEventHub* Hub = FTB::Hub(this))
	{
		Hub->OnFixPlotted.AddDynamic(this, &UFTBMarkerComponent::HandleFix);
		Hub->OnFlash.AddDynamic(this, &UFTBMarkerComponent::HandleFlash);
		Hub->OnShellCalled.AddDynamic(this, &UFTBMarkerComponent::HandleShellCalled);
		Hub->OnShellImpact.AddDynamic(this, &UFTBMarkerComponent::HandleImpact);
		Hub->OnStateChanged.AddDynamic(this, &UFTBMarkerComponent::HandleState);
	}
}

UFTBMarkerComponent::FMarker& UFTBMarkerComponent::Acquire()
{
	for (FMarker& M : Markers)
	{
		if (!M.bActive) { return M; }
	}
	FMarker& M = Markers.AddDefaulted_GetRef();
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(GetOwner());
	Mesh->SetStaticMesh(FTBArt::PlaneMesh());
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetUsingAbsoluteLocation(true);
	Mesh->SetUsingAbsoluteRotation(true);
	Mesh->SetUsingAbsoluteScale(true);
	Mesh->SetupAttachment(this);
	Mesh->RegisterComponent();
	M.MID = UMaterialInstanceDynamic::Create(FTBArt::Mat(EFTBMat::Marker), Mesh);
	Mesh->SetMaterial(0, M.MID);
	M.Mesh = Mesh;
	MeshRefs.Add(Mesh);
	return M;
}

void UFTBMarkerComponent::Hide(FMarker& M)
{
	M.bActive = false;
	if (M.Mesh) { M.Mesh->SetVisibility(false); }
}

void UFTBMarkerComponent::Place(FMarker& M, const FVector& Location, float RadiusUU, float Opacity, float Life, int32 ShellId)
{
	const float Now = FTB::Now(this);
	M.Location = Location + FVector(0, 0, 150);
	M.RadiusUU = RadiusUU;
	M.Opacity = Opacity;
	M.Born = Now;
	M.Expires = Now + Life;
	M.ShellId = ShellId;
	M.bShell = ShellId != INDEX_NONE;
	M.bLead = false;
	M.bPing = false;
	M.bActive = true;
	M.Mesh->SetVisibility(true);
	M.Mesh->SetWorldRotation(FRotator::ZeroRotator);
	M.MID->SetVectorParameterValue(TEXT("Color"), Accent);
	M.MID->SetScalarParameterValue(TEXT("EmissiveStrength"), FMath::Min(MarkerEmissive, 3.5f));
}

void UFTBMarkerComponent::HandleFix(const FFTBFix& Fix)
{
	if (!Fix.bValid) { return; }
	// Drop older fix markers: one fix (and its lead) on screen at a time keeps the valley readable.
	for (FMarker& M : Markers)
	{
		if (M.bActive && !M.bShell && !M.bPing) { Hide(M); }
	}
	Place(Acquire(), Fix.Location, FixRingRadiusM * 100.0f, 1.0f, FixLifetime, INDEX_NONE);
	if (Fix.bOnRoad)
	{
		FMarker& Lead = Acquire();
		Place(Lead, Fix.LeadLocation, LeadRingRadiusM * 100.0f, 0.6f, FixLifetime, INDEX_NONE);
		Lead.bLead = true;
		Lead.Fix = Fix;
	}
}

void UFTBMarkerComponent::HandleFlash(const FFTBFlashEvent& Flash)
{
	const IFTBWorldQuery* Q = FTB::Query(this);
	if (!Flash.bVisible || !Q || Q->FTB_GetState() != EFTBState::Active)
	{
		return;
	}
	FMarker& M = Acquire();
	FVector Ground = Flash.Location;
	Ground.Z = Q->FTB_TerrainHeightUU(Flash.Location);
	Place(M, Ground, FlashPingRadiusM * 100.0f, FMath::Clamp(Flash.Visibility, 0.4f, 1.0f), FlashPingSeconds, INDEX_NONE);
	M.bPing = true;
	M.MID->SetVectorParameterValue(TEXT("Color"), FlashPingColour);
}

void UFTBMarkerComponent::HandleShellCalled(const FFTBShell& Shell)
{
	// The fix and its lead ring were used up by this call: from now on the only ring is the one at the called
	// spot, placed with the radio call and the battery's report, and it stays until the shell lands
	// (reviewer, 2026-11-21: the firing sound came first and the ring then showed somewhere else).
	for (FMarker& M : Markers)
	{
		if (M.bActive && !M.bShell && !M.bPing) { Hide(M); }
	}
	Place(Acquire(), Shell.Target, ShellRingRadiusM * 100.0f, 0.9f, Shell.ImpactTime - Shell.CallTime + 0.2f, Shell.Id);
	ShellImpactTimes.Add(Shell.Id, Shell.ImpactTime);
}

void UFTBMarkerComponent::HandleImpact(FVector Location, bool bKill)
{
	// Match by the shell's own impact time (a kill reports the tank's position, not the ring's).
	const float Now = FTB::Now(this);
	for (FMarker& M : Markers)
	{
		const float* Impact = M.bShell ? ShellImpactTimes.Find(M.ShellId) : nullptr;
		if (M.bActive && Impact && Now >= *Impact - 0.05f)
		{
			ShellImpactTimes.Remove(M.ShellId);
			Hide(M);
		}
	}
}

void UFTBMarkerComponent::HandleState(EFTBState NewState, EFTBState OldState)
{
	if (NewState == EFTBState::Victory || NewState == EFTBState::Defeat)
	{
		for (FMarker& M : Markers)
		{
			M.bActive = false;
			if (M.Mesh) { M.Mesh->SetVisibility(false); }
		}
	}
}

void UFTBMarkerComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const float Now = FTB::Now(this);
	const FVector Eye = GetOwner()->GetActorLocation();
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const float ViewFOV = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 75.0f;
	for (FMarker& M : Markers)
	{
		if (!M.bActive) { continue; }
		if (Now >= M.Expires)
		{
			M.bActive = false;
			M.Mesh->SetVisibility(false);
			continue;
		}
		const float Age = Now - M.Born;
		const float Life = FMath::Max(M.Expires - M.Born, 0.1f);
		if (M.bLead)
		{
			const IFTBWorldQuery* Q = FTB::Query(this);
			const UFTBRoundConfig* Config = Q ? Q->FTB_GetConfig() : nullptr;
			if (Q && Config)
			{
				// Born on the fix, then slides along the road to where a shell called now meets the tank.
				const float Glide = FMath::InterpEaseInOut(0.0f, 1.0f, FMath::Clamp(Age / FMath::Max(LeadGlideSeconds, 0.01f), 0.0f, 1.0f), 2.0f);
				const float S = FMath::Lerp(M.Fix.RoadS, FTB::LeadS(M.Fix, Now, Config->TankSpeedMps * 100.0f), Glide);
				M.Location = Q->FTB_GetRoad().At(S) + FVector(0, 0, 150);
			}
		}
		const float Distance = FVector::Dist(Eye, M.Location);
		const float MinRadius = Distance * FMath::Tan(FMath::DegreesToRadians(MinAngularSizeDeg * 0.5f));
		float Radius = FMath::Max(M.RadiusUU, MinRadius);
		float Opacity = M.Opacity * FMath::Clamp(Age / 0.18f, 0.0f, 1.0f);
		if (M.bPing)
		{
			const float T = FMath::Clamp(Age / Life, 0.0f, 1.0f);
			Radius *= FMath::Lerp(0.5f, 1.5f, FMath::Sqrt(T));
			Opacity = M.Opacity * FMath::Clamp(Age / 0.05f, 0.0f, 1.0f) * FMath::Square(1.0f - T);
		}
		else if (M.bShell)
		{
			// Ring tightens from 1.6x to the kill radius as the shell comes in, pulsing faster near impact.
			const float T = FMath::Clamp(Age / Life, 0.0f, 1.0f);
			Radius *= FMath::Lerp(1.6f, 1.0f, T);
			Opacity *= 0.65f + 0.35f * FMath::Abs(FMath::Sin(Age * (3.0f + 9.0f * T)));
		}
		else
		{
			Opacity *= 1.0f - FMath::Square(FMath::Clamp((Age - Life * 0.6f) / (Life * 0.4f), 0.0f, 1.0f));
		}
		// G3 pass 5 (reviewer: "thin red lines cross the field"): from a low eye a flat ground ring is seen almost
		// edge-on and squashes into a hairline across the binocular frame. Tilt it toward the eye so it never reads
		// flatter than MinRingTiltDeg, and cap it to a fraction of the frame width.
		const float MaxRadius = Distance * FMath::Tan(FMath::DegreesToRadians(ViewFOV * MaxFrameFraction * 0.5f));
		Radius = FMath::Min(Radius, FMath::Max(MaxRadius, MinRadius));
		const FVector ToEye = Eye - M.Location;
		const FVector H = FVector(ToEye.X, ToEye.Y, 0.0f).GetSafeNormal();
		const float ElevDeg = FMath::RadiansToDegrees(FMath::Atan2(ToEye.Z, FVector2D(ToEye.X, ToEye.Y).Size()));
		const float Tilt = FMath::DegreesToRadians(FMath::Max(0.0f, MinRingTiltDeg - ElevDeg));
		if (!H.IsNearlyZero() && Tilt > 0.0f)
		{
			const FVector N = FVector::UpVector * FMath::Cos(Tilt) + H * FMath::Sin(Tilt);
			M.Mesh->SetWorldRotation(FRotationMatrix::MakeFromZX(N, H).Rotator());
		}
		else
		{
			M.Mesh->SetWorldRotation(FRotator::ZeroRotator);
		}
		M.Mesh->SetWorldLocation(M.Location);
		M.Mesh->SetWorldScale3D(FVector(Radius * 2.0f / 100.0f));
		M.MID->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	}
}
