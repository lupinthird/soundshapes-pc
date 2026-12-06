/*
* Copyright (c) 2006-2009 Erin Catto http://www.gphysics.com
*
* This software is provided 'as-is', without any express or implied
* warranty.  In no event will the authors be held liable for any damages
* arising from the use of this software.
* Permission is granted to anyone to use this software for any purpose,
* including commercial applications, and to alter it and redistribute it
* freely, subject to the following restrictions:
* 1. The origin of this software must not be misrepresented; you must not
* claim that you wrote the original software. If you use this software
* in a product, an acknowledgment in the product documentation would be
* appreciated but is not required.
* 2. Altered source versions must be plainly marked as such, and must not be
* misrepresented as being the original software.
* 3. This notice may not be removed or altered from any source distribution.
*/

#include <Box2D/Dynamics/Contacts/b2ContactSolver.h>
#include <Box2D/Dynamics/Contacts/b2Contact.h>
#include <Box2D/Dynamics/b2Body.h>
#include <Box2D/Dynamics/b2Fixture.h>
#include <Box2D/Dynamics/b2World.h>
#include <Box2D/Common/b2StackAllocator.h>

#define B2_DEBUG_SOLVER 0

b2ContactSolver::b2ContactSolver(const b2TimeStep& step, b2Contact** contacts, int32 contactCount, b2StackAllocator* allocator)
{
	m_step = step;
	m_allocator = allocator;

	m_constraintCount = contactCount;
	m_constraints = (b2ContactConstraint*)m_allocator->Allocate(m_constraintCount * sizeof(b2ContactConstraint));

	for (int32 i = 0; i < m_constraintCount; ++i)
	{
		b2Contact* contact = contacts[i];

		b2Fixture* fixtureA = contact->m_fixtureA;
		b2Fixture* fixtureB = contact->m_fixtureB;
		b2Shape* shapeA = fixtureA->GetShape();
		b2Shape* shapeB = fixtureB->GetShape();
		float32 radiusA = shapeA->m_radius;
		float32 radiusB = shapeB->m_radius;
		b2Body* bodyA = fixtureA->GetBody();
		b2Body* bodyB = fixtureB->GetBody();
		b2Manifold* manifold = contact->GetManifold();

		float32 frictionA = fixtureA->GetFriction();
		float32 frictionB = fixtureB->GetFriction();
		if (fixtureB->IsPlayer())
			frictionA = fixtureA->GetFrictionForPlayer();
		else if (fixtureA->IsPlayer())
			frictionB = fixtureB->GetFrictionForPlayer();
		float32 friction = b2MixFriction(frictionA, frictionB);
		// PS3 (ELF 0x15b4c8): b2MixRestitution compiles to fsel(rB - rA, rB, rA).
		float32 restitution = 0.0f;
		if (!fixtureA->IsRestitutionDisabled() && !fixtureB->IsRestitutionDisabled())
		{
			float32 restitutionA = fixtureA->GetRestitution();
			float32 restitutionB = fixtureB->GetRestitution();
			restitution = static_cast<double>(restitutionB) - restitutionA >= 0.0 ? restitutionB : restitutionA;
		}
		fixtureA->SetRestitutionDisabled(false);
		fixtureB->SetRestitutionDisabled(false);

		b2Vec2 vA = bodyA->m_linearVelocity;
		b2Vec2 vB = bodyB->m_linearVelocity;
		float32 wA = bodyA->m_angularVelocity;
		float32 wB = bodyB->m_angularVelocity;

		b2Assert(manifold->m_pointCount > 0);

		b2WorldManifold worldManifold;
		worldManifold.Initialize(manifold, bodyA->m_xf, radiusA, bodyB->m_xf, radiusB);

		b2ContactConstraint* cc = m_constraints + i;
		cc->bodyA = bodyA;
		cc->bodyB = bodyB;
		cc->manifold = manifold;
		cc->normal = worldManifold.m_normal;
		cc->pointCount = manifold->m_pointCount;
		cc->friction = friction;
		cc->restitution = restitution;

		cc->localPlaneNormal = manifold->m_localPlaneNormal;
		cc->localPoint = manifold->m_localPoint;
		cc->radius = radiusA + radiusB;
		cc->type = manifold->m_type;

		// Loop invariants hoisted by the PS3 build.
		const b2Vec2 dv0(vB.x - vA.x, vB.y - vA.y);
		const float32 invMassAB = bodyA->m_invMass + bodyB->m_invMass;
		const float32 kEqualized0 = std::fmaf(bodyA->m_mass, bodyA->m_invMass, b2PpuRound(bodyB->m_mass * bodyB->m_invMass));
		const float32 equalizedIA = b2PpuRound(bodyA->m_mass * bodyA->m_invI);
		const float32 equalizedIB = b2PpuRound(bodyB->m_mass * bodyB->m_invI);

		for (int32 j = 0; j < cc->pointCount; ++j)
		{
			b2ManifoldPoint* cp = manifold->m_points + j;
			b2ContactConstraintPoint* ccp = cc->points + j;

			ccp->normalImpulse = cp->m_normalImpulse;
			ccp->tangentImpulse = cp->m_tangentImpulse;

			ccp->localPoint = cp->m_localPoint;

			ccp->rA = worldManifold.m_points[j] - bodyA->m_sweep.c;
			ccp->rB = worldManifold.m_points[j] - bodyB->m_sweep.c;

			const b2Vec2 normal = cc->normal;
			float32 rnA = b2PpuFms(ccp->rA.x, normal.y, b2PpuRound(ccp->rA.y * normal.x));
			float32 rnB = b2PpuFms(ccp->rB.x, normal.y, b2PpuRound(ccp->rB.y * normal.x));
			rnA = b2PpuRound(rnA * rnA);
			rnB = b2PpuRound(rnB * rnB);

			float32 kNormal = std::fmaf(bodyB->m_invI, rnB, std::fmaf(bodyA->m_invI, rnA, invMassAB));

			b2Assert(kNormal > B2_FLT_EPSILON);
			ccp->normalMass = 1.0f / kNormal;

			// PS3 accumulates kEqualized as one chain, not kEq + (a + b).
			float32 kEqualized = std::fmaf(equalizedIB, rnB, std::fmaf(equalizedIA, rnA, kEqualized0));

			b2Assert(kEqualized > B2_FLT_EPSILON);
			ccp->equalizedMass = 1.0f / kEqualized;

			// b2Cross(r, tangent) with tangent = (normal.y, -normal.x).
			float32 rtA = b2PpuFnms(ccp->rA.y, normal.y, -b2PpuRound(normal.x * ccp->rA.x));
			float32 rtB = b2PpuFnms(ccp->rB.y, normal.y, -b2PpuRound(normal.x * ccp->rB.x));
			rtA = b2PpuRound(rtA * rtA);
			rtB = b2PpuRound(rtB * rtB);

			float32 kTangent = std::fmaf(rtB, bodyB->m_invI, std::fmaf(rtA, bodyA->m_invI, invMassAB));

			b2Assert(kTangent > B2_FLT_EPSILON);
			ccp->tangentMass = 1.0f /  kTangent;

			// Setup a velocity bias for restitution. The PS3 build reassociates
			// the relative velocity around the precomputed vB - vA.
			ccp->velocityBias = 0.0f;
			float32 dvx = (-b2PpuRound(ccp->rB.y * wB) + dv0.x) - -b2PpuRound(ccp->rA.y * wA);
			float32 dvy = b2PpuFnms(ccp->rA.x, wA, std::fmaf(ccp->rB.x, wB, dv0.y));
			float32 vRel = std::fmaf(normal.x, dvx, b2PpuRound(normal.y * dvy));
			if (!(vRel >= -b2_velocityThreshold))
			{
				ccp->velocityBias = -b2PpuRound(cc->restitution * vRel);
			}
		}

		// If we have two points, then prepare the block solver.
		if (cc->pointCount == 2)
		{
			b2ContactConstraintPoint* ccp1 = cc->points + 0;
			b2ContactConstraintPoint* ccp2 = cc->points + 1;
			
			float32 invMassA = bodyA->m_invMass;
			float32 invIA = bodyA->m_invI;
			float32 invMassB = bodyB->m_invMass;
			float32 invIB = bodyB->m_invI;

			const b2Vec2 normal = cc->normal;
			float32 rn1A = b2PpuFms(ccp1->rA.x, normal.y, b2PpuRound(ccp1->rA.y * normal.x));
			float32 rn1B = b2PpuFms(ccp1->rB.x, normal.y, b2PpuRound(ccp1->rB.y * normal.x));
			float32 rn2A = b2PpuFms(ccp2->rA.x, normal.y, b2PpuRound(ccp2->rA.y * normal.x));
			float32 rn2B = b2PpuFms(ccp2->rB.x, normal.y, b2PpuRound(ccp2->rB.y * normal.x));

			const float32 invMassAB = invMassA + invMassB;
			const float32 iArn1A = b2PpuRound(invIA * rn1A), iArn2A = b2PpuRound(invIA * rn2A);
			const float32 iBrn1B = b2PpuRound(invIB * rn1B), iBrn2B = b2PpuRound(invIB * rn2B);
			float32 k11 = std::fmaf(iBrn1B, rn1B, std::fmaf(iArn1A, rn1A, invMassAB));
			float32 k22 = std::fmaf(iBrn2B, rn2B, std::fmaf(iArn2A, rn2A, invMassAB));
			float32 k12 = std::fmaf(iBrn1B, rn2B, std::fmaf(iArn1A, rn2A, invMassAB));

			// Ensure a reasonable condition number (NaN-inclusive on the PS3).
			const float32 k_maxConditionNumber = 100.0f;
			float32 det = b2PpuFms(k11, k22, b2PpuRound(k12 * k12));
			if (!(b2PpuRound(k11 * k11) >= b2PpuRound(k_maxConditionNumber * det)))
			{
				// K is safe to invert.
				cc->K.col1.Set(k11, k12);
				cc->K.col2.Set(k12, k22);
				cc->normalMass = cc->K.GetInverse();
			}
			else
			{
				// The constraints are redundant, just use one.
				// TODO_ERIN use deepest?
				cc->pointCount = 1;
			}
		}
	}
}

b2ContactSolver::~b2ContactSolver()
{
	m_allocator->Free(m_constraints);
}

// Warm start and velocity iterations follow the PS3 ELF (0x15bad0 and
// 0x15bc48) operation for operation: GCC 4.1 contraction choices, hoisted
// normal*mass products, unfused negated products and fsel clamps.
void b2ContactSolver::InitVelocityConstraints(const b2TimeStep& step)
{
	// Warm start.
	for (int32 i = 0; i < m_constraintCount; ++i)
	{
		b2ContactConstraint* c = m_constraints + i;

		b2Body* bodyA = c->bodyA;
		b2Body* bodyB = c->bodyB;
		float32 invMassA = bodyA->m_invMass;
		float32 invIA = bodyA->m_invI;
		float32 invMassB = bodyB->m_invMass;
		float32 invIB = bodyB->m_invI;
		b2Vec2 normal = c->normal;

		if (step.warmStarting)
		{
			for (int32 j = 0; j < c->pointCount; ++j)
			{
				b2ContactConstraintPoint* ccp = c->points + j;
				ccp->normalImpulse *= step.dtRatio;
				ccp->tangentImpulse *= step.dtRatio;
				// P = normalImpulse * normal + tangentImpulse * (normal.y, -normal.x)
				float32 Px = std::fmaf(ccp->tangentImpulse, normal.y, b2PpuRound(ccp->normalImpulse * normal.x));
				float32 Py = std::fmaf(ccp->normalImpulse, normal.y, -b2PpuRound(ccp->tangentImpulse * normal.x));
				bodyA->m_linearVelocity.x = b2PpuFnms(Px, invMassA, bodyA->m_linearVelocity.x);
				bodyA->m_linearVelocity.y = b2PpuFnms(Py, invMassA, bodyA->m_linearVelocity.y);
				float32 crossA = b2PpuFms(ccp->rA.x, Py, b2PpuRound(ccp->rA.y * Px));
				bodyA->m_angularVelocity = b2PpuFnms(invIA, crossA, bodyA->m_angularVelocity);
				bodyB->m_linearVelocity.x = std::fmaf(Px, invMassB, bodyB->m_linearVelocity.x);
				bodyB->m_linearVelocity.y = std::fmaf(Py, invMassB, bodyB->m_linearVelocity.y);
				float32 crossB = b2PpuFms(ccp->rB.x, Py, b2PpuRound(ccp->rB.y * Px));
				bodyB->m_angularVelocity = std::fmaf(invIB, crossB, bodyB->m_angularVelocity);
			}
		}
		else
		{
			for (int32 j = 0; j < c->pointCount; ++j)
			{
				b2ContactConstraintPoint* ccp = c->points + j;
				ccp->normalImpulse = 0.0f;
				ccp->tangentImpulse = 0.0f;
			}
		}
	}
}

namespace
{
	// vB + b2Cross(wB, rB) - vA - b2Cross(wA, rA) as compiled for the PPU.
	inline b2Vec2 b2PpuRelativeVelocity(const b2Vec2& vA, float32 wA, const b2Vec2& rA,
		const b2Vec2& vB, float32 wB, const b2Vec2& rB)
	{
		float32 x = ((-b2PpuRound(wB * rB.y) + vB.x) - vA.x) - -b2PpuRound(wA * rA.y);
		float32 y = b2PpuFnms(wA, rA.x, std::fmaf(wB, rB.x, vB.y) - vA.y);
		return b2Vec2(x, y);
	}

	// b2Cross(r, P) with the fmsubs form used where P is a positive product.
	inline float32 b2PpuCrossFms(const b2Vec2& r, float32 Px, float32 Py)
	{
		return b2PpuFms(r.x, Py, b2PpuRound(r.y * Px));
	}

	// b2Cross(r, -(s * n)) with both products rounded, as compiled when the
	// block solver negates the accumulated impulse.
	inline float32 b2PpuCrossNeg(const b2Vec2& r, float32 snx, float32 sny)
	{
		return -b2PpuRound(sny * r.x) - -b2PpuRound(snx * r.y);
	}
}

void b2ContactSolver::SolveVelocityConstraints()
{
	for (int32 i = 0; i < m_constraintCount; ++i)
	{
		b2ContactConstraint* c = m_constraints + i;
		b2Body* bodyA = c->bodyA;
		b2Body* bodyB = c->bodyB;
		float32 wA = bodyA->m_angularVelocity;
		float32 wB = bodyB->m_angularVelocity;
		b2Vec2 vA = bodyA->m_linearVelocity;
		b2Vec2 vB = bodyB->m_linearVelocity;
		float32 invMassA = bodyA->m_invMass;
		float32 invIA = bodyA->m_invI;
		float32 invMassB = bodyB->m_invMass;
		float32 invIB = bodyB->m_invI;
		b2Vec2 normal = c->normal;
		float32 friction = c->friction;

		b2Assert(c->pointCount == 1 || c->pointCount == 2);

		// Solve tangent constraints. The tangent is (normal.y, -normal.x);
		// the ELF hoists normal * invMass out of the loop.
		const float32 mAny = b2PpuRound(normal.y * invMassA);
		const float32 mBny = b2PpuRound(normal.y * invMassB);
		const float32 mAnx = b2PpuRound(normal.x * invMassA);
		const float32 mBnx = b2PpuRound(normal.x * invMassB);
		for (int32 j = 0; j < c->pointCount; ++j)
		{
			b2ContactConstraintPoint* ccp = c->points + j;

			b2Vec2 dv = b2PpuRelativeVelocity(vA, wA, ccp->rA, vB, wB, ccp->rB);

			float32 vt = std::fmaf(dv.x, normal.y, -b2PpuRound(dv.y * normal.x));
			float32 lambda = -b2PpuRound(ccp->tangentMass * vt);

			float32 maxFriction = b2PpuRound(ccp->normalImpulse * friction);
			float32 newImpulse = b2PpuClamp(ccp->tangentImpulse + lambda, -maxFriction, maxFriction);
			lambda = newImpulse - ccp->tangentImpulse;

			float32 Px = b2PpuRound(lambda * normal.y);
			float32 Pn = b2PpuRound(lambda * normal.x);
			vA.x = b2PpuFnms(lambda, mAny, vA.x);
			vB.x = std::fmaf(lambda, mBny, vB.x);
			vA.y = vA.y - -b2PpuRound(lambda * mAnx);
			vB.y = -b2PpuRound(lambda * mBnx) + vB.y;
			float32 crossA = b2PpuFnms(ccp->rA.y, Px, -b2PpuRound(Pn * ccp->rA.x));
			float32 crossB = b2PpuFnms(ccp->rB.y, Px, -b2PpuRound(Pn * ccp->rB.x));
			wA = b2PpuFnms(crossA, invIA, wA);
			wB = std::fmaf(crossB, invIB, wB);

			ccp->tangentImpulse = newImpulse;
		}

		// Solve normal constraints
		if (c->pointCount == 1)
		{
			b2ContactConstraintPoint* ccp = c->points + 0;

			b2Vec2 dv = b2PpuRelativeVelocity(vA, wA, ccp->rA, vB, wB, ccp->rB);

			float32 vn = std::fmaf(dv.x, normal.x, b2PpuRound(dv.y * normal.y));
			float32 lambda = -b2PpuRound(ccp->normalMass * (vn - ccp->velocityBias));

			// b2Max(normalImpulse + lambda, 0) as fsel(0 - x, 0, x): NaN is kept.
			float32 x = ccp->normalImpulse + lambda;
			float32 newImpulse = b2PpuSel(0.0f - x, 0.0f, x);
			lambda = newImpulse - ccp->normalImpulse;

			float32 Px = b2PpuRound(lambda * normal.x);
			float32 Py = b2PpuRound(lambda * normal.y);
			vA.x = b2PpuFnms(Px, invMassA, vA.x);
			vB.x = std::fmaf(Px, invMassB, vB.x);
			vA.y = b2PpuFnms(Py, invMassA, vA.y);
			vB.y = std::fmaf(Py, invMassB, vB.y);
			wA = b2PpuFnms(invIA, b2PpuCrossFms(ccp->rA, Px, Py), wA);
			wB = std::fmaf(invIB, b2PpuCrossFms(ccp->rB, Px, Py), wB);
			ccp->normalImpulse = newImpulse;
		}
		else
		{
			// Block solver developed in collaboration with Dirk Gregorius (back in 01/07 on Box2D_Lite).
			// Solves the 2x2 LCP vn = A * x + b by total enumeration (see Box2D
			// 2.1.0); the accumulated impulse a is substituted as x = x' - a and
			// b' = b - A * a.
			b2ContactConstraintPoint* cp1 = c->points + 0;
			b2ContactConstraintPoint* cp2 = c->points + 1;

			b2Vec2 a(cp1->normalImpulse, cp2->normalImpulse);
			b2Assert(a.x >= 0.0f && a.y >= 0.0f);

			b2Vec2 dv1 = b2PpuRelativeVelocity(vA, wA, cp1->rA, vB, wB, cp1->rB);
			b2Vec2 dv2 = b2PpuRelativeVelocity(vA, wA, cp2->rA, vB, wB, cp2->rB);

			float32 vn1 = std::fmaf(dv1.x, normal.x, b2PpuRound(dv1.y * normal.y));
			float32 vn2 = std::fmaf(dv2.x, normal.x, b2PpuRound(dv2.y * normal.y));

			b2Vec2 b;
			b.x = (vn1 - cp1->velocityBias) - std::fmaf(c->K.col1.x, a.x, b2PpuRound(c->K.col2.x * a.y));
			b.y = (vn2 - cp2->velocityBias) - std::fmaf(c->K.col1.y, a.x, b2PpuRound(c->K.col2.y * a.y));

			// Applies P1 + P2 with precomputed cross terms.
			float32 P1x, P1y, P2x, P2y, crossA1, crossA2, crossB1, crossB2;
#define B2_PPU_APPLY_BLOCK_IMPULSE() \
			{ \
				float32 Sx = P1x + P2x; \
				float32 Sy = P1y + P2y; \
				vA.x = b2PpuFnms(Sx, invMassA, vA.x); \
				vB.x = std::fmaf(Sx, invMassB, vB.x); \
				vA.y = b2PpuFnms(Sy, invMassA, vA.y); \
				vB.y = std::fmaf(Sy, invMassB, vB.y); \
				wA = b2PpuFnms(invIA, crossA1 + crossA2, wA); \
				wB = std::fmaf(invIB, crossB1 + crossB2, wB); \
			}

			for (;;)
			{
				// Case 1: vn = 0, x' = - inv(A) * b'
				b2Vec2 x;
				x.x = b2PpuFnma(c->normalMass.col1.x, b.x, b2PpuRound(c->normalMass.col2.x * b.y));
				x.y = b2PpuFnma(c->normalMass.col1.y, b.x, b2PpuRound(c->normalMass.col2.y * b.y));

				if (!(x.x < 0.0f) && !(x.y < 0.0f))
				{
					float32 dx = x.x - a.x;
					float32 dy = x.y - a.y;
					P1x = b2PpuRound(normal.x * dx);
					P1y = b2PpuRound(normal.y * dx);
					P2x = b2PpuRound(normal.x * dy);
					P2y = b2PpuRound(normal.y * dy);
					crossA1 = b2PpuCrossFms(cp1->rA, P1x, P1y);
					crossA2 = b2PpuCrossFms(cp2->rA, P2x, P2y);
					crossB1 = b2PpuCrossFms(cp1->rB, P1x, P1y);
					crossB2 = b2PpuCrossFms(cp2->rB, P2x, P2y);
					B2_PPU_APPLY_BLOCK_IMPULSE();
					cp1->normalImpulse = x.x;
					cp2->normalImpulse = x.y;
					break;
				}

				// Case 2: vn1 = 0 and x2 = 0. P2 = -a.y * normal.
				float32 q1 = b2PpuRound(cp1->normalMass * b.x);
				x.x = -q1;
				vn2 = -b2PpuRound(q1 * c->K.col1.y) + b.y;
				float32 ayNx = b2PpuRound(a.y * normal.x);
				float32 ayNy = b2PpuRound(a.y * normal.y);
				P2x = -ayNx;
				P2y = -ayNy;
				crossA2 = b2PpuCrossNeg(cp2->rA, ayNx, ayNy);
				crossB2 = b2PpuCrossNeg(cp2->rB, ayNx, ayNy);

				if (!(x.x < 0.0f) && !(vn2 < 0.0f))
				{
					float32 dx = x.x - a.x;
					P1x = b2PpuRound(normal.x * dx);
					P1y = b2PpuRound(normal.y * dx);
					crossA1 = b2PpuCrossFms(cp1->rA, P1x, P1y);
					crossB1 = b2PpuCrossFms(cp1->rB, P1x, P1y);
					B2_PPU_APPLY_BLOCK_IMPULSE();
					cp1->normalImpulse = x.x;
					cp2->normalImpulse = 0.0f;
					break;
				}

				// Case 3: vn2 = 0 and x1 = 0. P1 = -a.x * normal.
				float32 q2 = b2PpuRound(cp2->normalMass * b.y);
				x.y = -q2;
				vn1 = -b2PpuRound(q2 * c->K.col2.x) + b.x;
				float32 axNx = b2PpuRound(a.x * normal.x);
				float32 axNy = b2PpuRound(a.x * normal.y);
				P1x = -axNx;
				P1y = -axNy;
				crossA1 = b2PpuCrossNeg(cp1->rA, axNx, axNy);
				crossB1 = b2PpuCrossNeg(cp1->rB, axNx, axNy);

				if (!(x.y < 0.0f) && !(vn1 < 0.0f))
				{
					float32 dy = x.y - a.y;
					P2x = b2PpuRound(normal.x * dy);
					P2y = b2PpuRound(normal.y * dy);
					crossA2 = b2PpuCrossFms(cp2->rA, P2x, P2y);
					crossB2 = b2PpuCrossFms(cp2->rB, P2x, P2y);
					B2_PPU_APPLY_BLOCK_IMPULSE();
					cp1->normalImpulse = 0.0f;
					cp2->normalImpulse = x.y;
					break;
				}

				// Case 4: x1 = 0 and x2 = 0, so vn = b'. P1 and P2 are -a * normal
				// from cases 2 and 3.
				if (!(b.x < 0.0f) && !(b.y < 0.0f))
				{
					B2_PPU_APPLY_BLOCK_IMPULSE();
					cp1->normalImpulse = 0.0f;
					cp2->normalImpulse = 0.0f;
					break;
				}

				// No solution, give up. This is hit sometimes, but it doesn't seem to matter.
				break;
			}
#undef B2_PPU_APPLY_BLOCK_IMPULSE
		}

		bodyA->m_linearVelocity = vA;
		bodyA->m_angularVelocity = wA;
		bodyB->m_linearVelocity = vB;
		bodyB->m_angularVelocity = wB;
	}
}

void b2ContactSolver::FinalizeVelocityConstraints()
{
	for (int32 i = 0; i < m_constraintCount; ++i)
	{
		b2ContactConstraint* c = m_constraints + i;
		b2Manifold* m = c->manifold;

		for (int32 j = 0; j < c->pointCount; ++j)
		{
			m->m_points[j].m_normalImpulse = c->points[j].normalImpulse;
			m->m_points[j].m_tangentImpulse = c->points[j].tangentImpulse;
		}
	}
}

#if 0
// Sequential solver.
bool b2ContactSolver::SolvePositionConstraints(float32 baumgarte)
{
	float32 minSeparation = 0.0f;

	for (int32 i = 0; i < m_constraintCount; ++i)
	{
		b2ContactConstraint* c = m_constraints + i;
		b2Body* bodyA = c->bodyA;
		b2Body* bodyB = c->bodyB;
		float32 invMassA = bodyA->m_mass * bodyA->m_invMass;
		float32 invIA = bodyA->m_mass * bodyA->m_invI;
		float32 invMassB = bodyB->m_mass * bodyB->m_invMass;
		float32 invIB = bodyB->m_mass * bodyB->m_invI;

		b2Vec2 normal = c->normal;

		// Solve normal constraints
		for (int32 j = 0; j < c->pointCount; ++j)
		{
			b2ContactConstraintPoint* ccp = c->points + j;

			b2Vec2 r1 = b2Mul(bodyA->GetXForm().R, ccp->localAnchorA - bodyA->GetLocalCenter());
			b2Vec2 r2 = b2Mul(bodyB->GetXForm().R, ccp->localAnchorB - bodyB->GetLocalCenter());

			b2Vec2 p1 = bodyA->m_sweep.c + r1;
			b2Vec2 p2 = bodyB->m_sweep.c + r2;
			b2Vec2 dp = p2 - p1;

			// Approximate the current separation.
			float32 separation = b2Dot(dp, normal) + ccp->separation;

			// Track max constraint error.
			minSeparation = b2Min(minSeparation, separation);

			// Prevent large corrections and allow slop.
			float32 C = b2Clamp(baumgarte * (separation + b2_linearSlop), -b2_maxContactCorrection, 0.0f);

			// Compute normal impulse
			float32 impulse = -ccp->equalizedMass * C;

			b2Vec2 P = impulse * normal;

			bodyA->m_sweep.c -= invMassA * P;
			bodyA->m_sweep.a -= invIA * b2Cross(r1, P);
			bodyA->SynchronizeTransform();

			bodyB->m_sweep.c += invMassB * P;
			bodyB->m_sweep.a += invIB * b2Cross(r2, P);
			bodyB->SynchronizeTransform();
		}
	}

	// We can't expect minSpeparation >= -b2_linearSlop because we don't
	// push the separation above -b2_linearSlop.
	return minSeparation >= -1.5f * b2_linearSlop;
}

#elif 1

struct b2PositionSolverManifold
{
	void Initialize(b2ContactConstraint* cc)
	{
		b2Assert(cc->pointCount > 0);

		switch (cc->type)
		{
		case b2Manifold::e_circles:
			{
				b2Vec2 pointA = cc->bodyA->GetWorldPoint(cc->localPoint);
				b2Vec2 pointB = cc->bodyB->GetWorldPoint(cc->points[0].localPoint);
				// PS3: !(<=), so a NaN distance takes the normalizing branch.
				if (!(b2DistanceSquared(pointA, pointB) <= B2_FLT_EPSILON * B2_FLT_EPSILON))
				{
					m_normal = pointB - pointA;
					m_normal.Normalize();
				}
				else
				{
					m_normal.Set(1.0f, 0.0f);
				}

				m_points[0] = 0.5f * (pointA + pointB);
				m_separations[0] = b2Dot(pointB - pointA, m_normal) - cc->radius;
			}
			break;

		case b2Manifold::e_faceA:
			{
				m_normal = cc->bodyA->GetWorldVector(cc->localPlaneNormal);
				b2Vec2 planePoint = cc->bodyA->GetWorldPoint(cc->localPoint);

				for (int32 i = 0; i < cc->pointCount; ++i)
				{
					b2Vec2 clipPoint = cc->bodyB->GetWorldPoint(cc->points[i].localPoint);
					m_separations[i] = b2Dot(clipPoint - planePoint, m_normal) - cc->radius;
					m_points[i] = clipPoint;
				}
			}
			break;

		case b2Manifold::e_faceB:
			{
				m_normal = cc->bodyB->GetWorldVector(cc->localPlaneNormal);
				b2Vec2 planePoint = cc->bodyB->GetWorldPoint(cc->localPoint);

				for (int32 i = 0; i < cc->pointCount; ++i)
				{
					b2Vec2 clipPoint = cc->bodyA->GetWorldPoint(cc->points[i].localPoint);
					m_separations[i] = b2Dot(clipPoint - planePoint, m_normal) - cc->radius;
					m_points[i] = clipPoint;
				}

				// Ensure normal points from A to B
				m_normal = -m_normal;
			}
			break;
		}
	}

	b2Vec2 m_normal;
	b2Vec2 m_points[b2_maxManifoldPoints];
	float32 m_separations[b2_maxManifoldPoints];
};

// Sequential solver, following the PS3 ELF (0x15c350): normal * mass
// products are hoisted, the negated impulse's cross terms stay unfused and
// the min/clamp/return comparisons use the compiled fsel and NaN forms.
bool b2ContactSolver::SolvePositionConstraints(float32 baumgarte)
{
	float32 minSeparation = 0.0f;

	for (int32 i = 0; i < m_constraintCount; ++i)
	{
		b2ContactConstraint* c = m_constraints + i;
		b2Body* bodyA = c->bodyA;
		b2Body* bodyB = c->bodyB;

		float32 invMassA = bodyA->m_mass * bodyA->m_invMass;
		float32 invIA = bodyA->m_mass * bodyA->m_invI;
		float32 invMassB = bodyB->m_mass * bodyB->m_invMass;
		float32 invIB = bodyB->m_mass * bodyB->m_invI;

		b2PositionSolverManifold psm;
		psm.Initialize(c);
		b2Vec2 normal = psm.m_normal;

		const float32 mAnx = b2PpuRound(normal.x * invMassA);
		const float32 mAny = b2PpuRound(normal.y * invMassA);
		const float32 mBnx = b2PpuRound(normal.x * invMassB);
		const float32 mBny = b2PpuRound(normal.y * invMassB);

		// Solve normal constraints
		for (int32 j = 0; j < c->pointCount; ++j)
		{
			b2ContactConstraintPoint* ccp = c->points + j;

			b2Vec2 point = psm.m_points[j];
			float32 separation = psm.m_separations[j];

			b2Vec2 rA = point - bodyA->m_sweep.c;
			b2Vec2 rB = point - bodyB->m_sweep.c;

			// Track max constraint error: b2Min as fsel, keeping minSeparation on NaN.
			minSeparation = b2PpuSel(minSeparation - separation, separation, minSeparation);

			// Prevent large corrections and allow slop.
			float32 C = b2PpuClamp(baumgarte * (separation + b2_linearSlop), -b2_maxContactCorrection, 0.0f);

			// impulse = -equalizedMass * C and P = impulse * normal.
			float32 q = b2PpuRound(ccp->equalizedMass * C);
			float32 qnx = b2PpuRound(q * normal.x);
			float32 qny = b2PpuRound(q * normal.y);

			bodyA->m_sweep.c.x = bodyA->m_sweep.c.x - -b2PpuRound(q * mAnx);
			bodyA->m_sweep.c.y = bodyA->m_sweep.c.y - -b2PpuRound(q * mAny);
			float32 crossA = -b2PpuRound(qny * rA.x) - -b2PpuRound(qnx * rA.y);
			bodyA->m_sweep.a = b2PpuFnms(crossA, invIA, bodyA->m_sweep.a);
			bodyA->SynchronizeTransform();

			float32 crossB = -b2PpuRound(qny * rB.x) - -b2PpuRound(qnx * rB.y);
			bodyB->m_sweep.c.x = bodyB->m_sweep.c.x + -b2PpuRound(q * mBnx);
			bodyB->m_sweep.c.y = bodyB->m_sweep.c.y + -b2PpuRound(q * mBny);
			bodyB->m_sweep.a = std::fmaf(crossB, invIB, bodyB->m_sweep.a);
			bodyB->SynchronizeTransform();
		}
	}

	// We can't expect minSpeparation >= -b2_linearSlop because we don't
	// push the separation above -b2_linearSlop.
	return !(minSeparation < -1.5f * b2_linearSlop);
}

#endif