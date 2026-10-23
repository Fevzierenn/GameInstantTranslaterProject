# ADR 0001 — Windows-First Validation with External chiaki-ng

Status: accepted by user approval of Task 1; implementation scope is Task 2 only.
Architecture owner: Astra (`gpt-6-astra`). Date: 2026-10-24.

## Context / Problem

We need to validate game-image acquisition while the user continues normal TV/controller gameplay. Owning Remote Play registration, transport and rendering before proving that workflow would add substantial cost. The local Windows environment already has chiaki-ng 1.9.9.0 and a standalone native toolchain.

## Decision

Keep chiaki-ng external and unmodified for the initial feasibility experiment. Propose Windows Graphics Capture behind a replaceable adapter, subject to a later capture-toolchain check. Bootstrap a portable C++20 mock/core with existing GCC/CMake/Ninja. Separate platform/UI/provider concerns. Do not implement capture in Task 2.

## Alternatives Considered

- Public fork with an adapter at the existing decoded-frame consumer: better access to pixels/timing, but native lifetime, renderer and upstream maintenance work.
- Direct libchiaki client: maximum control with the largest registration/network/decoder/input burden.
- C# orchestration/UI or Python prototype: viable future components, but C# requires an absent SDK and neither removes capture/native integration work.

## Pros and Cons

The selected route minimizes initial source changes and keeps authentication in the existing client. Window capture introduces composition/readback overhead, scaling/window-state sensitivity and Windows coupling at the adapter. Its FPS is a rendered-output observation, not decoded-frame throughput.

## Consequences

M0 must establish TV/controller continuity and export a valid PNG. Task 2 can validate contracts with mocks while M0 remains open. If evidence requires a fork, use a pinned external checkout with minimal patches, preserved notices and pinned dependency inputs; defer submodules and IPC selection until justified. Do not cross MinGW/MSVC boundaries with C++ objects.

## Risks

Primary/secondary account behavior, remote-input isolation and earlier official-client connectivity failures remain unresolved. HDR, network loss and DRM-restricted applications need explicit testing; no bypass is proposed. Mobile reuse applies to portable logic, not the Windows capture mechanism.

## Validation

See [Task 1 evidence](../task-1-evidence.md) for pinned upstream paths and [hardware plan](../chiaki-feasibility-test-plan.md) for unexecuted gates. Task 2 validates only the independent mock/core build and contracts.

