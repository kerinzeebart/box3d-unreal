# Damage numbers readable over the impact explosion — design

**Date:** 2026-07-14
**Scope:** Part A of a two-part combat-feedback request. Part B (a floating
flood-to-sink meter over each ship) is approved in principle but **parked** until
the user gives the word — not in this spec.

## Problem

`APharaonCannonball` now spawns `NS_Explosion` at the structural-impact point
(shipped 2026-07-14). The pre-existing floating combat damage number
(`APharaonDamageNumber`, spawned by `APharaonShipPawn::HandleHullHit` at the same
impact point) is now visually buried by the explosion's smoke/flash. The numbers
worked fine before the explosion existed; the only new occluder is the blast.

## Goal

Restore clear readability of the damage number over the explosion, and add a
small amount of hit "juice", without touching the fixed-step sim or the existing
shake/impulse feel.

## Changes (all in `Box3DDemos`, `APharaonDamageNumber`)

1. **Spawn above the blast.** New tunable `SpawnHeightOffsetCm` (default ~350).
   `SpawnAtImpact` lifts the number by this world-up offset from the impact point
   so it starts above the NS_Explosion smoke core, then rises as before. The
   offset is a `UPROPERTY` so it can be tuned after a visual check.
2. **Bigger + longer.** Increase `TierTextHeightsCm` (≈120/180/280 for tier
   1/2/3) and modestly raise `LifeSeconds`/`RiseCm` so a heavy salvo's numbers
   read at range and linger.
3. **Pop-in punch.** New `PopInSeconds` (default ~0.12). In `Tick`, ease the
   actor scale from ~0.55 → 1.0 over that window (`InterpEaseOut`) for a quick
   "punch" as the number appears. Purely cosmetic (engine wall-clock, no sim
   coupling), consistent with the class's existing rise/fade.
4. **Follow-up only if needed:** if PIE shows the numbers are *still* occluded by
   smoke at the chosen offset, add an "on-top" (depth-test-disabled) text
   material. Not done pre-emptively — the offset alone is expected to suffice
   since these read fine before the explosion.

Tier colour ramp (yellow→orange→red), camera-facing, MaxDamageNumbers cap, and
the post-step spawn from the hull-hit handler are all unchanged.

## Testing

- **New automation test** `Box3D.Pharaon.DamageNumberSpawnsAboveImpact`:
  `SpawnAtImpact` returns a non-null actor whose X/Y match the impact and whose Z
  is lifted by `SpawnHeightOffsetCm` (deterministic; no rendering needed).
- **Regression:** existing hull-hit tests (`ProjectileBreachesHull`,
  `EnemyShipSinksAfterBroadsides`, `StructuralRoundRetirementIsPacingIndependent`,
  …) already call `SpawnDamageNumber`, so they exercise the new spawn path.
- **Visual (the actual goal):** PIE broadside on the enemy galleon — confirm the
  damage number reads clearly above the explosion. Tune `SpawnHeightOffsetCm` /
  sizes if needed.

## Non-goals

No fixed HP stat, no change to shake/impulse juice, no change to the explosion,
and Part B (sink meter) is out of scope here.
