// Flash to Bang - world dressing with scanned CC0 Poly Haven meshes (row 3 world pass, 2026-11-21).
// Reviewer: "ground can use more assets, for ex. grass, trees, bushes, rocks etc." The meshes are baked by
// Tools/bake_gltf.py and imported as Nanite static meshes (/Game/FlashtoBang/Models); here they are scattered as
// instances: meadow patches over the hillside and the road verges, rock clusters with ferns, bushes, stumps, logs and
// branches, and a few props at the posts. Deterministic per seed. Nothing has collision (the observer never walks
// freely: runs between posts are scripted), and tall things stay out of each post's forward view.

#include "World/FTBWorldBuilder.h"
#include "Components/PointLightComponent.h"
#include "FlashtoBang.h"
#include "Core/FTBRoundConfig.h"
#include "Core/FTBTerrain.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Math/UnrealMathUtility.h"

namespace
{
	const TCHAR* GMeadow[] = { TEXT("SM_FTB_Meadow_0"), TEXT("SM_FTB_Meadow_1"), TEXT("SM_FTB_Meadow_2"), TEXT("SM_FTB_Meadow_3"), TEXT("SM_FTB_Meadow_4") };   // 4: lush margin grass (pass 7)
	const TCHAR* GRockMoss01[] = { TEXT("SM_FTB_RockMoss01_0"), TEXT("SM_FTB_RockMoss01_1"), TEXT("SM_FTB_RockMoss01_2"), TEXT("SM_FTB_RockMoss01_3"), TEXT("SM_FTB_RockMoss01_4"), TEXT("SM_FTB_RockMoss01_5") };
	const TCHAR* GRockMoss02[] = { TEXT("SM_FTB_RockMoss02_0"), TEXT("SM_FTB_RockMoss02_1"), TEXT("SM_FTB_RockMoss02_2"), TEXT("SM_FTB_RockMoss02_3"), TEXT("SM_FTB_RockMoss02_4"), TEXT("SM_FTB_RockMoss02_5"), TEXT("SM_FTB_RockMoss02_6") };
	const TCHAR* GFern[] = { TEXT("SM_FTB_Fern_0"), TEXT("SM_FTB_Fern_1"), TEXT("SM_FTB_Fern_2"), TEXT("SM_FTB_Fern_3") };
	const TCHAR* GShrub02[] = { TEXT("SM_FTB_Shrub02_0"), TEXT("SM_FTB_Shrub02_1"), TEXT("SM_FTB_Shrub02_2"), TEXT("SM_FTB_Shrub02_3") };
	const TCHAR* GBranches[] = { TEXT("SM_FTB_Branches_0"), TEXT("SM_FTB_Branches_1"), TEXT("SM_FTB_Branches_2") };
	const TCHAR* GPebbles[] = { TEXT("SM_FTB_Rock07"), TEXT("SM_FTB_Rock09"), TEXT("SM_FTB_Stone") };
	const TCHAR* GStumps[] = { TEXT("SM_FTB_Stump01"), TEXT("SM_FTB_Stump02") };

	template <int32 N>
	const TCHAR* Pick(const TCHAR* (&Arr)[N], FRandomStream& Rng) { return Arr[Rng.RandRange(0, N - 1)]; }

	FVector2D Polar(float YawDeg, float RM) { const float A = FMath::DegreesToRadians(YawDeg); return FVector2D(FMath::Cos(A), FMath::Sin(A)) * RM; }
}

UInstancedStaticMeshComponent* AFTBWorldBuilder::DressComp(const TCHAR* Model, bool bShadow)
{
	const FName Key(*FString::Printf(TEXT("%s%s"), Model, bShadow ? TEXT("") : TEXT("_NoShadow")));
	if (TObjectPtr<UInstancedStaticMeshComponent>* Found = Dressing.Find(Key))
	{
		return Found->Get();
	}
	UStaticMesh* Mesh = FTBArt::Model(Model);
	if (!Mesh)
	{
		Dressing.Add(Key, nullptr);
		return nullptr;
	}
	if (!Mesh->HasValidNaniteData())
	{
		UE_LOG(LogFTB, Warning, TEXT("[FTB] Model %s has no Nanite data (renders its fallback mesh)"), Model);
	}
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this, Key);
	C->SetupAttachment(RootComponent);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(bShadow);
	C->bAffectDistanceFieldLighting = false;
	C->RegisterComponent();
	Dressing.Add(Key, C);
	return C;
}

void AFTBWorldBuilder::Place(const TCHAR* Model, const FVector2D& PM, float Yaw, float Scale, const FFTBTerrainParams& T, bool bShadow, float SinkCm, float SlopeAlign, float ZOffsetCm)
{
	UInstancedStaticMeshComponent* C = DressComp(Model, bShadow);
	if (!C)
	{
		return;
	}
	const float Z = FTBTerrain::HeightM(T, PM.X, PM.Y) * 100.0f;
	// Terrain normal from central differences (1 m), so rocks and patches lie on the slope.
	const float Dx = (FTBTerrain::HeightM(T, PM.X + 1.0f, PM.Y) - FTBTerrain::HeightM(T, PM.X - 1.0f, PM.Y)) * 0.5f;
	const float Dy = (FTBTerrain::HeightM(T, PM.X, PM.Y + 1.0f) - FTBTerrain::HeightM(T, PM.X, PM.Y - 1.0f)) * 0.5f;
	const FVector N = FVector(-Dx, -Dy, 1.0f).GetSafeNormal();
	const FVector Up = FMath::Lerp(FVector::UpVector, N, SlopeAlign).GetSafeNormal();
	const FQuat Tilt = FQuat::FindBetweenNormals(FVector::UpVector, Up);
	const FQuat Rot = Tilt * FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw));
	C->AddInstance(FTransform(Rot, FVector(PM.X * 100.0f, PM.Y * 100.0f, Z - SinkCm + ZOffsetCm), FVector(Scale)), false);
}

bool AFTBWorldBuilder::InPostView(const FVector2D& PM, float MaxM, float LateralSlack) const
{
	for (const FFTBPostRow& Post : PostRows)
	{
		const FVector2D Fwd = Polar(Post.ViewYaw, 1.0f);
		const FVector2D D = PM - Post.LocationM;
		const float Along = FVector2D::DotProduct(D, Fwd);
		const float Lateral = FMath::Abs(FVector2D::CrossProduct(Fwd, D));
		if (Along > -4.0f && Along < MaxM && Lateral < FMath::Max(Along, 0.0f) * LateralSlack + 12.0f)
		{
			return true;
		}
	}
	return false;
}

bool AFTBWorldBuilder::UnderPostSightlines(const FVector2D& PM, float TopM, const FFTBTerrainParams& T, const FFTBRoadPath& Road) const
{
	if (!Road.IsValid())
	{
		return false;
	}
	const float TopZ = FTBTerrain::HeightM(T, PM.X, PM.Y) + TopM;
	for (const FFTBPostRow& Post : PostRows)
	{
		const FVector2D D = PM - Post.LocationM;
		const float Along = D.Size();
		if (Along < 3.0f)
		{
			return false;
		}
		const FVector2D Dir = D / Along;
		// Only things inside a post's wide forward arc matter (behind or beside a post nothing is looked over).
		if (FVector2D::DotProduct(Dir, Polar(Post.ViewYaw, 1.0f)) < 0.35f)
		{
			continue;
		}
		const float EyeZ = FTBTerrain::HeightM(T, Post.LocationM.X, Post.LocationM.Y) + Post.EyeHeightM;
		// Only the road band matters (the column and its flashes); ground between is free to be hidden.
		for (float G = Along + 20.0f; G < Along + 2600.0f; G += 20.0f)
		{
			const FVector2D Q = Post.LocationM + Dir * G;
			float RoadDist = 0.0f;
			const float S = Road.Project(FVector(Q * 100.0f, 0.0f), RoadDist);
			if (RoadDist > 4000.0f || S > Road.BridgeEndS)
			{
				continue;
			}
			const float LineZ = EyeZ + (FTBTerrain::HeightM(T, Q.X, Q.Y) + 1.0f - EyeZ) * (Along / G);
			if (TopZ > LineZ - 0.3f)
			{
				return false;
			}
		}
	}
	return true;
}

void AFTBWorldBuilder::BuildDressing(const UFTBRoundConfig& Config, const FFTBRoadPath& Road, const FFTBTerrainParams& T, FRandomStream& Rng)
{
	PostRows = Config.Posts;
	auto RoadDistM = [&Road](const FVector2D& P)
	{
		float D = 1e9f;
		if (Road.IsValid()) { Road.Project(FVector(P * 100.0f, 0.0f), D); }
		return D * 0.01f;
	};
	auto InRiver = [&T](const FVector2D& P, float Extra) { return FMath::Abs(P.Y - FTBTerrain::RiverY(T, P.X)) < T.RiverHalfWidthM * 1.3f + Extra; };
	auto NearStructure = [this](const FVector2D& P, float R)
	{
		for (const FVector2D& O : Occupied) { if (FVector2D::DistSquared(O, P) < R * R) { return true; } }
		return false;
	};
	auto PostD = [&Config](const FVector2D& P)
	{
		float D = 1e9f;
		for (const FFTBPostRow& Post : Config.Posts) { D = FMath::Min(D, FVector2D::Distance(P, Post.LocationM)); }
		return D;
	};
	auto MeadowType = [](const FVector2D& P, float DistToPost, FRandomStream& R) -> const TCHAR*
	{
		const float Flowers = FMath::PerlinNoise2D(P / 34.0f + FVector2D(17.3f, 4.1f));
		if (Flowers > 0.22f) { return GMeadow[1]; }
		if (Flowers < -0.3f) { return GMeadow[2]; }
		if (R.FRand() < 0.3f) { return GMeadow[4]; }   // pass 7: lush tall grass in the mix
		return (DistToPost > 220.0f && R.FRand() < 0.5f) ? GMeadow[3] : GMeadow[0];
	};
	int32 Patches = 0;

	// 1. Meadow over the observers' hill: dense at the posts, thinning toward the valley; worn gaps from low-frequency noise.
	const FVector2D HillMin(-380.0f, -170.0f), HillMax(480.0f, 640.0f);
	for (float X = HillMin.X; X < HillMax.X; X += MeadowCellM)
	{
		for (float Y = HillMin.Y; Y < HillMax.Y; Y += MeadowCellM)
		{
			const FVector2D P(X + Rng.FRandRange(-0.45f, 0.45f) * MeadowCellM, Y + Rng.FRandRange(-0.45f, 0.45f) * MeadowCellM);
			const float PD = PostD(P);
			float Dens = FMath::Lerp(MeadowNearDensity, MeadowFarDensity, FMath::Clamp((PD - 60.0f) / 320.0f, 0.0f, 1.0f));
			if (FMath::PerlinNoise2D(P / 46.0f) < -0.38f) { Dens *= 0.5f; }
			if (Rng.FRand() > Dens || RoadDistM(P) < RoadHalfWidthM + 1.4f || InRiver(P, 2.0f) || NearStructure(P, 3.0f))
			{
				continue;
			}
			// The ridge observer lies behind sandbags 2.3 m ahead: keep the 3 m in front of the eye clear.
			if (FVector2D::Distance(P, Config.Posts.Num() > 2 ? Config.Posts[2].LocationM : FVector2D(1e6f)) < 2.8f) { continue; }
			Place(MeadowType(P, PD, Rng), P, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.85f, 1.2f), T, PD < 170.0f, 2.0f, 0.9f);
			++Patches;
		}
	}

	// 2. Road verges through the valley (seen through the binoculars around the column), bushes on the far side only.
	if (Road.IsValid())
	{
		for (float S = 0.0f; S < Road.BridgeS; S += 260.0f)
		{
			const FVector C = Road.At(S);
			const FVector Dir = Road.DirAt(S);
			const FVector2D Side(-Dir.Y, Dir.X);
			for (int32 Sgn = -1; Sgn <= 1; Sgn += 2)
			{
				for (int32 K = 0; K < 6; ++K)
				{
					if (Rng.FRand() > 0.8f - K * 0.11f) { continue; }
					const FVector2D P = FVector2D(C) * 0.01f + Side * Sgn * (RoadHalfWidthM + 1.5f + K * 3.4f + Rng.FRandRange(0.0f, 2.0f)) + FVector2D(Rng.FRandRange(-1.2f, 1.2f), Rng.FRandRange(-1.2f, 1.2f));
					if (InRiver(P, 1.0f) || NearStructure(P, 3.0f) || RoadDistM(P) < RoadHalfWidthM + 1.2f) { continue; }
					Place(Rng.FRand() < 0.5f ? GMeadow[4] : MeadowType(P, 1000.0f, Rng), P, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 1.4f), T, false, 2.0f, 0.9f);   // pass 7: lush verges
					++Patches;
				}
				const FVector2D Far = FVector2D(C) * 0.01f + Side * Sgn * Rng.FRandRange(RoadHalfWidthM + 4.0f, 30.0f);
				if (Rng.FRand() < 0.16f && !BlocksSightline(Far, SightlineBandLowM, Road) && !InRiver(Far, 3.0f) && !NearStructure(Far, 10.0f) && RoadDistM(Far) > RoadHalfWidthM + 3.0f)
				{
					Place(Pick(GShrub02, Rng), Far, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 1.8f), T, true, 10.0f, 0.4f);
				}
			}
		}
	}

	// 3. Rock clusters with ferns, pebbles and dry branches: on the hill, kept out of the near forward views.
	int32 Rocks = 0;
	for (int32 K = 0, Try = 0; K < HillRockClusters && Try < HillRockClusters * 20; ++Try)
	{
		const FVector2D C(Rng.FRandRange(HillMin.X, HillMax.X), Rng.FRandRange(HillMin.Y, HillMax.Y));
		if (InPostView(C, 45.0f) || RoadDistM(C) < RoadHalfWidthM + 5.0f || InRiver(C, 4.0f) || NearStructure(C, 14.0f)) { continue; }
		++K;
		const int32 N = Rng.RandRange(1, 3);
		for (int32 R = 0; R < N; ++R)
		{
			const FVector2D P = C + FVector2D(Rng.FRandRange(-2.5f, 2.5f), Rng.FRandRange(-2.5f, 2.5f));
			const bool bBig = Rng.FRand() < 0.5f;
			const float S = bBig ? Rng.FRandRange(0.35f, 0.75f) : Rng.FRandRange(0.5f, 1.0f);
			Place(bBig ? Pick(GRockMoss01, Rng) : Pick(GRockMoss02, Rng), P, Rng.FRandRange(0.0f, 360.0f), S, T, true, 25.0f * S, 0.7f);
			++Rocks;
		}
		for (int32 F = Rng.RandRange(2, 4); F > 0; --F)
		{
			Place(Pick(GFern, Rng), C + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(1.5f, 3.5f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.9f, 1.5f), T, true, 3.0f, 0.8f);
		}
		for (int32 F = Rng.RandRange(3, 7); F > 0; --F)
		{
			Place(Pick(GPebbles, Rng), C + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(1.0f, 4.5f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.5f, 3.5f), T, false, 2.0f, 1.0f);
		}
		if (Rng.FRand() < 0.4f)
		{
			Place(Pick(GBranches, Rng), C + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(2.0f, 4.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 1.6f), T, true, 4.0f, 1.0f);
		}
	}

	// 4. Bushes, flowering strips, stumps, fallen trunks and branches over the hill.
	auto HillSpot = [&](float MinClearM, float ViewM, FVector2D& Out)
	{
		for (int32 Try = 0; Try < 40; ++Try)
		{
			Out = FVector2D(Rng.FRandRange(HillMin.X, HillMax.X), Rng.FRandRange(HillMin.Y, HillMax.Y));
			if (!InPostView(Out, ViewM) && RoadDistM(Out) > RoadHalfWidthM + 2.5f && !InRiver(Out, 3.0f) && !NearStructure(Out, MinClearM)) { return true; }
		}
		return false;
	};
	FVector2D P;
	for (int32 K = 0; K < HillBushes; ++K)
	{
		if (!HillSpot(12.0f, 55.0f, P)) { continue; }
		const int32 N = Rng.RandRange(1, 3);
		for (int32 B = 0; B < N; ++B)
		{
			Place(Pick(GShrub02, Rng), P + FVector2D(Rng.FRandRange(-2.0f, 2.0f), Rng.FRandRange(-2.0f, 2.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.7f, 1.4f), T, true, 8.0f, 0.4f);
		}
	}
	for (int32 K = 0; K < 50; ++K)
	{
		if (HillSpot(6.0f, 10.0f, P)) { Place(TEXT("SM_FTB_Shrub01"), P, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.8f, 1.3f), T, true, 2.0f, 0.9f); }
		if (HillSpot(4.0f, 6.0f, P)) { Place(TEXT("SM_FTB_Shrub04"), P, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.4f, 2.4f), T, true, 2.0f, 0.9f); }
	}
	for (int32 K = 0; K < 18; ++K)
	{
		if (HillSpot(10.0f, 25.0f, P)) { Place(Pick(GStumps, Rng), P, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.7f, 1.0f), T, true, 6.0f, 0.5f); }
	}
	for (int32 K = 0; K < 14; ++K)
	{
		if (HillSpot(10.0f, 25.0f, P)) { Place(TEXT("SM_FTB_Log"), P, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.9f, 1.4f), T, true, 6.0f, 1.0f); }
	}
	for (int32 K = 0; K < 30; ++K)
	{
		if (HillSpot(6.0f, 8.0f, P)) { Place(Pick(GBranches, Rng), P, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 1.6f), T, true, 3.0f, 1.0f); }
	}

	// 5. Boulders and mossy rocks across the valley floor (low enough to leave the column in view).
	for (int32 K = 0, Try = 0; K < ValleyRocks && Try < ValleyRocks * 10; ++Try)
	{
		const FVector2D V(Rng.FRandRange(-2000.0f, 1700.0f), Rng.FRandRange(450.0f, 2100.0f));
		if (!IsClear(V, 10.0f, Road, T)) { continue; }
		++K;
		const bool bBoulder = Rng.FRand() < 0.35f;
		const float S = bBoulder ? Rng.FRandRange(0.6f, 1.1f) : Rng.FRandRange(0.6f, 1.2f);
		if (bBoulder && BlocksSightline(V, SightlineBandLowM, Road)) { continue; }
		Place(bBoulder ? TEXT("SM_FTB_Boulder") : Pick(GRockMoss02, Rng), V, Rng.FRandRange(0.0f, 360.0f), S, T, true, 20.0f * S, 0.6f);
		for (int32 F = Rng.RandRange(0, 2); F > 0; --F)
		{
			Place(Pick(GShrub02, Rng), V + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(2.0f, 4.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.6f, 1.1f), T, true, 8.0f, 0.4f);
		}
	}

	// 5b. Bush thickets across the valley floor: 3-8 scanned bushes with a meadow skirt, away from the posts' side of the road.
	for (int32 K = 0, Try = 0; K < ValleyThickets && Try < ValleyThickets * 10; ++Try)
	{
		const FVector2D V(Rng.FRandRange(-2300.0f, 2000.0f), Rng.FRandRange(480.0f, 2500.0f));
		if (!IsClear(V, 14.0f, Road, T) || BlocksSightline(V, SightlineBandLowM, Road)) { continue; }
		++K;
		for (int32 B = Rng.RandRange(3, 8); B > 0; --B)
		{
			const FVector2D Q = V + FVector2D(Rng.FRandRange(-7.0f, 7.0f), Rng.FRandRange(-5.0f, 5.0f));
			Place(Pick(GShrub02, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.1f, 2.2f), T, true, 10.0f, 0.4f);
		}
		for (int32 M2 = Rng.RandRange(4, 9); M2 > 0; --M2)
		{
			Place(GMeadow[Rng.RandRange(0, 2)], V + FVector2D(Rng.FRandRange(-10.0f, 10.0f), Rng.FRandRange(-8.0f, 8.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.2f, 1.6f), T, false, 2.0f, 0.9f);
		}
	}

	// 5c. Hill foot (200-600 m below the posts): thickets and scanned trees break up the long flat slope; the posts look
	// over them (60-90 m above), and the road band stays clear.
	for (int32 K = 0, Try = 0; K < 150 && Try < 3000; ++Try)
	{
		const FVector2D V(Rng.FRandRange(-380.0f, 300.0f), Rng.FRandRange(230.0f, 600.0f));
		if (!IsClear(V, 12.0f, Road, T) || BlocksSightline(V, SightlineBandLowM, Road) || InPostView(V, 160.0f, 0.8f)) { continue; }
		++K;
		// No scanned trees this far out: their leaf cut-outs thin to bare sticks at 300 m+ (frames 2026-11-21).
		for (int32 B = Rng.RandRange(2, 6); B > 0; --B)
		{
			Place(Pick(GShrub02, Rng), V + FVector2D(Rng.FRandRange(-6.0f, 6.0f), Rng.FRandRange(-5.0f, 5.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 2.0f), T, true, 10.0f, 0.4f);
		}
	}

	// 7. G3 fix 1 (2026-11-21): the posts' own forward views. The church eye is 19.7 m up and its lower frame showed bare
	// meadow; 2 m patches are a few pixels there. Dress it with things big enough to read at 50-500 m (thickets, rock
	// outcrops, flower beds, deadwood, short hedge runs), each kept under every post's line of sight to the road.
	int32 ViewGroups = 0;
	for (const FFTBPostRow& Post : Config.Posts)
	{
		if (Post.EyeHeightM < 4.0f) { continue; }   // the ridge observer lies on the ground: its view stays open (user 2026-11-19)
		for (int32 K = 0, Try = 0; K < NearViewGroups && Try < NearViewGroups * 12; ++Try)
		{
			const float Along = FMath::Lerp(40.0f, 520.0f, FMath::Pow(Rng.FRand(), 1.3f));
			const FVector2D C = Post.LocationM + Polar(Post.ViewYaw + Rng.FRandRange(-48.0f, 48.0f), Along);
			if (RoadDistM(C) < RoadHalfWidthM + 8.0f || InRiver(C, 6.0f) || NearStructure(C, 12.0f)) { continue; }
			const float Kind = Rng.FRand();
			// (Copses of scanned trees were tried here: at 150 m+ from the tower they read as bare sticks; card copses are built in Build().)
			if (Kind < 0.44f)
			{
				// Thicket: 6-14 scanned bushes over ~16 m with a nettle and fern skirt (a dark mass that reads at 500 m).
				const float SMax = Rng.FRandRange(1.5f, 2.4f);
				if (!UnderPostSightlines(C, 1.7f * SMax, T, Road)) { continue; }
				const float Ang = Rng.FRandRange(0.0f, 180.0f);
				for (int32 B = Rng.RandRange(6, 14); B > 0; --B)
				{
					const FVector2D Q = C + Polar(Ang, Rng.FRandRange(-8.0f, 8.0f)) + Polar(Ang + 90.0f, Rng.FRandRange(-3.5f, 3.5f));
					Place(Pick(GShrub02, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.9f, SMax), T, true, 10.0f, 0.4f);
				}
				for (int32 F = Rng.RandRange(3, 6); F > 0; --F)
				{
					Place(Rng.FRand() < 0.5f ? Pick(GFern, Rng) : GMeadow[2], C + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(5.0f, 9.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.2f, 1.8f), T, true, 3.0f, 0.8f);
				}
			}
			else if (Kind < 0.64f)
			{
				// Rock outcrop: 3-6 mossy rocks (2-4 m) breaking the slope, ferns and pebbles at the foot.
				const float SMax = Rng.FRandRange(0.8f, 1.3f);
				if (!UnderPostSightlines(C, 1.8f * SMax, T, Road)) { continue; }
				for (int32 R = Rng.RandRange(3, 6); R > 0; --R)
				{
					const float S = Rng.FRandRange(0.5f, SMax);
					Place(Rng.FRand() < 0.5f ? Pick(GRockMoss01, Rng) : Pick(GRockMoss02, Rng), C + FVector2D(Rng.FRandRange(-4.0f, 4.0f), Rng.FRandRange(-4.0f, 4.0f)), Rng.FRandRange(0.0f, 360.0f), S, T, true, 22.0f * S, 0.7f);
				}
				for (int32 F = Rng.RandRange(3, 6); F > 0; --F)
				{
					Place(Pick(GFern, Rng), C + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(3.0f, 6.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.1f, 1.7f), T, true, 3.0f, 0.8f);
				}
				for (int32 F = Rng.RandRange(4, 8); F > 0; --F)
				{
					Place(Pick(GPebbles, Rng), C + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(2.0f, 7.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(2.0f, 4.0f), T, false, 2.0f, 1.0f);
				}
			}
			else if (Kind < 0.82f)
			{
				// Flower bed: a 12-20 m drift of the flowering meadow, lighter than the grass around it (tonal separation).
				if (!UnderPostSightlines(C, 1.4f, T, Road)) { continue; }
				const float Ang = Rng.FRandRange(0.0f, 180.0f);
				for (int32 F = Rng.RandRange(14, 26); F > 0; --F)
				{
					const FVector2D Q = C + Polar(Ang, Rng.FRandRange(-13.0f, 13.0f)) + Polar(Ang + 90.0f, Rng.FRandRange(-5.0f, 5.0f));
					Place(GMeadow[1], Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.3f, 1.7f), T, false, 2.0f, 0.9f);
				}
			}
			else if (Kind < 0.9f)
			{
				// Deadwood: a fallen trunk with stumps, branches and ferns.
				if (!UnderPostSightlines(C, 1.0f, T, Road)) { continue; }
				Place(TEXT("SM_FTB_Log"), C, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.2f, 1.8f), T, true, 6.0f, 1.0f);
				Place(Pick(GStumps, Rng), C + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(3.0f, 5.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.9f, 1.3f), T, true, 6.0f, 0.5f);
				for (int32 F = Rng.RandRange(2, 4); F > 0; --F)
				{
					Place(Rng.FRand() < 0.5f ? Pick(GBranches, Rng) : Pick(GFern, Rng), C + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(1.5f, 4.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 1.6f), T, true, 3.0f, 1.0f);
				}
			}
			else
			{
				// Short hedge run across the slope (a field edge): bushes every ~2.4 m for 25-60 m.
				const float Len = Rng.FRandRange(25.0f, 60.0f);
				const FVector2D Dir = Polar(Post.ViewYaw + 90.0f + Rng.FRandRange(-25.0f, 25.0f), 1.0f);
				if (!UnderPostSightlines(C, 2.6f, T, Road) || !UnderPostSightlines(C + Dir * Len, 2.6f, T, Road)) { continue; }
				for (float D = 0.0f; D < Len; D += Rng.FRandRange(1.8f, 3.0f))
				{
					const FVector2D Q = C + Dir * D + FVector2D(Rng.FRandRange(-0.8f, 0.8f), Rng.FRandRange(-0.8f, 0.8f));
					if (RoadDistM(Q) < RoadHalfWidthM + 6.0f || NearStructure(Q, 8.0f)) { continue; }
					Place(Pick(GShrub02, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 1.5f), T, true, 10.0f, 0.4f);
					if (Rng.FRand() < 0.5f) { Place(GMeadow[2], Q + FVector2D(Rng.FRandRange(-2.0f, 2.0f), Rng.FRandRange(-2.0f, 2.0f)), Rng.FRandRange(0.0f, 360.0f), 1.3f, T, false, 2.0f, 0.9f); }
				}
			}
			++K;
			++ViewGroups;
		}
	}

	// 8. G3 fix 2: the binocular mid-ground (100-900 m from the posts) along the road: field-clearance rock piles and
	// verge shrubs both sides, and short hedges running off the far verge, so the road reads against something.
	int32 VergeGroups = 0;
	if (Road.IsValid())
	{
		for (float S = 0.0f; S < Road.BridgeS; S += Rng.FRandRange(1800.0f, 3400.0f))
		{
			const FVector C3 = Road.At(S);
			const FVector Dir3 = Road.DirAt(S);
			const FVector2D Along2(Dir3.X, Dir3.Y), Side(-Dir3.Y, Dir3.X);
			const int32 Sgn = Rng.FRand() < 0.5f ? -1 : 1;
			const FVector2D C = FVector2D(C3) * 0.01f + Side * Sgn * Rng.FRandRange(RoadHalfWidthM + 5.0f, RoadHalfWidthM + 18.0f);
			if (InRiver(C, 4.0f) || NearStructure(C, 10.0f) || !UnderPostSightlines(C, 1.4f, T, Road)) { continue; }
			++VergeGroups;
			for (int32 R = Rng.RandRange(2, 5); R > 0; --R)
			{
				const float Sc = Rng.FRandRange(0.45f, 0.9f);
				Place(Pick(GRockMoss02, Rng), C + FVector2D(Rng.FRandRange(-3.0f, 3.0f), Rng.FRandRange(-3.0f, 3.0f)), Rng.FRandRange(0.0f, 360.0f), Sc, T, true, 20.0f * Sc, 0.7f);
			}
			for (int32 B = Rng.RandRange(2, 5); B > 0; --B)
			{
				Place(Pick(GShrub02, Rng), C + FVector2D(Rng.FRandRange(-5.0f, 5.0f), Rng.FRandRange(-5.0f, 5.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.8f, 1.2f), T, true, 8.0f, 0.4f);
			}
			// A hedge off the verge on the side away from the posts (it can stand taller there).
			if (Rng.FRand() < 0.45f && BlocksSightline(C, SightlineBandLowM, Road) == false)
			{
				const FVector2D Out = (Sgn > 0 ? Side : -Side);
				const float Len = Rng.FRandRange(30.0f, 110.0f);
				for (float D = 6.0f; D < Len; D += Rng.FRandRange(2.0f, 3.2f))
				{
					const FVector2D Q = C + Out * D + Along2 * Rng.FRandRange(-0.8f, 0.8f);
					if (InRiver(Q, 2.0f) || NearStructure(Q, 8.0f) || RoadDistM(Q) < RoadHalfWidthM + 4.0f) { continue; }
					Place(Pick(GShrub02, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.2f, 1.9f), T, true, 10.0f, 0.4f);
				}
			}
		}
	}

	// 9. G3 fix 4: barn and house bases: a nettle and weed skirt along every wall, rubble at the corners, and yard clutter.
	for (const FHouseSpot& H : HouseSpots)
	{
		const FRotator HR(0, H.Yaw, 0);
		const FVector2D Ax(FVector2D(HR.RotateVector(FVector(1, 0, 0)))), Ay(FVector2D(HR.RotateVector(FVector(0, 1, 0))));
		for (int32 Wall = 0; Wall < 4; ++Wall)
		{
			const bool bX = Wall < 2;
			const float Sg = (Wall % 2) ? -1.0f : 1.0f;
			const FVector2D Normal = (bX ? Ax : Ay) * Sg, Tang = bX ? Ay : Ax;
			const float Half = bX ? H.HalfM.Y : H.HalfM.X, Off = bX ? H.HalfM.X : H.HalfM.Y;
			for (float D = -Half; D < Half; D += Rng.FRandRange(1.4f, 2.2f))
			{
				const FVector2D Q = H.CentreM + Normal * (Off + Rng.FRandRange(0.4f, 1.3f)) + Tang * D;
				if (RoadDistM(Q) < RoadHalfWidthM + 0.8f || InRiver(Q, 1.0f)) { continue; }
				Place(GMeadow[Rng.FRand() < 0.6f ? 2 : 3], Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.7f, 1.05f), T, false, 2.0f, 0.9f);
			}
		}
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			if (Rng.FRand() < 0.35f) { continue; }
			const FVector2D Q = H.CentreM + Ax * H.HalfM.X * ((Corner & 1) ? -1.0f : 1.0f) * 1.12f + Ay * H.HalfM.Y * ((Corner & 2) ? -1.0f : 1.0f) * 1.12f;
			if (RoadDistM(Q) < RoadHalfWidthM + 1.0f) { continue; }
			Place(Pick(GRockMoss02, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.2f, 0.38f), T, true, 6.0f, 0.7f);
			for (int32 F = Rng.RandRange(3, 6); F > 0; --F)
			{
				Place(Pick(GPebbles, Rng), Q + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(0.4f, 2.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(2.5f, 4.5f), T, false, 1.0f, 1.0f);
			}
			if (Rng.FRand() < 0.4f) { Place(Pick(GShrub02, Rng), Q + Polar(Rng.FRandRange(0, 360), 1.5f), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.6f, 1.0f), T, true, 8.0f, 0.4f); }
		}
		// Yard clutter on one long side: crates, a log pile or a stump with an axe-block look.
		const FVector2D Yard = H.CentreM + Ay * (H.HalfM.Y + 2.2f) * (Rng.FRand() < 0.5f ? 1.0f : -1.0f) + Ax * Rng.FRandRange(-H.HalfM.X, H.HalfM.X) * 0.6f;
		if (RoadDistM(Yard) > RoadHalfWidthM + 2.0f && !InRiver(Yard, 2.0f))
		{
			const float Pk = Rng.FRand();
			if (Pk < 0.35f)
			{
				Place(TEXT("SM_FTB_CrateWood"), Yard, H.Yaw + Rng.FRandRange(-10.0f, 10.0f), 1.0f, T, true, 0.0f, 0.3f);
				Place(TEXT("SM_FTB_Barrel"), Yard + FVector2D(Rng.FRandRange(1.2f, 1.8f), Rng.FRandRange(-0.6f, 0.6f)), Rng.FRandRange(0.0f, 360.0f), 1.0f, T, true, 0.0f, 0.3f);   // pass 6
				Place(TEXT("SM_FTB_CrateOld"), Yard + Ax * 1.6f, H.Yaw + Rng.FRandRange(-20.0f, 20.0f), 1.0f, T, true, 0.0f, 0.3f);
			}
			else if (Pk < 0.7f)
			{
				for (int32 L = 0; L < 3; ++L) { Place(TEXT("SM_FTB_Log"), Yard + Ay * (L == 0 ? 0.0f : (L == 1 ? 0.34f : 0.17f)), H.Yaw + Rng.FRandRange(-4.0f, 4.0f), Rng.FRandRange(0.9f, 1.1f), T, true, 4.0f, 0.2f, L == 2 ? 26.0f : 0.0f); }
			}
			else
			{
				Place(Pick(GStumps, Rng), Yard, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.6f, 0.8f), T, true, 6.0f, 0.5f);
				Place(Pick(GBranches, Rng), Yard + Ax * 1.5f, Rng.FRandRange(0.0f, 360.0f), 1.3f, T, true, 3.0f, 1.0f);
			}
		}
	}
	// 10. G3 pass 3: field fills. Flower and rough fields are covered in their own meadow; every field gets a meadow
	// strip inside its edges, 0-3 bush clumps inside, and a pile of field-clearance stones.
	int32 FieldPatches = 0;
	for (const FFieldSpot& F : FieldSpots)
	{
		auto Ok = [&](const FVector2D& Q) { return RoadDistM(Q) > RoadHalfWidthM + 3.0f && !NearStructure(Q, 6.0f) && !InRiver(Q, 2.0f); };
		if (F.Fill == 1 || F.Fill == 2)
		{
			for (float U = 0.03f; U < 0.97f; U += 0.04f)
			{
				for (float W = 0.03f; W < 0.97f; W += 0.055f)
				{
					const FVector2D Q = FieldPoint(F, U + Rng.FRandRange(-0.012f, 0.012f), W + Rng.FRandRange(-0.015f, 0.015f));
					if (!Ok(Q)) { continue; }
					const TCHAR* M = F.Fill == 1 ? GMeadow[1] : (Rng.FRand() < 0.85f ? GMeadow[2] : Pick(GFern, Rng));
					Place(M, Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.25f, 1.55f), T, false, 2.0f, 0.9f);
					++FieldPatches;
				}
			}
		}
		// Meadow strip just inside each edge (field margins grow long).
		for (int32 E = 0; E < 4; ++E)
		{
			const FVector2D A = F.Corners[E], B = F.Corners[(E + 1) % 4];
			const FVector2D In = ((F.Corners[0] + F.Corners[1] + F.Corners[2] + F.Corners[3]) * 0.25f - (A + B) * 0.5f).GetSafeNormal();
			const float Len = FVector2D::Distance(A, B);
			// Pass 7: two rows (the margin read as a dotted line from the posts), the inner one lush tall grass.
			for (float D = 2.0f; D < Len - 2.0f; D += 2.6f)
			{
				for (int32 Row = 0; Row < 2; ++Row)
				{
					const FVector2D Q = FMath::Lerp(A, B, (D + Row * 1.3f) / Len) + In * (Row == 0 ? Rng.FRandRange(1.5f, 2.8f) : Rng.FRandRange(4.0f, 5.5f));
					if (!Ok(Q)) { continue; }
					const TCHAR* Mdw = Row == 1 ? GMeadow[4] : (F.Fill == 1 ? GMeadow[2] : (Rng.FRand() < 0.5f ? GMeadow[4] : GMeadow[1]));
					Place(Mdw, Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.15f, 1.5f), T, false, 2.0f, 0.9f);
					++FieldPatches;
				}
			}
		}
		// Bush clumps inside the field.
		for (int32 K = Rng.RandRange(0, 3); K > 0; --K)
		{
			const FVector2D Q = FieldPoint(F, Rng.FRandRange(0.2f, 0.8f), Rng.FRandRange(0.2f, 0.8f));
			if (!Ok(Q) || !UnderPostSightlines(Q, 3.2f, T, Road)) { continue; }
			for (int32 B = Rng.RandRange(3, 7); B > 0; --B)
			{
				Place(Pick(GShrub02, Rng), Q + FVector2D(Rng.FRandRange(-4.0f, 4.0f), Rng.FRandRange(-4.0f, 4.0f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 1.8f), T, true, 10.0f, 0.4f);
			}
		}
		// Field-clearance stones piled at one edge.
		const FVector2D Pile = FieldPoint(F, Rng.FRandRange(0.1f, 0.9f), Rng.FRand() < 0.5f ? 0.04f : 0.96f);
		if (Ok(Pile))
		{
			for (int32 R = Rng.RandRange(2, 4); R > 0; --R)
			{
				const float Sc = Rng.FRandRange(0.25f, 0.5f);
				Place(Pick(GRockMoss02, Rng), Pile + FVector2D(Rng.FRandRange(-2.0f, 2.0f), Rng.FRandRange(-2.0f, 2.0f)), Rng.FRandRange(0.0f, 360.0f), Sc, T, true, 15.0f * Sc, 0.7f);
			}
		}
	}
	UE_LOG(LogFTB, Log, TEXT("[FTB] Dressing G3: %d field patches"), FieldPatches);
	UE_LOG(LogFTB, Log, TEXT("[FTB] Dressing G3: %d forward-view groups, %d verge groups, %d dressed houses"), ViewGroups, VergeGroups, HouseSpots.Num());

	// 6. Props at the posts (the observer's kit). Heights relative to each post's own ground (the structures use it).
	auto AtPost = [&](int32 PostIdx, const TCHAR* Model, const FVector2D& LocalM, float Yaw, float AboveGroundCm, float Scale = 1.0f)
	{
		if (!Config.Posts.IsValidIndex(PostIdx)) { return; }
		const FVector2D W = Config.Posts[PostIdx].LocationM + LocalM;
		const float PostZ = FTBTerrain::HeightM(T, Config.Posts[PostIdx].LocationM.X, Config.Posts[PostIdx].LocationM.Y) * 100.0f;
		const float HereZ = FTBTerrain::HeightM(T, W.X, W.Y) * 100.0f;
		Place(Model, W, Yaw, Scale, T, true, 0.0f, 0.0f, PostZ - HereZ + AboveGroundCm);
	};
	// Church tower: radio on the belfry boards (17.98 m), crate and jerrycan by the door.
	// G3 pass 2: the radio and an ammo box sit on the north parapet coping (18.74 m), in the bottom of the start frame.
	// Pass 5: the radio moved left of centre (at -1.25 m it sat under the bottom-right HUD panel).
	AtPost(0, TEXT("SM_FTB_Radio"), FVector2D(0.45f, 2.75f), 184.0f, 1874.0f);
	AtPost(0, TEXT("SM_FTB_AmmoBox"), FVector2D(1.5f, 2.72f), 95.0f, 1874.0f, 1.6f);
	// Pass 5 (reviewer: "the left merlon is near-black"): a warm fill by the bell-frame post, a practical
	// (RULES §4: 70-260 cd) that lifts the belfry's shaded inner faces and the parapet props.
	if (Config.Posts.Num() > 0)
	{
		const FVector2D LP = Config.Posts[0].LocationM + FVector2D(-1.45f, -1.4f);
		const float LZ = FTBTerrain::HeightM(T, Config.Posts[0].LocationM.X, Config.Posts[0].LocationM.Y) * 100.0f + 2010.0f;
		UPointLightComponent* Lantern = NewObject<UPointLightComponent>(this);
		Lantern->SetupAttachment(RootComponent);
		Lantern->SetWorldLocation(FVector(LP.X * 100.0f, LP.Y * 100.0f, LZ));
		Lantern->SetIntensityUnits(ELightUnits::Candelas);
		Lantern->SetIntensity(BelfryLanternCd);
		Lantern->SetLightColor(FLinearColor(1.0f, 0.72f, 0.45f));
		Lantern->SetAttenuationRadius(650.0f);
		Lantern->SetCastShadows(false);
		Lantern->RegisterComponent();
	}
	AtPost(0, TEXT("SM_FTB_Jerrycan"), FVector2D(0.9f, 1.6f), 160.0f, 1798.0f);
	AtPost(0, TEXT("SM_FTB_CrateWood"), FVector2D(-1.75f, 1.7f), 3.0f, 1798.0f);
	AtPost(0, TEXT("SM_FTB_CrateWood"), FVector2D(2.2f, 4.4f), 8.0f, 0.0f);
	AtPost(0, TEXT("SM_FTB_Jerrycan"), FVector2D(3.4f, 3.9f), 70.0f, 0.0f);
	// Haystack: crates and a jerrycan by the cart on the west side.
	AtPost(1, TEXT("SM_FTB_CrateOld"), FVector2D(-6.6f, -5.6f), 25.0f, -2.0f);
	AtPost(1, TEXT("SM_FTB_Jerrycan"), FVector2D(-6.0f, -1.4f), 110.0f, -2.0f);
	// G3 pass 6 (reviewer: "no haystack-edge kit in the near layer"): the observer's kit on the rick's forward lip
	// (flat top 4.75 m, radius ~2.5 m), low in the haystack view: two sacks as a rest, the rifle, a storm lantern.
	AtPost(1, TEXT("SM_FTB_Sack"), FVector2D(-0.75f, 1.95f), 8.0f, 470.0f, 1.1f);
	AtPost(1, TEXT("SM_FTB_Sack"), FVector2D(0.45f, 2.05f), -6.0f, 470.0f, 1.1f);
	AtPost(1, TEXT("SM_FTB_Rifle"), FVector2D(-0.1f, 1.35f), 12.0f, 476.0f);
	AtPost(1, TEXT("SM_FTB_Lantern"), FVector2D(1.25f, 1.2f), 30.0f, 474.0f, 1.2f);
	// Pass 7 (G3: "the haystack wide view has no near layer"; "empty near floor and a bare road verge"): the 6.6 m
	// eye sees the ground from ~14 m out, so the yard in front of the rick (13-50 m) is dressed: a log pile, barrels,
	// crates and sacks, stumps, ferns and rocks in lush grass, and a low bush line across the field edge at ~42 m.
	if (Config.Posts.IsValidIndex(1))
	{
		const FFTBPostRow& Hay = Config.Posts[1];
		const FVector2D F = Polar(Hay.ViewYaw, 1.0f), L(-F.Y, F.X);
		auto Yard = [&](float Along, float Side) { return Hay.LocationM + F * Along + L * Side; };
		auto YardOk = [&](const FVector2D& Q, float TopM) { return RoadDistM(Q) > RoadHalfWidthM + 3.0f && !InRiver(Q, 2.0f) && (TopM < 1.0f || UnderPostSightlines(Q, TopM, T, Road)); };
		int32 Apron = 0;
		for (float Along = 13.0f; Along < 50.0f; Along += 1.9f)
		{
			for (float Side = -34.0f; Side < 34.0f; Side += 2.1f)
			{
				const FVector2D Q = Yard(Along + Rng.FRandRange(-0.7f, 0.7f), Side + Rng.FRandRange(-0.8f, 0.8f));
				if (!YardOk(Q, 0.0f) || Rng.FRand() < 0.15f) { continue; }
				Place(Rng.FRand() < 0.55f ? GMeadow[4] : MeadowType(Q, 30.0f, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.95f, 1.3f), T, false, 2.0f, 0.9f);
				++Apron;
			}
		}
		const FVector2D LogPile = Yard(19.0f, -7.0f);
		if (YardOk(LogPile, 1.2f))
		{
			const float Yaw = Hay.ViewYaw + 70.0f;
			for (int32 K = 0; K < 5; ++K)
			{
				const FVector2D Q = LogPile + L * (K < 3 ? (K - 1) * 0.34f : (K - 3.5f) * 0.34f);
				Place(TEXT("SM_FTB_Log"), Q, Yaw + Rng.FRandRange(-4.0f, 4.0f), Rng.FRandRange(0.95f, 1.1f), T, true, 4.0f, 0.2f, K < 3 ? 0.0f : 27.0f);
			}
			Place(Pick(GBranches, Rng), LogPile + F * 2.2f, Rng.FRandRange(0.0f, 360.0f), 1.3f, T, true, 3.0f, 1.0f);
		}
		const FVector2D Store = Yard(17.0f, 6.5f);
		if (YardOk(Store, 1.2f))
		{
			Place(TEXT("SM_FTB_Barrel"), Store, Rng.FRandRange(0.0f, 360.0f), 1.0f, T, true, 2.0f, 0.3f);
			Place(TEXT("SM_FTB_Barrel"), Store + L * 0.62f + F * 0.2f, Rng.FRandRange(0.0f, 360.0f), 1.0f, T, true, 2.0f, 0.3f);
			Place(TEXT("SM_FTB_CrateWood"), Store + F * 1.4f - L * 0.4f, Hay.ViewYaw + 12.0f, 1.0f, T, true, 0.0f, 0.3f);
			Place(TEXT("SM_FTB_CrateOld"), Store + F * 1.5f + L * 1.6f, Hay.ViewYaw - 20.0f, 0.9f, T, true, 0.0f, 0.3f);
			Place(TEXT("SM_FTB_Sack"), Store - F * 1.0f - L * 1.2f, Hay.ViewYaw + 75.0f, 1.2f, T, true, 0.0f, 0.5f);
			Place(TEXT("SM_FTB_Sack"), Store - F * 1.1f - L * 0.55f, Hay.ViewYaw + 95.0f, 1.15f, T, true, 0.0f, 0.5f);
			Place(TEXT("SM_FTB_Sack"), Store - F * 1.05f - L * 0.85f, Hay.ViewYaw + 88.0f, 1.1f, T, true, 0.0f, 0.5f, 16.0f);
		}
		for (int32 K = 0; K < 10; ++K)
		{
			const FVector2D Q = Yard(Rng.FRandRange(15.0f, 45.0f), Rng.FRandRange(-30.0f, 30.0f));
			if (!YardOk(Q, 1.0f) || FVector2D::Distance(Q, Store) < 4.0f || FVector2D::Distance(Q, LogPile) < 4.0f) { continue; }
			switch (K % 4)
			{
			case 0: Place(Pick(GStumps, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.7f, 0.95f), T, true, 6.0f, 0.5f); break;
			case 1: Place(Pick(GRockMoss02, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.5f, 0.9f), T, true, 12.0f, 0.7f); break;
			case 2: for (int32 Fn = 0; Fn < 3; ++Fn) { Place(Pick(GFern, Rng), Q + Polar(Rng.FRandRange(0, 360), Rng.FRandRange(0.5f, 1.8f)), Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(1.0f, 1.5f), T, true, 3.0f, 0.8f); } break;
			default: Place(TEXT("SM_FTB_Shrub01"), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.8f, 1.2f), T, true, 2.0f, 0.9f); break;
			}
		}
		for (float Side = -36.0f; Side < 36.0f; Side += Rng.FRandRange(3.0f, 4.2f))
		{
			const FVector2D Q = Yard(42.0f + 0.08f * Side + Rng.FRandRange(-1.0f, 1.0f), Side);
			if (!YardOk(Q, 2.4f) || Rng.FRand() < 0.12f) { continue; }
			Place(Pick(GShrub02, Rng), Q, Rng.FRandRange(0.0f, 360.0f), Rng.FRandRange(0.9f, 1.4f), T, true, 8.0f, 0.4f);
		}
		UE_LOG(LogFTB, Log, TEXT("[FTB] Haystack apron: %d meadow patches"), Apron);
	}
	// Pass 7 (G3: belfry "add weathering"): small ferns rooted in the coping joints of the front parapet.
	AtPost(0, GFern[1], FVector2D(-1.62f, 2.82f), 40.0f, 1872.0f, 0.32f);
	AtPost(0, GFern[3], FVector2D(-1.95f, 2.7f), 200.0f, 1872.0f, 0.26f);
	AtPost(0, GFern[2], FVector2D(2.1f, 2.85f), 120.0f, 1872.0f, 0.24f);
	// Ridge: radio and ammo box on the sandbags, crate and jerrycan behind the observer, rocks around the back.
	AtPost(2, TEXT("SM_FTB_Radio"), Polar(126.0f, 2.25f), 126.0f + 90.0f, 63.0f);
	AtPost(2, TEXT("SM_FTB_AmmoBox"), Polar(58.0f, 2.3f), 58.0f + 80.0f, 63.0f);
	AtPost(2, TEXT("SM_FTB_CrateWood"), Polar(235.0f, 1.2f), 235.0f, -3.0f);
	AtPost(2, TEXT("SM_FTB_Jerrycan"), Polar(205.0f, 1.7f), 15.0f, -2.0f);
	if (Config.Posts.IsValidIndex(2))
	{
		for (int32 K = 0; K < 7; ++K)
		{
			const float A = 190.0f + K * 26.0f + Rng.FRandRange(-8.0f, 8.0f);   // back half only (user 2026-11-19: keep the ridge view open)
			const float R = Rng.FRandRange(3.6f, 5.8f);
			const float S = Rng.FRandRange(0.35f, 0.6f);
			Place(K % 2 ? Pick(GRockMoss01, Rng) : Pick(GRockMoss02, Rng), Config.Posts[2].LocationM + Polar(A, R), Rng.FRandRange(0.0f, 360.0f), S, T, true, 25.0f * S, 0.6f);
		}
	}

	int32 Instances = 0;
	for (const TPair<FName, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : Dressing)
	{
		Instances += Pair.Value ? Pair.Value->GetInstanceCount() : 0;
	}
	UE_LOG(LogFTB, Log, TEXT("[FTB] Dressing: %d meadow patches, %d hill rocks, %d instances in %d components"), Patches, Rocks, Instances, Dressing.Num());
}
