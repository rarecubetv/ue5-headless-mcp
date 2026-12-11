#pragma once

#include "CoreMinimal.h"

class UMaterial;
class UStaticMesh;

namespace UE::UnrealHeadlessMCP
{
	/** Creates (or loads) a persistent PBR + HDR Emissive master material at /Game/Materials/M_HeadlessPBR. */
	UMaterial* GetOrCreateHeadlessPBRMaterial();

	/**
	 * Builds (or loads) a procedural UStaticMesh saved under /Game/Meshes/ for high-end architectural/canyon scenes.
	 * Supported names:
	 *   "Octahedron"       - Sharp 8-face metallic monolith
	 *   "PortalRing"       - 96-segment beveled monumental circular ring
	 *   "GlowRing"         - 96-segment luminous halo arc along the portal rim
	 *   "SteppedPedestal"  - 72-segment 3-tier circular stone dais
	 *   "CanyonTerrain"    - 80x80 procedural canyon basin with towering side walls & open horizon valley
	 *   "BasaltCliff:<N>"  - Seeded jagged stratified volcanic cliff formation
	 *   "Boulder:<N>"      - Seeded faceted volcanic boulder
	 */
	UStaticMesh* GetOrCreateProceduralMesh(const FString& SpecName);
}
