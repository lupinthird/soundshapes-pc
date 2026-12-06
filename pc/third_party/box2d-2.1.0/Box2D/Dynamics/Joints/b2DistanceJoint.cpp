/*
* Copyright (c) 2006-2007 Erin Catto http://www.gphysics.com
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

#include <Box2D/Dynamics/Joints/b2DistanceJoint.h>
#include <Box2D/Dynamics/b2Body.h>
#include <Box2D/Dynamics/b2TimeStep.h>

// 1-D constrained system
// m (v2 - v1) = lambda
// v2 + (beta/h) * x1 + gamma * lambda = 0, gamma has units of inverse mass.
// x2 = x1 + h * v2

// 1-D mass-damper-spring system
// m (v2 - v1) + h * d * v2 + h * k * 

// C = norm(p2 - p1) - L
// u = (p2 - p1) / norm(p2 - p1)
// Cdot = dot(u, v2 + cross(w2, r2) - v1 - cross(w1, r1))
// J = [-u -cross(r1, u) u cross(r2, u)]
// K = J * invM * JT
//   = invMass1 + invI1 * cross(r1, u)^2 + invMass2 + invI2 * cross(r2, u)^2

void b2DistanceJointDef::Initialize(b2Body* b1, b2Body* b2,
									const b2Vec2& anchor1, const b2Vec2& anchor2)
{
	body1 = b1;
	body2 = b2;
	localAnchor1 = body1->GetLocalPoint(anchor1);
	localAnchor2 = body2->GetLocalPoint(anchor2);
	b2Vec2 d = anchor2 - anchor1;
	length = d.Length();
}


b2DistanceJoint::b2DistanceJoint(const b2DistanceJointDef* def)
: b2Joint(def)
{
	m_localAnchor1 = def->localAnchor1;
	m_localAnchor2 = def->localAnchor2;
	m_length = def->length;
	m_frequencyHz = def->frequencyHz;
	m_dampingRatio = def->dampingRatio;
	m_impulse = 0.0f;
	m_gamma = 0.0f;
	m_bias = 0.0f;
}

// R * v as compiled for the PPU: the col2 product is fused into col1's.
static inline b2Vec2 b2PpuMulR(const b2Mat22& R, const b2Vec2& v)
{
	return b2Vec2(b2PpuFma(R.col1.x, v.x, R.col2.x * v.y), b2PpuFma(R.col1.y, v.x, R.col2.y * v.y));
}

// PS3 ELF 0x15d0d8: NaN-inclusive slop test, rsqrt normalisation and the
// compiled FMA grouping.
void b2DistanceJoint::InitVelocityConstraints(const b2TimeStep& step)
{
	b2Body* b1 = m_bodyA;
	b2Body* b2 = m_bodyB;

	// Compute the effective mass matrix.
	b2Vec2 r1 = b2PpuMulR(b1->GetTransform().R, m_localAnchor1 - b1->GetLocalCenter());
	b2Vec2 r2 = b2PpuMulR(b2->GetTransform().R, m_localAnchor2 - b2->GetLocalCenter());
	m_u = b2->m_sweep.c + r2 - b1->m_sweep.c - r1;

	// Handle singularity.
	float32 lengthSquared = b2PpuFma(m_u.x, m_u.x, m_u.y * m_u.y);
	float32 length = std::sqrt(lengthSquared);
	if (!(length <= b2_linearSlop))
	{
		m_u *= b2PpuRsqrt(lengthSquared);
	}
	else
	{
		m_u.Set(0.0f, 0.0f);
	}

	float32 cr1u = b2PpuFms(r1.x, m_u.y, r1.y * m_u.x);
	float32 cr2u = b2PpuFms(r2.x, m_u.y, r2.y * m_u.x);
	float32 invMass = b2PpuFma(b1->m_invI * cr1u, cr1u, b1->m_invMass) + b2->m_invMass;
	invMass = b2PpuFma(b2->m_invI * cr2u, cr2u, invMass);

	m_mass = invMass != 0.0f ? 1.0f / invMass : 0.0f;

	if (m_frequencyHz > 0.0f)
	{
		float32 C = length - m_length;

		// Frequency
		float32 omega = m_frequencyHz * (2.0f * b2_pi);

		// Spring stiffness
		float32 k = b2PpuRound(m_mass * omega) * omega;

		// magic formulas; d = 2 * m_mass * m_dampingRatio * omega is fused in.
		float32 dtk = b2PpuRound(step.dt * k);
		m_gamma = step.dt * b2PpuFma(b2PpuRound(m_mass * 2.0f) * m_dampingRatio, omega, dtk);
		m_gamma = m_gamma != 0.0f ? 1.0f / m_gamma : 0.0f;
		m_bias = b2PpuRound(b2PpuRound(C * step.dt) * k) * m_gamma;

		m_mass = invMass + m_gamma;
		m_mass = m_mass != 0.0f ? 1.0f / m_mass : 0.0f;
	}

	if (step.warmStarting)
	{
		// Scale the impulse to support a variable time step.
		m_impulse *= step.dtRatio;

		b2Vec2 P = m_impulse * m_u;
		b1->m_linearVelocity.x = b2PpuFnms(P.x, b1->m_invMass, b1->m_linearVelocity.x);
		b1->m_linearVelocity.y = b2PpuFnms(P.y, b1->m_invMass, b1->m_linearVelocity.y);
		b1->m_angularVelocity = b2PpuFnms(b1->m_invI, b2PpuFms(P.y, r1.x, P.x * r1.y), b1->m_angularVelocity);
		b2->m_linearVelocity.x = b2PpuFma(P.x, b2->m_invMass, b2->m_linearVelocity.x);
		b2->m_linearVelocity.y = b2PpuFma(P.y, b2->m_invMass, b2->m_linearVelocity.y);
		b2->m_angularVelocity = b2PpuFma(b2->m_invI, b2PpuFms(P.y, r2.x, P.x * r2.y), b2->m_angularVelocity);
	}
	else
	{
		m_impulse = 0.0f;
	}
}

// PS3 ELF 0x15d3d0: stock maths; the negated -w*r.y and body-update products
// are rounded separately (unfused).
void b2DistanceJoint::SolveVelocityConstraints(const b2TimeStep& step)
{
	B2_NOT_USED(step);

	b2Body* b1 = m_bodyA;
	b2Body* b2 = m_bodyB;

	b2Vec2 r1 = b2PpuMulR(b1->GetTransform().R, m_localAnchor1 - b1->GetLocalCenter());
	b2Vec2 r2 = b2PpuMulR(b2->GetTransform().R, m_localAnchor2 - b2->GetLocalCenter());

	// Cdot = dot(u, v + cross(w, r))
	const float32 w1 = b1->m_angularVelocity, w2 = b2->m_angularVelocity;
	b2Vec2 v1(b1->m_linearVelocity.x + b2PpuRound(-(r1.y * w1)), b2PpuFma(r1.x, w1, b1->m_linearVelocity.y));
	b2Vec2 v2(b2->m_linearVelocity.x + b2PpuRound(-(r2.y * w2)), b2PpuFma(r2.x, w2, b2->m_linearVelocity.y));
	float32 Cdot = b2PpuFma(m_u.x, v2.x - v1.x, b2PpuRound(m_u.y * (v2.y - v1.y)));

	// negImpulse = -impulse; P = negImpulse * u = -(impulse * u).
	float32 negImpulse = m_mass * b2PpuFma(m_gamma, m_impulse, Cdot + m_bias);
	m_impulse += -negImpulse;

	b2Vec2 P(negImpulse * m_u.x, negImpulse * m_u.y);
	b1->m_linearVelocity.x -= b2PpuRound(-(P.x * b1->m_invMass));
	b1->m_linearVelocity.y -= b2PpuRound(-(P.y * b1->m_invMass));
	b1->m_angularVelocity = b2PpuFnms(b1->m_invI,
		b2PpuRound(-(P.y * r1.x)) - b2PpuRound(-(P.x * r1.y)), b1->m_angularVelocity);
	b2->m_linearVelocity.x += b2PpuRound(-(P.x * b2->m_invMass));
	b2->m_linearVelocity.y += b2PpuRound(-(P.y * b2->m_invMass));
	b2->m_angularVelocity = b2PpuFma(b2->m_invI,
		b2PpuRound(-(P.y * r2.x)) - b2PpuRound(-(P.x * r2.y)), b2->m_angularVelocity);
}

// PS3 ELF 0x15d5b0: solved unless frequencyHz > 0 is ordered (a NaN frequency
// returns true); fsel clamp to +/-b2_maxLinearCorrection (20).
bool b2DistanceJoint::SolvePositionConstraints(float32 baumgarte)
{
	B2_NOT_USED(baumgarte);

	if (!(m_frequencyHz <= 0.0f))
	{
		// There is no position correction for soft distance constraints.
		return true;
	}

	b2Body* b1 = m_bodyA;
	b2Body* b2 = m_bodyB;

	b2Vec2 r1 = b2PpuMulR(b1->GetTransform().R, m_localAnchor1 - b1->GetLocalCenter());
	b2Vec2 r2 = b2PpuMulR(b2->GetTransform().R, m_localAnchor2 - b2->GetLocalCenter());

	b2Vec2 d = b2->m_sweep.c + r2 - b1->m_sweep.c - r1;

	float32 length = d.Normalize();
	float32 C = length - m_length;
	C = b2PpuClamp(C, -b2_maxLinearCorrection, b2_maxLinearCorrection);

	// negImpulse = -impulse, as in SolveVelocityConstraints.
	float32 negImpulse = m_mass * C;
	m_u = d;
	b2Vec2 P(negImpulse * m_u.x, negImpulse * m_u.y);

	b1->m_sweep.c.x -= b2PpuRound(-(P.x * b1->m_invMass));
	b1->m_sweep.c.y -= b2PpuRound(-(P.y * b1->m_invMass));
	b1->m_sweep.a = b2PpuFnms(b1->m_invI,
		b2PpuRound(-(P.y * r1.x)) - b2PpuRound(-(P.x * r1.y)), b1->m_sweep.a);
	b2->m_sweep.a = b2PpuFma(b2->m_invI,
		b2PpuRound(-(P.y * r2.x)) - b2PpuRound(-(P.x * r2.y)), b2->m_sweep.a);
	b2->m_sweep.c.x += b2PpuRound(-(P.x * b2->m_invMass));
	b2->m_sweep.c.y += b2PpuRound(-(P.y * b2->m_invMass));

	b1->SynchronizeTransform();
	b2->SynchronizeTransform();

	return b2Abs(C) < b2_linearSlop;
}

b2Vec2 b2DistanceJoint::GetAnchor1() const
{
	return m_bodyA->GetWorldPoint(m_localAnchor1);
}

b2Vec2 b2DistanceJoint::GetAnchor2() const
{
	return m_bodyB->GetWorldPoint(m_localAnchor2);
}

b2Vec2 b2DistanceJoint::GetReactionForce(float32 inv_dt) const
{
	b2Vec2 F = (inv_dt * m_impulse) * m_u;
	return F;
}

float32 b2DistanceJoint::GetReactionTorque(float32 inv_dt) const
{
	B2_NOT_USED(inv_dt);
	return 0.0f;
}
