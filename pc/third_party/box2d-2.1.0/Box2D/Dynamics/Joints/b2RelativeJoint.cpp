#include <Box2D/Dynamics/Joints/b2RelativeJoint.h>
#include <Box2D/Dynamics/b2Body.h>

b2RelativeJoint::b2RelativeJoint(const b2RelativeJointDef* def)
	: b2Joint(def), m_relativeVelocity(0, 0),
	  m_previousVelocity(def->hasPreviousVelocity ? def->previousVelocity : def->body1->GetLinearVelocity())
{
}

b2Vec2 b2RelativeJoint::GetAnchor1() const { return b2Vec2(0, 0); }
b2Vec2 b2RelativeJoint::GetAnchor2() const { return b2Vec2(0, 0); }
b2Vec2 b2RelativeJoint::GetReactionForce(float32) const { return b2Vec2(0, 0); }
float32 b2RelativeJoint::GetReactionTorque(float32) const { return 0; }
void b2RelativeJoint::SetRelativeVelocity(const b2Vec2& velocity) { m_relativeVelocity = velocity; }
void b2RelativeJoint::InitVelocityConstraints(const b2TimeStep&) {}

void b2RelativeJoint::SolveVelocityConstraints(const b2TimeStep&)
{
	const b2Vec2 velocity = m_bodyA->GetLinearVelocity();
	m_bodyB->SetLinearVelocity(m_bodyB->GetLinearVelocity() + (velocity - m_previousVelocity));
	m_previousVelocity = velocity;
}

bool b2RelativeJoint::SolvePositionConstraints(float32) { return true; }
