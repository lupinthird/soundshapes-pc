#ifndef B2_RELATIVE_JOINT_H
#define B2_RELATIVE_JOINT_H

#include <Box2D/Dynamics/Joints/b2Joint.h>

// PS3 extension: ELF relative joint type 10.
struct b2RelativeJointDef : public b2JointDef
{
	b2RelativeJointDef() : hasPreviousVelocity(false), previousVelocity(0, 0) { type = e_relativeJoint; }
	bool hasPreviousVelocity;
	b2Vec2 previousVelocity;
};

class b2RelativeJoint : public b2Joint
{
public:
	explicit b2RelativeJoint(const b2RelativeJointDef* def);
	b2Vec2 GetAnchor1() const override;
	b2Vec2 GetAnchor2() const override;
	b2Vec2 GetReactionForce(float32 inv_dt) const override;
	float32 GetReactionTorque(float32 inv_dt) const override;
	void SetRelativeVelocity(const b2Vec2& velocity);

	void InitVelocityConstraints(const b2TimeStep& step) override;
	void SolveVelocityConstraints(const b2TimeStep& step) override;
	bool SolvePositionConstraints(float32 baumgarte) override;

private:
	b2Vec2 m_relativeVelocity;
	b2Vec2 m_previousVelocity;
};

#endif
