// The sea bed and everything that stands on it: ten places to find, worked out once when the game starts.
// MIT Licensed - rarecube
#pragma once

#include "CoreMinimal.h"

class UTexture2D;

namespace Pelagic
{
	/** Same order as the page's list of names, in game.ts */
	enum class EPlace : int32 { Home, Gardens, Arches, Wreck, Kelp, Steps, Needles, Whalefall, Lanterns, Edge, Count };
	struct FPlace { double X, Y; float Wide, Depth; };
	inline constexpr int32 PlaceCount = int32(EPlace::Count);
	inline constexpr FPlace Places[PlaceCount] = {
		{ 0, 0, 68, -15 }, { 212, 84, 88, -14 }, { 84, -236, 72, -21 }, { -236, -124, 62, -29 }, { -178, 178, 78, -21 },
		{ 56, 322, 64, -19 }, { 340, -166, 76, -29 }, { -402, 56, 66, -40 }, { 276, 388, 72, -43 }, { 500, 80, 64, -34 }
	};
	/** Once round the sea, past all of them */
	inline constexpr int32 Tour[PlaceCount] = { 0, 1, 9, 6, 2, 3, 7, 4, 5, 8 };
	/** Past this there is only deep water, and a current that brings you back */
	inline constexpr double Shelf = 565;

	/** What stands there. Same numbers as PlReef in Shaders/Pelagic.ush. */
	enum class EProp : int32 { Branch, Table, Brain, Tubes, Fan, Rock, Arch, Column, Rib, Hull, Mast, Count };
	inline constexpr int32 PropCount = int32(EProp::Count);
	struct FProp { FTransform Where; float Tint = 0; };

	class FLand
	{
	public:
		/** Makes the lot. The texture is for the shaders. RG: slope, B: height, A: how thick the weed grows. */
		UTexture2D* Build(UObject* Outer);
		/** Height of the bed under a point, in metres */
		double At(const FVector2D& P) const;
		/** Moves a point out of anything solid, and gives back which way it had to go */
		FVector Clear(FVector& P, double Room) const;

		TArray<FProp> Props[PropCount];
		/** Every place hides one: under an arch, between the columns, inside the ribs */
		FVector Pearls[PlaceCount];

	private:
		static constexpr int32 N = 512, Cells = 40;
		static constexpr double Wide = 1228.8, Cell = 32;
		void Stand(EProp Kind, const FVector2D& P, const FVector& Size, const FQuat& Turn, float Tint, double Sink);
		void Reef(const FVector2D& Mid, double Out, int32 Count, float Big);
		void Block(const FVector& P, double Size);

		TArray<float> Level;
		TArray<FVector4f> Solid;
		TArray<int32> Held[Cells * Cells];
		FRandomStream Dice { 1959 };
	};
}
