#pragma once

#include "CoreMinimal.h"

class UMaterial;
class UStaticMesh;

namespace UE::UnrealHeadlessMCP
{
	/**
	 * Creates (or loads) a persistent PBR + HDR Emissive + world-space procedural
	 * surface-breakup master material at /Game/Materials/M_HeadlessPBR.
	 */
	UMaterial* GetOrCreateHeadlessPBRMaterial(bool bForceRebuild = false);

	/**
	 * Builds (or loads) a watertight, outward-wound procedural UStaticMesh saved
	 * under /Game/Meshes/ with real per-poly collision and Lumen Distance Fields.
	 * Supported names:
	 *   "Octahedron"       - Faceted brushed-obsidian monolith crystal
	 *   "PortalRing"       - 96-segment 360-deg chamfered monumental ring
	 *   "GlowRing"         - 96-segment 360-deg luminous outer halo tube
	 *   "PedestalGlowRing" - 96-segment horizontal cyan rim ring around the dais
	 *   "SteppedPedestal"  - 96-segment 3-tier stone dais + ring cradle buttresses
	 *   "CanyonTerrain"    - 112x112 smooth procedural volcanic canyon basin
	 *   "BasaltCliff:<N>"  - Seeded watertight stratified volcanic cliff formation
	 *   "Boulder:<N>"      - Seeded watertight sculpted volcanic boulder
	 */
	UStaticMesh* GetOrCreateProceduralMesh(const FString& SpecName, bool bForceRebuild = false);
}
