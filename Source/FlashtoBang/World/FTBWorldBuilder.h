// Flash to Bang - builds the valley from code (P35/P40 pattern): terrain, road, river, bridge, the three posts,
// farms, town, hedgerows and trees, all skinned with the CC0 surface instances. Deterministic per seed.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/FTBTypes.h"
#include "World/FTBArt.h"
#include "World/FTBMeshLib.h"
#include "FTBWorldBuilder.generated.h"

class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UFTBRoundConfig;
struct FFTBRoadPath;

/** One mesh bucket per project material (fixed array: references stay valid while other buckets grow). */
struct FFTBMeshSet
{
	FFTBMeshData Data[static_cast<int32>(EFTBMat::Count)];
	FFTBMeshData& operator[](EFTBMat Mat) { return Data[static_cast<int32>(Mat)]; }
	int32 NumUsed() const { int32 N = 0; for (const FFTBMeshData& D : Data) { N += D.IsEmpty() ? 0 : 1; } return N; }
};

UCLASS()
class FLASHTOBANG_API AFTBWorldBuilder : public AActor
{
	GENERATED_BODY()

public:
	AFTBWorldBuilder();

	void Build(const UFTBRoundConfig& Config, const FFTBRoadPath& Road, int32 Seed);

	/** Writes the generated meshes to asset-library/Models/Generated as glTF (original work). */
	static void ExportModels(const FString& Directory, const UFTBRoundConfig& Config);

	// Structure builders (local origin = ground point of the structure).
	static void BuildChurch(FFTBMeshSet& Set, const FVector& Ground);
	/** Terrain (optional) seats the loose bales and the cart on the ground at their own spots. */
	static void BuildHaystack(FFTBMeshSet& Set, const FVector& Ground, FRandomStream& Rng, const FFTBTerrainParams* Terrain = nullptr);
	static void BuildRidgePost(FFTBMeshSet& Set, const FVector& Ground, FRandomStream& Rng);
	static void BuildHouse(FFTBMeshSet& Set, const FVector& Ground, float Yaw, const FVector& SizeM, EFTBMat Wall, EFTBMat Roof);
	static void BuildBridge(FFTBMeshSet& Set, const FVector& A, const FVector& B, float DeckZ, float WaterZ, float BedZ);
	static void AddTree(FFTBMeshSet& Set, const FVector& Ground, float HeightM, bool bConifer, bool bTrunk, FRandomStream& Rng);
	static void AddBush(FFTBMeshSet& Set, const FVector& Ground, float SizeM, FRandomStream& Rng);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") float FineCellM = 8.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") float CoarseCellM = 32.0f;
	/** Belfry storm lantern (G3 pass 5), a warm practical inside RULES Â§4 70-260 cd. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") float BelfryLanternCd = 180.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") FVector2D TerrainMinM = FVector2D(-2600.0f, -700.0f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") FVector2D TerrainMaxM = FVector2D(2600.0f, 3300.0f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") FVector2D FineMinM = FVector2D(-420.0f, -320.0f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") FVector2D FineMaxM = FVector2D(560.0f, 780.0f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") float RoadHalfWidthM = 3.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") int32 FarmCount = 8;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") int32 TownHouses = 16;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") int32 HedgeLines = 26;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") int32 Groves = 16;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") int32 BackdropTrees = 520;
	/** Keep tall things (trees, farms) this far off the road on the posts' side, so the column stays visible. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") float SightlineBandTallM = 420.0f;
	/** Same for hedgerow bushes (2-5 m tall). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") float SightlineBandLowM = 180.0f;
	/** Width of the muddy margin on each river bank (metres). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning") float BankWidthM = 7.0f;

	/** Row 3 dressing (2026-11-21): meadow patches per square metre near the posts (0-1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") float MeadowNearDensity = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") float MeadowFarDensity = 0.8f;
	/** Grid step of the meadow patches (metres; one 2.3 m patch per cell at full density). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") float MeadowCellM = 2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") int32 HillRockClusters = 70;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") int32 HillBushes = 140;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") int32 ValleyRocks = 260;
	/** Bush thickets across the valley floor (read through the binoculars around the column). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") int32 ValleyThickets = 420;
	/** G3 (2026-11-21): dressing groups (thickets, outcrops, flower beds, deadwood, hedge runs) in each raised post's forward view. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") int32 NearViewGroups = 170;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") float FarFoliageM = 1300.0f;
	/** G3: card copses and hedge runs in each raised post's forward view. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") int32 NearViewCopses = 90;   // pass 6: 48 left the wide views sparse (G3)
	/** Pass 7 (user 2026-11-21: "the trees and grass looks very bad"): trees within this distance of any post are scanned 3D
	 *  Nanite trees (Poly Haven CC0); further out they stay baked cards. ~1.2 km covers the binocular range to the road. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") float Tree3DRangeM = 100000.0f;   // 2026-11-21 (user: "trees on mountain looks fake"): every tree is 3D now; the hills read full again through FarCopseFromM copses
	/** Past this distance from every post a 3D tree spot grows a copse of 2-4 more (a lone scanned tree is thinner than the old card). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tuning|Dressing") float FarCopseFromM = 2000.0f;

private:
	void BuildTerrain(const FFTBTerrainParams& T);
	/** A tree at ground point G: a scanned 3D Nanite tree within Tree3DRangeM of a post, else a baked card in Set. */
	void Tree(FFTBMeshSet& Set, const FVector& G, float HeightM, bool bConifer, bool bTrunk, FRandomStream& Rng);
	const FFTBTerrainParams* TerrainForTrees = nullptr;
	int32 Trees3D = 0;
	int32 TreeCards = 0;
	/** Scanned CC0 meshes (Poly Haven, /Game/FlashtoBang/Models) as Nanite instances: meadow, rocks, bushes, wood, post props. */
	void BuildDressing(const UFTBRoundConfig& Config, const FFTBRoadPath& Road, const FFTBTerrainParams& T, FRandomStream& Rng);
	/** One instance of a model, seated on the terrain at PM (metres), tilted toward the slope by SlopeAlign (0-1). */
	void Place(const TCHAR* Model, const FVector2D& PM, float Yaw, float Scale, const FFTBTerrainParams& T, bool bShadow = true, float SinkCm = 0.0f, float SlopeAlign = 0.6f, float ZOffsetCm = 0.0f);
	UInstancedStaticMeshComponent* DressComp(const TCHAR* Model, bool bShadow);
	/** True when a tall thing at PM would stand in a post's forward view within MaxM metres. */
	bool InPostView(const FVector2D& PM, float MaxM, float LateralSlack = 1.2f) const;
	/** G3 fix (2026-11-21): true when a thing TopM tall at PM stays under every post's line of sight to the ground
	 *  behind it (eye to ground 25-1500 m further along the same bearing), so it can dress a forward view safely. Only ground within 40 m of the road counts. */
	bool UnderPostSightlines(const FVector2D& PM, float TopM, const FFTBTerrainParams& T, const FFTBRoadPath& Road) const;
	/** Footprint of every built house or barn (centre and half size in metres, yaw), for base dressing and fences. */
	struct FHouseSpot { FVector2D CentreM; FVector2D HalfM; float Yaw = 0.0f; };
	TArray<FHouseSpot> HouseSpots;
	/** G3 pass 3: polygonal fields across the posts' view (corners in metres, counter-clockwise from the near left;
	 *  fill 0 grass, 1 flowers, 2 rough, 3 ploughed, 4 stubble). */
	struct FFieldSpot { FVector2D Corners[4]; int32 Fill = 0; };
	static FVector2D FieldPoint(const FFieldSpot& F, float U, float W);
	TArray<FFieldSpot> FieldSpots;
	void BuildFields(const FFTBRoadPath& Road, const FFTBTerrainParams& T, FFTBMeshSet& Env, FFTBMeshSet& Foliage, FRandomStream& Rng);
	TArray<FFTBPostRow> PostRows;
	void BuildRoad(const FFTBRoadPath& Road, const FFTBTerrainParams& T, FFTBMeshSet& Set) const;
	void BuildRiver(const FFTBTerrainParams& T, FFTBMeshSet& Set) const;
	void BuildRiverBanks(const FFTBTerrainParams& T, const FFTBRoadPath& Road, FFTBMeshSet& Set, FFTBMeshSet& Foliage, FRandomStream& Rng) const;
	bool IsClear(const FVector2D& PM, float Margin, const FFTBRoadPath& Road, const FFTBTerrainParams& T) const;
	/** True when something tall at PM would hide the road from the posts (between the hill and the road, within BandM). */
	bool BlocksSightline(const FVector2D& PM, float BandM, const FFTBRoadPath& Road) const;
	FVector2D PostCentreM = FVector2D(0.0f, 70.0f);

	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> TerrainMesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> EnvMesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> FoliageMesh;
	/** Trees past FarFoliageM from the posts: no shadow (their long card shadows streaked the far hills once the haze thinned, G3 2026-11-21). */
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> FarFoliageMesh;
	TArray<FVector2D> Occupied;
	UPROPERTY(VisibleAnywhere) TMap<FName, TObjectPtr<UInstancedStaticMeshComponent>> Dressing;
};
