# Floating flood-to-sink meter over each ship (Part B) — design

**Date:** 2026-07-14
**Status:** approved (user picked "sink-progress meter on the ship" in brainstorm,
then "start part B"). Follows Part A (damage numbers over the blast).

## Goal

Surface *how close a ship is to sinking* as live game feedback: a small bar that
hovers over the hull and fills as she takes on water, so landing hits on the enemy
galleon reads as "watch her fill up and go down". Answers the user's "how much can
a ship take" question by *showing* it rather than stating a number — sinking stays
emergent (she founders at 50 % of hull-interior-volume flooded).

## Components

1. **`UPharaonSinkMeterWidget : UUserWidget`** — programmatic UMG (no asset), same
   pattern as `UPharaonCombatHUDWidget`: a label + a `UProgressBar`. `SetFill(0..1)`
   sets the bar percent, ambers→reds the fill, and sets the label via the pure
   static `FormatSinkLabel` (empty < 2 %, "SINKING nn%" below the waterline,
   "FOUNDERING" at/over it). Carries no gameplay reference.
2. **`UPharaonSinkMeterComponent : UWidgetComponent`** — screen-space (always
   camera-facing, pixel-crisp, no billboarding). Each tick it reads the owning
   `APharaonShipPawn`'s `Flooding` getters, computes fill via the reused
   `UPharaonCombatHUDWidget::ComputeFloodFill` (single source for the 0.5-capacity
   sink threshold), hides itself while `fill <= HideBelowFill` (~dry), and pushes
   `SetFill` otherwise. Cosmetic; drives nothing, touches no sim.
3. **`APharaonShipPawn`** — creates `SinkMeter` in its constructor, attaches it to
   the `Body` root, floats it `SinkMeterHeightCm` (default 900) above the origin.
   Lives on the base pawn, so it works for every ship; in play it naturally pops up
   over the enemy you are sinking (the player's own is also covered by the corner
   HUD, which is fine).

## Reuse / boundaries

- Flood-to-sink math is **not** duplicated — reuses `ComputeFloodFill`.
- No new module dependency (UMG/`UWidgetComponent` already in `Box3DDemos`).
- No change to flooding, sinking, or any sim behaviour; the meter only reads.

## Testing

- **`Box3D.Pharaon.SinkMeterLabelsFloodProgress`**: `FormatSinkLabel` across dry /
  partial / founder, and `ComputeFloodFill` at half-capacity → full, quarter → half,
  unknown capacity → 0. Deterministic, no viewport.
- **Regression:** the ship test suites still pass (an extra cosmetic component on the
  base pawn must not perturb physics/flooding).
- **Visual (real goal):** PIE — hit the enemy galleon, watch the meter appear over
  her and fill toward FOUNDERING as she floods. Screen-space widgets only render
  under a game viewport (PIE), not Simulate.

## Non-goals

No fixed HP stat; no change to shake/impulse/explosion/damage-number work.
