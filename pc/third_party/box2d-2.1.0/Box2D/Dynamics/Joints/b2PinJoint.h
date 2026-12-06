#ifndef B2_PIN_JOINT_H
#define B2_PIN_JOINT_H

#include <Box2D/Dynamics/Joints/b2Joint.h>

// PS3 extension: ELF joint type 9 (game PIN joint). A single-body joint that
// pins a body point to the world point it occupied when the joint was
// created, with an optional angular limit and motor relative to the body's
// creation-time angle. Both body pointers refer to the pinned body.
struct b2PinJointDef : public b2JointDef
{
	b2PinJointDef()
	{
		type = e_pinJoint;
		localAnchor.Set(0.0f, 0.0f);
		referenceAngle = 0.0f;
		enableLimit = false;
		lowerAngle = 0.0f;
		upperAngle = 0.0f;
		enableMotor = false;
		motorSpeed = 0.0f;
		maxMotorTorque = 0.0f;
	}

	/// ELF 0x15fe10: body1 = body2 = body; the anchor is in world coordinates.
	void Initialize(b2Body* body, const b2Vec2& anchor);

	b2Vec2 localAnchor;
	float32 referenceAngle;
	bool enableLimit;
	float32 lowerAngle;
	float32 upperAngle;
	bool enableMotor;
	float32 motorSpeed;
	float32 maxMotorTorque;
};

class b2PinJoint : public b2Joint
{
public:
	b2Vec2 GetAnchor1() const override;
	b2Vec2 GetAnchor2() const override;

	b2Vec2 GetReactionForce(float32 inv_dt) const override;
	float32 GetReactionTorque(float32 inv_dt) const override;

	void SetMotorSpeed(float32 speed);
	void SetMaxMotorTorque(float32 torque);

	// Host-only conveniences (the retail game only configures these through
	// the joint definition); they wake the body like the ELF setters.
	void EnableLimit(bool flag);
	void SetLimits(float32 lower, float32 upper);
	void EnableMotor(bool flag);

protected:
	friend class b2Joint;

	explicit b2PinJoint(const b2PinJointDef* def);

	void InitVelocityConstraints(const b2TimeStep& step) override;
	void SolveVelocityConstraints(const b2TimeStep& step) override;
	bool SolvePositionConstraints(float32 baumgarte) override;

	b2Vec2 m_localAnchor;
	b2Vec2 m_groundLocalAnchor;
	b2Vec3 m_impulse;
	float32 m_motorImpulse;
	b2Mat33 m_mass;
	float32 m_motorMass;

	bool m_enableMotor;
	float32 m_maxMotorTorque;
	float32 m_motorSpeed;

	bool m_enableLimit;
	float32 m_referenceAngle;
	float32 m_lowerAngle;
	float32 m_upperAngle;
	b2LimitState m_limitState;

	// Body state captured at construction; the world anchor is
	// R0 * (m_groundLocalAnchor - m_localCenter0) + m_center0.
	float32 m_angle0;
	b2Transform m_xf0;
	b2Vec2 m_localCenter0;
	b2Vec2 m_center0;
};

#endif
