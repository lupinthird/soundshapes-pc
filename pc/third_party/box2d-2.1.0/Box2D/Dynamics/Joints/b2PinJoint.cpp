#include <Box2D/Dynamics/Joints/b2PinJoint.h>
#include <Box2D/Dynamics/b2Body.h>
#include <Box2D/Dynamics/b2TimeStep.h>

// Ported from the PS3 ELF (type 9, vtable 0x3a3340). It is the body1 half of
// a revolute joint whose second body is the pinned body's own pose at
// construction (zero velocity, no mass): the angle is initialAngle - angle.

// R * v as compiled for the PPU: the col2 product is fused into col1's.
static inline b2Vec2 b2PinMulR(const b2Mat22& R, const b2Vec2& v)
{
	return b2Vec2(b2PpuFma(R.col1.x, v.x, R.col2.x * v.y), b2PpuFma(R.col1.y, v.x, R.col2.y * v.y));
}

void b2PinJointDef::Initialize(b2Body* body, const b2Vec2& anchor)
{
	body1 = body;
	body2 = body;
	localAnchor = body1->GetLocalPoint(anchor);
	referenceAngle = body2->GetAngle() - body1->GetAngle();
}

// ELF 0x15ff64
b2PinJoint::b2PinJoint(const b2PinJointDef* def)
: b2Joint(def)
{
	m_localAnchor = def->localAnchor;
	m_groundLocalAnchor = def->localAnchor;
	m_impulse.SetZero();
	m_motorImpulse = 0.0f;
	m_motorMass = 0.0f;

	m_enableMotor = def->enableMotor;
	m_maxMotorTorque = def->maxMotorTorque;
	m_motorSpeed = def->motorSpeed;

	m_enableLimit = def->enableLimit;
	m_referenceAngle = def->referenceAngle;
	m_lowerAngle = def->lowerAngle;
	m_upperAngle = def->upperAngle;
	m_limitState = e_inactiveLimit;

	m_angle0 = m_bodyA->m_sweep.a;
	m_xf0 = m_bodyA->m_xf;
	m_localCenter0 = m_bodyA->m_sweep.localCenter;
	m_center0 = m_bodyA->m_sweep.c;
}

// ELF 0x1600d0
void b2PinJoint::InitVelocityConstraints(const b2TimeStep& step)
{
	b2Body* b1 = m_bodyA;

	b2Vec2 r1 = b2PinMulR(b1->GetTransform().R, m_localAnchor - b1->GetLocalCenter());

	float32 m1 = b1->m_invMass;
	float32 i1 = b1->m_invI;

	const float32 offDiagonal = -((r1.x * r1.y) * i1);
	const float32 xz = -(i1 * r1.y);
	const float32 yz = i1 * r1.x;
	m_mass.col1.x = b2PpuFma(r1.y * r1.y, i1, m1);
	m_mass.col1.y = offDiagonal;
	m_mass.col1.z = xz;
	m_mass.col2.x = offDiagonal;
	m_mass.col2.y = b2PpuFma(r1.x * r1.x, i1, m1);
	m_mass.col2.z = yz;
	m_mass.col3.x = xz;
	m_mass.col3.y = yz;
	m_mass.col3.z = i1;

	m_motorMass = 1.0f / i1;

	if (m_enableMotor == false)
	{
		m_motorImpulse = 0.0f;
	}

	// Unlike the revolute joint, a body without rotational freedom skips the
	// limit; neither inactive path clears the accumulated limit impulse.
	if (m_enableLimit && i1 > 0.0f)
	{
		float32 jointAngle = (m_angle0 - b1->m_sweep.a) - m_referenceAngle;
		if (!(b2PpuSel(-(m_upperAngle - m_lowerAngle), -(m_upperAngle - m_lowerAngle),
			m_upperAngle - m_lowerAngle) >= 2.0f * b2_angularSlop))
		{
			m_limitState = e_equalLimits;
		}
		else if (!(jointAngle > m_lowerAngle))
		{
			if (m_limitState != e_atLowerLimit)
			{
				m_impulse.z = 0.0f;
			}
			m_limitState = e_atLowerLimit;
		}
		else if (!(jointAngle < m_upperAngle))
		{
			if (m_limitState != e_atUpperLimit)
			{
				m_impulse.z = 0.0f;
			}
			m_limitState = e_atUpperLimit;
		}
		else
		{
			m_limitState = e_inactiveLimit;
			m_impulse.z = 0.0f;
		}
	}
	else
	{
		m_limitState = e_inactiveLimit;
	}

	if (step.warmStarting)
	{
		// Scale impulses to support a variable time step.
		m_impulse.x *= step.dtRatio;
		m_impulse.y *= step.dtRatio;
		m_impulse.z *= step.dtRatio;
		m_motorImpulse *= step.dtRatio;

		const b2Vec2 P(m_impulse.x, m_impulse.y);
		b1->m_linearVelocity.x = b2PpuFnms(P.x, m1, b1->m_linearVelocity.x);
		b1->m_linearVelocity.y = b2PpuFnms(P.y, m1, b1->m_linearVelocity.y);
		const float32 cross = b2PpuFms(P.y, r1.x, P.x * r1.y);
		b1->m_angularVelocity = b2PpuFnms(i1, (cross + m_motorImpulse) + m_impulse.z, b1->m_angularVelocity);
	}
	else
	{
		m_impulse.SetZero();
		m_motorImpulse = 0.0f;
	}
}

// ELF 0x160300
void b2PinJoint::SolveVelocityConstraints(const b2TimeStep& step)
{
	b2Body* b1 = m_bodyA;

	b2Vec2 v1 = b1->m_linearVelocity;
	float32 w1 = b1->m_angularVelocity;
	const float32 m1 = b1->m_invMass;
	const float32 i1 = b1->m_invI;

	// Solve motor constraint.
	if (m_enableMotor && m_limitState != e_equalLimits)
	{
		float32 Cdot = -w1 - m_motorSpeed;
		float32 maxImpulse = step.dt * m_maxMotorTorque;
		float32 oldImpulse = m_motorImpulse;
		m_motorImpulse = b2PpuClamp(oldImpulse + b2PpuRound(-(m_motorMass * Cdot)), -maxImpulse, maxImpulse);
		w1 = b2PpuFnms(i1, m_motorImpulse - oldImpulse, w1);
	}

	b2Vec2 r1 = b2PinMulR(b1->GetTransform().R, m_localAnchor - b1->GetLocalCenter());
	// -Cdot1 = v1 + cross(w1, r1); -Cdot2 = w1.
	const b2Vec2 minusCdot1(v1.x - b2PpuRound(r1.y * w1), b2PpuFma(r1.x, w1, v1.y));

	// Solve limit constraint.
	if (m_enableLimit && m_limitState != e_inactiveLimit)
	{
		b2Vec3 impulse = m_mass.Solve33(b2Vec3(minusCdot1.x, minusCdot1.y, w1));

		if (m_limitState == e_equalLimits)
		{
			m_impulse += impulse;
		}
		else if (m_limitState == e_atLowerLimit)
		{
			float32 newImpulse = m_impulse.z + impulse.z;
			if (!(newImpulse >= 0.0f))
			{
				b2Vec2 reduced = m_mass.Solve22(minusCdot1);
				impulse.x = reduced.x;
				impulse.y = reduced.y;
				impulse.z = -m_impulse.z;
				m_impulse.x += reduced.x;
				m_impulse.y += reduced.y;
				m_impulse.z = 0.0f;
			}
		}
		else if (m_limitState == e_atUpperLimit)
		{
			float32 newImpulse = m_impulse.z + impulse.z;
			if (!(newImpulse <= 0.0f))
			{
				b2Vec2 reduced = m_mass.Solve22(minusCdot1);
				impulse.x = reduced.x;
				impulse.y = reduced.y;
				impulse.z = -m_impulse.z;
				m_impulse.x += reduced.x;
				m_impulse.y += reduced.y;
				m_impulse.z = 0.0f;
			}
		}

		const float32 cross = b2PpuFms(impulse.y, r1.x, impulse.x * r1.y);
		v1.x = b2PpuFnms(impulse.x, m1, v1.x);
		v1.y = b2PpuFnms(impulse.y, m1, v1.y);
		w1 = b2PpuFnms(i1, cross + impulse.z, w1);
	}
	else
	{
		// Solve point-to-point constraint
		b2Vec2 impulse = m_mass.Solve22(minusCdot1);

		m_impulse.x += impulse.x;
		m_impulse.y += impulse.y;

		const float32 cross = b2PpuFms(r1.x, impulse.y, r1.y * impulse.x);
		v1.x = b2PpuFnms(m1, impulse.x, v1.x);
		v1.y = b2PpuFnms(m1, impulse.y, v1.y);
		w1 = b2PpuFnms(i1, cross, w1);
	}

	b1->m_linearVelocity = v1;
	b1->m_angularVelocity = w1;
}

// ELF 0x1606f0
bool b2PinJoint::SolvePositionConstraints(float32 baumgarte)
{
	B2_NOT_USED(baumgarte);

	b2Body* b1 = m_bodyA;

	float32 angularError = 0.0f;
	float32 positionError = 0.0f;

	// Solve angular limit constraint.
	if (m_enableLimit && m_limitState != e_inactiveLimit)
	{
		float32 angle = (m_angle0 - b1->m_sweep.a) - m_referenceAngle;
		float32 limitImpulse = 0.0f;

		if (m_limitState == e_equalLimits)
		{
			// Prevent large angular corrections
			float32 C = b2PpuClamp(angle - m_lowerAngle, -b2_maxAngularCorrection, b2_maxAngularCorrection);
			limitImpulse = -(m_motorMass * C);
			angularError = b2PpuSel(-C, -C, C);
		}
		else if (m_limitState == e_atLowerLimit)
		{
			float32 C = angle - m_lowerAngle;
			angularError = -C;

			// Prevent large angular corrections and allow some slop.
			C = b2PpuClamp(C + b2_angularSlop, -b2_maxAngularCorrection, 0.0f);
			limitImpulse = -(m_motorMass * C);
		}
		else if (m_limitState == e_atUpperLimit)
		{
			float32 C = angle - m_upperAngle;
			angularError = C;

			// Prevent large angular corrections and allow some slop.
			C = b2PpuClamp(C - b2_angularSlop, 0.0f, b2_maxAngularCorrection);
			limitImpulse = -(m_motorMass * C);
		}

		b1->m_sweep.a = b2PpuFnms(b1->m_invI, limitImpulse, b1->m_sweep.a);
		b1->SynchronizeTransform();
	}

	// Solve point-to-point constraint against the creation-time pose.
	{
		const float32 m1 = b1->m_invMass;
		const float32 i1 = b1->m_invI;

		b2Vec2 r1 = b2PinMulR(b1->GetTransform().R, m_localAnchor - b1->GetLocalCenter());
		b2Vec2 r2 = b2PinMulR(m_xf0.R, m_groundLocalAnchor - m_localCenter0);
		b2Vec2 p2 = m_center0 + r2;

		b2Vec2 c = b1->m_sweep.c;
		b2Vec2 C = p2 - c - r1;
		const float32 lengthSquared = b2PpuFma(C.x, C.x, C.y * C.y);
		positionError = std::sqrt(lengthSquared);

		// Handle large detachment with a particle solution (no rotation).
		// The ELF threshold is the folded float (10 * b2_linearSlop)^2.
		if (!(lengthSquared <= 0.0024999997f))
		{
			const float32 invMass = 1.0f / b2PpuSel(m1 - B2_FLT_EPSILON, m1, B2_FLT_EPSILON);
			const float32 half = m1 * 0.5f;
			c.x -= b2PpuRound(-(b2PpuRound(C.x * invMass) * half));
			c.y -= b2PpuRound(-(b2PpuRound(C.y * invMass) * half));
			C = p2 - c - r1;
		}

		const float32 a11 = b2PpuFma(i1 * r1.y, r1.y, m1);
		const float32 a22 = b2PpuFma(i1 * r1.x, r1.x, m1);
		// The off-diagonal entries are -k12.
		const float32 k12 = (i1 * r1.x) * r1.y;
		float32 det = b2PpuFms(a11, a22, k12 * k12);
		if (det != 0.0f)
		{
			det = 1.0f / det;
		}
		const b2Vec2 impulse(det * (b2PpuRound(-(C.x * a22)) - b2PpuRound(k12 * C.y)),
			det * (b2PpuRound(-(C.y * a11)) - b2PpuRound(k12 * C.x)));

		c.x = b2PpuFnms(impulse.x, m1, c.x);
		c.y = b2PpuFnms(impulse.y, m1, c.y);
		b1->m_sweep.c = c;
		b1->m_sweep.a = b2PpuFnms(i1, b2PpuFms(impulse.y, r1.x, impulse.x * r1.y), b1->m_sweep.a);
		b1->SynchronizeTransform();
	}

	// A NaN error does not fail the test.
	return !(positionError > b2_linearSlop) && !(angularError > b2_angularSlop);
}

// ELF 0x15fe7c / 0x15febc: both anchors are the pinned body's point.
b2Vec2 b2PinJoint::GetAnchor1() const
{
	return m_bodyA->GetWorldPoint(m_localAnchor);
}

b2Vec2 b2PinJoint::GetAnchor2() const
{
	return m_bodyA->GetWorldPoint(m_localAnchor);
}

// ELF 0x15fefc
b2Vec2 b2PinJoint::GetReactionForce(float32 inv_dt) const
{
	return b2Vec2(m_impulse.x * inv_dt, m_impulse.y * inv_dt);
}

// ELF 0x15ff18
float32 b2PinJoint::GetReactionTorque(float32 inv_dt) const
{
	return inv_dt * m_impulse.z;
}

// ELF 0x15ff24
void b2PinJoint::SetMotorSpeed(float32 speed)
{
	m_bodyA->WakeUp();
	m_motorSpeed = speed;
}

// ELF 0x15ff44
void b2PinJoint::SetMaxMotorTorque(float32 torque)
{
	m_bodyA->WakeUp();
	m_maxMotorTorque = torque;
}

void b2PinJoint::EnableLimit(bool flag)
{
	m_bodyA->WakeUp();
	m_enableLimit = flag;
}

void b2PinJoint::SetLimits(float32 lower, float32 upper)
{
	m_bodyA->WakeUp();
	m_lowerAngle = lower;
	m_upperAngle = upper;
}

void b2PinJoint::EnableMotor(bool flag)
{
	m_bodyA->WakeUp();
	m_enableMotor = flag;
}
