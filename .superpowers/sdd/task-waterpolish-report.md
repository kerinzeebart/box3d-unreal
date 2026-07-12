# Water Polish Implementation Report

## Result

Implemented wave-surface tracking for pooled debris and cannonballs, adopted the
CartoonWaterShader ocean material and ripple actor in the UMCP showcase, and
replaced the default cannon visual with the Artillery combined cannon mesh.

Baseline: `373e7be` on `feature/ue-plugin`.

## Water-body diagnosis

The handoff's reported duplicate water bodies were not present in the live map.
`PharaonFloatTest` contained only `WaterBodyCustom_2` at world Z 0. PIE logs
confirmed the player ship, enemy ship, skiffs, salvage, and debris all bound to
that same component with Gerstner waves enabled. No water actor was deleted or
moved.

The water component now uses:

`/Game/CartoonWaterShader/Materials/Water/Ocean/MI_Ocean_PBR_Transparent_NonTessellated`

The map was saved after the material change. A live viewport capture confirmed
the bright, crisp cartoon ocean material is active and ships remain at the
waterline.

## Physics changes

- `UBox3DDebrisPoolComponent` accepts a C++-only surface provider and queries it
  per active chunk during each post-step buoyancy update.
- `APharaonShipPawn` wires both debris pools to the same deterministic
  `UBox3DBuoyancyComponent::GetWaterSurfaceZAtLocation` source used by ships.
- Cannonballs receive the same provider when fired. Their sink threshold and
  downward surface-crossing test now follow the local wave height.
- A new deterministic automation test drives six chunks over a time- and
  position-varying analytic surface and verifies that every chunk tracks it.

The provider callbacks retain only weak component pointers and preserve the
existing flat-water values as null-safe fallbacks. HostProject and CI do not
need either showcase asset pack.

## Presentation assets

Default cannon visual:

`/Game/Artillery/StaticMesh/Cannon/SM_MERGED_StaticMeshActor_UAID_18C04D9CA3AE0CCB01_2097149640`

All six enemy gunport components were verified using that mesh with their
existing fitted transforms. The Artillery Niagara shooting system was not
adopted: it compiles with errors in UE 5.8 because its Grid3D/Fluid function
signatures are stale from UE 5.5.

Default water-entry ripple:

`/Game/CartoonWaterShader/Blueprints/CartoonWaterBlueprints/BP_WaterRipple_Ocean`

The class is package-safe loaded in `BeginPlay`, spawned once on a downward
surface crossing, positioned at the analytic surface, and given a three-second
lifetime. A temporary falling-round probe completed a PIE pass and was removed
before the map was saved. MCP viewport capture reads the editor world rather
than transient PIE actors, so that pass does not constitute visual proof of the
ripple itself. Manual firing in the PIE viewport remains the final presentation
check for splash scale and timing.

## Verification

- HostProject editor build: passed.
- Focused `Box3D.Combat.DebrisTracksWaveSurface`: passed.
- Full Box3D automation gate: 90 discovered, 90 completed, 90 success, 0 fail.
- UMCP deploy and editor relaunch with `-ModelContextProtocolStartServer`: passed.
- Live PIE binding/log pass: passed; all floating actors selected
  `WaterBodyCustom_2`, base Z 0, waves enabled.
- Final state: PIE stopped, temporary probe removed, map saved, editor left open.

## Follow-up

The cartoon material has its own visual displacement controls. The gameplay
surface remains the WaterBody Gerstner evaluation, so tune the material's wave
amplitude/speed against that analytic surface if close-range hull or debris
waterlines visibly diverge. Also replace or repair the Artillery Niagara system
before connecting muzzle FX; do not suppress its current compile errors.
