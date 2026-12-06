# Box2D 2.1.0

This source snapshot reports `b2_version = {2, 1, 0}` and retains Erin Catto's
permissive license notice in its source files. Verified PS3 changes include
the 200-unit translation limit, 0.0005 restitution threshold, and the
100-ms sleep delay with 0.00001 linear and 0.0000349066 angular sleep
tolerances (`0x157bd8`, `0x15b4c8`). The contact position solver (`0x15c350`)
clamps *after* applying the Baumgarte factor, at 20 units; the unrelated joint
correction constant is also 20 units, verified in the distance-joint position
solver (`0x15d5b0`).
The native joint definition also carries a high-accuracy flag: any such joint
in a normal island selects 60 velocity and 81 position iterations instead of
the requested counts (`0x15e3d8`, `0x157bd8`).

Polygon vertices and normals use dynamically sized storage with no vertex
limit, as in the ELF: polygon `Set` (`0x154038`) has no count, edge-length or
convexity checks, and its byte-sized contact features (`0x1508a8`) and GJK
cache indices (`0x1518a8`) simply wrap, as the vendored `uint8` fields do.
`ComputeCentroid` (`0x153f20`) and `ComputeMass` (`0x154a40`) are ported
exactly: zero reference point, `D/6` and `1/12` folding, fused accumulation and
no area assert. A centroid area at or below `FLT_EPSILON` scales by 2^22.

The ELF was built by `GCC 4.1.1 (SDK420)` with fast-math and contains no
Box2D assertions, so the Makefile builds this library with `-DNDEBUG`. Its
Box2D code has about 1,200 fused multiply-adds in source order (for example
`b2Mul(xf, v)` is `fma(R.col2.x, v.y, fma(R.col1.x, v.x, p.x))`), reproduced
with `-mfma -ffp-contract=fast` (`BOX2D_FPFLAGS`). All 21 `b2Vec2::Normalize`
sites scale by `frsqrte` plus three fused Newton steps rather than
`1/length`; `b2PpuRsqrt` reproduces RPCS3's Cell estimate table and DFMA
rounding. That result differs from a correctly rounded reciprocal square root
by one ulp in about 13% of inputs. Other fast-math reassociations are
not ported globally; audit each function before claiming bit parity.
The host allocators are aligned for 64-bit objects, and world teardown
destroys live bodies so dynamically allocated polygon storage is released.
Fixture contact-list updates advance through the list; sensor changes wake the
owning body and combine both fixtures' sensor flags, as in `0x1572e8`.
Fixtures carry player-specific friction, the player flag, one-shot restitution
suppression, and signed 32-bit collision groups. Contact initialization mixes
these fields and consumes suppression flags as in `0x15b4c8`.
The joint exposes its live connected-body collision flag for the native setter
at `0x34c44`.

The ELF joint factory (`0x15e450`) adds a PS3 single-body PIN joint (type 9,
`b2PinJoint`, ported from `0x15ff64`-`0x1606f0`) alongside the relative joint
(type 10). Revolute velocity constraints preserve the ELF's PPU fused/subtracted
ordering in the shared matrix solves; the unknown/base joint reports position
success, and polygon-circle collision preserves the ELF transform, dot, and
vertex-normalization order. See `pc/docs/ps3-parity.md` ("Library audit") for
per-function results. Remaining library gaps are ELF bookkeeping with no
solver effect (shape ID registry, live-fixture counter, controller lists).
