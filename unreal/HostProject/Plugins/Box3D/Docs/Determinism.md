# Determinism policy

Box3D supports native recording/replay, but Box3D-UMCP only claims deterministic replay when the whole UE-side simulation path is controlled.

- The native library uses `BOX3D_DOUBLE_PRECISION=ON`; the runtime steps a fixed timestep and records fixed-step state, not render interpolation.
- Call order for body, shape, joint, and future remote commands must be stable. Future remote commands need sequence numbers and a deterministic pre-step drain.
- World-creation settings (worker count, substeps, gravity policy) must remain fixed for the recording.
- Use precise FP semantics: `FPSemanticsMode.Precise` / `/fp:precise` on MSVC, and `-ffp-model=precise -ffp-contract=off` on Clang where supported by the UE toolchain.
- Serialize `.b3rec` playback against live worlds because current upstream replay changes process-global length-scale state.

Cross-platform replay determinism is not yet a release claim. It requires platform CI, same-platform replay/hash evidence, and a versioned asset-cooking policy.
