// Every shape in the demo, made when it starts. Nothing is loaded.
// MIT Licensed - rarecube
#pragma once

#include "CoreMinimal.h"

class UStaticMesh;
class UTexture2D;
class UMaterialInterface;

namespace Pelagic
{
	/** Points in metres, turned into centimetres when the mesh is made */
	struct FShape
	{
		TArray<FVector3f> Points, Normals;
		TArray<FVector2f> UVs;
		TArray<FIntVector> Faces;

		/** A sheet of points, Across by Along, joined up. Wrap closes it across. */
		void Sheet(int32 Across, int32 Along, bool bWrap, TFunctionRef<void(int32, int32, FVector3f&, FVector2f&)> At);
		/** Face every triangle the way its normals point, after working the normals out from the faces if they were left empty */
		void Finish(bool bInsideOut = false);
		/** Its points go into UV1 and UV2 as well, so a shader can bend it. Reach: how far (metres) the shader may carry it. */
		UStaticMesh* Make(UObject* Outer, UMaterialInterface* Material, float Reach = 0) const;
	};

	/** Nose towards X, 2.9 m long. Detail 1 is the near one, 0 the one for the distance. */
	FShape Dolphin(int32 Detail);
	/** Rings of points that open out with distance, for a sea that reaches the horizon */
	FShape Disc(int32 Around, int32 Out, float Inner, float Outer);
	FShape Ball(int32 Around, int32 Up);
	FShape Torus(int32 Around, int32 Tube, float Thick);
	FShape Quad();
	/** A flat strip, for weed */
	FShape Strip(int32 Up);
	FShape Fish();

	/** 256 square and seamless. RG: ripple slope, B: caustic light, A: soft noise. */
	UTexture2D* Ripples(UObject* Outer, TArray<uint8>& Soft);
}
