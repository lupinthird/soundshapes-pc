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

Polygon vertices and normals now use dynamically sized storage, as in the
ELF. The host currently limits polygons to 256 vertices because upstream
contact IDs and GJK caches encode vertex indices in bytes; this bound has not
been verified against the ELF.
The host allocators are aligned for 64-bit objects, and world teardown
destroys live bodies so dynamically allocated polygon storage is released.
Fixture contact-list updates advance through the list; sensor changes wake the
owning body and combine both fixtures' sensor flags, as in `0x1572e8`.
Fixtures carry player-specific friction, the player flag, one-shot restitution
suppression, and signed 32-bit collision groups. Contact initialization mixes
these fields and consumes suppression flags as in `0x15b4c8`.
The joint exposes its live connected-body collision flag for the native setter
at `0x34c44`.

Other PS3-specific behavior and the full host world lifecycle remain
unverified. Do not treat this library as a complete PS3 physics port yet.
