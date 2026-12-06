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

#include <Box2D/Dynamics/b2Body.h>
#include <Box2D/Dynamics/b2Fixture.h>
#include <Box2D/Dynamics/b2World.h>
#include <Box2D/Dynamics/Contacts/b2Contact.h>
#include <Box2D/Dynamics/Joints/b2Joint.h>

b2Body::b2Body(const b2BodyDef* bd, b2World* world)
{
	m_flags = 0;

	if (bd->isBullet)
	{
		m_flags |= e_bulletFlag;
	}
	if (bd->fixedRotation)
	{
		m_flags |= e_fixedRotationFlag;
	}
	if (bd->allowSleep)
	{
		m_flags |= e_allowSleepFlag;
	}
	if (bd->isSleeping)
	{
		m_flags |= e_sleepFlag;
	}

	m_world = world;

	m_xf.position = bd->position;
	m_xf.R.Set(bd->angle);

	m_sweep.localCenter.SetZero();
	m_sweep.t0 = 0.0f; // PS3 ELF body constructor 0x156910
	m_sweep.a0 = m_sweep.a = bd->angle;
	// PS3 ELF 0x156a28: centers copy the position directly (no rotated zero offset).
	m_sweep.c0 = m_sweep.c = m_xf.position;

	m_jointList = NULL;
	m_contactList = NULL;
	m_prev = NULL;
	m_next = NULL;

	m_linearVelocity = bd->linearVelocity;
	m_angularVelocity = bd->angularVelocity;

	m_linearDamping = bd->linearDamping;
	m_angularDamping = bd->angularDamping;

	m_force.Set(0.0f, 0.0f);
	m_torque = 0.0f;

	m_sleepTime = 0.0f;

	m_mass = 0.0f;
	m_invMass = 0.0f;
	m_I = 0.0f;
	m_invI = 0.0f;

	m_type = e_staticType;

	m_userData = bd->userData;

	m_fixtureList = NULL;
	m_fixtureCount = 0;
}

b2Body::~b2Body()
{
	// shapes and joints are destroyed in b2World::Destroy
}

b2Fixture* b2Body::CreateFixture(const b2FixtureDef* def)
{
	b2Assert(m_world->IsLocked() == false);
	if (m_world->IsLocked() == true)
	{
		return NULL;
	}

	b2BlockAllocator* allocator = &m_world->m_blockAllocator;
	b2BroadPhase* broadPhase = &m_world->m_contactManager.m_broadPhase;

	void* mem = allocator->Allocate(sizeof(b2Fixture));
	b2Fixture* fixture = new (mem) b2Fixture;
	fixture->Create(allocator, broadPhase, this, m_xf, def);

	fixture->m_next = NULL;
	if (m_fixtureList)
	{
		b2Fixture* last = m_fixtureList;
		while (last->m_next)
		{
			last = last->m_next;
		}
		last->m_next = fixture;
	}
	else
	{
		m_fixtureList = fixture;
	}
	++m_fixtureCount;

	fixture->m_body = this;

	bool needMassUpdate = fixture->m_massData.mass > 0.0f || fixture->m_massData.I > 0.0f;

	// Adjust mass properties if needed.
	if (needMassUpdate)
	{
		ResetMass();
	}

	// Let the world know we have a new fixture. This will cause new contacts
	// to be created at the beginning of the next time step.
	m_world->m_flags |= b2World::e_newFixture;

	return fixture;
}

b2Fixture* b2Body::CreateFixture(const b2Shape* shape, float32 density)
{
	b2FixtureDef def;
	def.shape = shape;
	def.density = density;

	return CreateFixture(&def);
}

void b2Body::DestroyFixture(b2Fixture* fixture)
{
	b2Assert(m_world->IsLocked() == false);
	if (m_world->IsLocked() == true)
	{
		return;
	}

	b2Assert(fixture->m_body == this);

	// Remove the fixture from this body's singly linked list.
	b2Assert(m_fixtureCount > 0);
	b2Fixture** node = &m_fixtureList;
	bool found = false;
	while (*node != NULL)
	{
		if (*node == fixture)
		{
			*node = fixture->m_next;
			found = true;
			break;
		}

		node = &(*node)->m_next;
	}

	// You tried to remove a shape that is not attached to this body.
	b2Assert(found);

	// Destroy any contacts associated with the fixture.
	b2ContactEdge* edge = m_contactList;
	while (edge)
	{
		b2Contact* c = edge->contact;
		edge = edge->next;

		b2Fixture* fixtureA = c->GetFixtureA();
		b2Fixture* fixtureB = c->GetFixtureB();

		if (fixture == fixtureA || fixture == fixtureB)
		{
			// This destroys the contact and removes it from
			// this body's contact list.
			m_world->m_contactManager.Destroy(c);
		}
	}

	bool needMassUpdate = fixture->m_massData.mass > 0.0f || fixture->m_massData.I > 0.0f;

	b2BlockAllocator* allocator = &m_world->m_blockAllocator;
	b2BroadPhase* broadPhase = &m_world->m_contactManager.m_broadPhase;

	fixture->Destroy(allocator, broadPhase);
	fixture->m_body = NULL;
	fixture->m_next = NULL;
	fixture->~b2Fixture();
	allocator->Free(fixture, sizeof(b2Fixture));

	--m_fixtureCount;

	// Adjust mass properties if needed.
	if (needMassUpdate)
	{
		ResetMass();
	}
}

void b2Body::ResetMass()
{
	// Compute mass data from shapes. Each shape has its own density.
	m_mass = 0.0f;
	m_invMass = 0.0f;
	m_I = 0.0f;
	m_invI = 0.0f;

	b2Vec2 center = b2Vec2_zero;
	for (b2Fixture* f = m_fixtureList; f; f = f->m_next)
	{
		const b2MassData& massData = f->GetMassData();
		m_mass += massData.mass;
		center.x = std::fmaf(massData.mass, massData.center.x, center.x);
		center.y = std::fmaf(massData.mass, massData.center.y, center.y);
		m_I += massData.I;
	}

	// Compute center of mass.
	// PS3 ELF 0x156110: skipped only for mass <= 0, so NaN mass still divides.
	if (!(m_mass <= 0.0f))
	{
		m_invMass = 1.0f / m_mass;
		center *= m_invMass;
	}

	if (m_I > 0.0f && (m_flags & e_fixedRotationFlag) == 0)
	{
		// Center the inertia about the center of mass.
		float32 dot = std::fmaf(center.x, center.x, b2PpuRound(center.y * center.y));
		m_I = b2PpuFnms(m_mass, dot, m_I);
		m_invI = 1.0f / m_I;
	}
	else
	{
		m_I = 0.0f;
		m_invI = 0.0f;
	}

	UpdateMassCenter(center);

	// Determine the new body type.
	int16 oldType = m_type;
	if (m_invMass == 0.0f && m_invI == 0.0f)
	{
		m_type = e_staticType;
	}
	else
	{
		m_type = e_dynamicType;
	}

	// If the body type changed, we need to flag contacts for filtering.
	if (oldType != m_type)
	{
		m_world->ReorderBody(this);
		for (b2ContactEdge* ce = m_contactList; ce; ce = ce->next)
		{
			ce->contact->FlagForFiltering();
		}
	}
}

// PS3 ELF 0x156174 / 0x156800: move the sweep center and adjust linear velocity.
void b2Body::UpdateMassCenter(const b2Vec2& center)
{
	b2Vec2 oldCenter = m_sweep.c;
	m_sweep.localCenter = center;
	b2Vec2 c;
	c.x = std::fmaf(m_xf.R.col2.x, center.y, std::fmaf(m_xf.R.col1.x, center.x, m_xf.position.x));
	c.y = std::fmaf(m_xf.R.col2.y, center.y, std::fmaf(m_xf.R.col1.y, center.x, m_xf.position.y));
	m_sweep.c0 = m_sweep.c = c;

	float32 w = m_angularVelocity;
	float32 vxDelta = -b2PpuRound((c.y - oldCenter.y) * w);
	m_linearVelocity.y = std::fmaf(c.x - oldCenter.x, w, m_linearVelocity.y);
	m_linearVelocity.x = m_linearVelocity.x + vxDelta;
}

// TODO_ERIN adjust linear velocity and torque to account for movement of center.
void b2Body::SetMassData(const b2MassData* massData)
{
	b2Assert(m_world->IsLocked() == false);
	if (m_world->IsLocked() == true)
	{
		return;
	}

	m_invMass = 0.0f;
	m_I = 0.0f;
	m_invI = 0.0f;

	m_mass = massData->mass;

	// PS3 ELF 0x156720: NaN mass/inertia pass these tests.
	if (!(m_mass <= 0.0f))
	{
		m_invMass = 1.0f / m_mass;
	}

	if (!(massData->I <= 0.0f) && (m_flags & b2Body::e_fixedRotationFlag) == 0)
	{
		const b2Vec2& center = massData->center;
		float32 dot = std::fmaf(center.x, center.x, b2PpuRound(center.y * center.y));
		m_I = b2PpuFnms(m_mass, dot, massData->I);
		m_invI = 1.0f / m_I;
	}

	UpdateMassCenter(massData->center);

	int16 oldType = m_type;
	if (m_invMass == 0.0f && m_invI == 0.0f)
	{
		m_type = e_staticType;
		m_angularVelocity = 0.0f;
		m_linearVelocity.SetZero();
	}
	else
	{
		m_type = e_dynamicType;
	}

	// If the body type changed, we need to flag contacts for filtering.
	if (oldType != m_type)
	{
		m_world->ReorderBody(this);
		for (b2ContactEdge* ce = m_contactList; ce; ce = ce->next)
		{
			ce->contact->FlagForFiltering();
		}
	}
}

bool b2Body::IsConnected(const b2Body* other) const
{
	for (b2JointEdge* jn = m_jointList; jn; jn = jn->next)
	{
		if (jn->other == other)
		{
			return jn->joint->m_collideConnected == false;
		}
	}

	return false;
}

void b2Body::SetTransform(const b2Vec2& position, float32 angle)
{
	b2Assert(m_world->IsLocked() == false);
	if (m_world->IsLocked() == true)
	{
		return;
	}

	m_xf.R.Set(angle);
	m_xf.position = position;

	const b2Vec2& lc = m_sweep.localCenter;
	b2Vec2 c;
	c.x = std::fmaf(m_xf.R.col2.x, lc.y, std::fmaf(m_xf.R.col1.x, lc.x, m_xf.position.x));
	c.y = std::fmaf(m_xf.R.col2.y, lc.y, std::fmaf(m_xf.R.col1.y, lc.x, m_xf.position.y));
	m_sweep.c0 = m_sweep.c = c;
	m_sweep.a0 = m_sweep.a = angle;

	// PS3 ELF 0x1565a0 uses the one-transform fixture sync 0x157810.
	b2BroadPhase* broadPhase = &m_world->m_contactManager.m_broadPhase;
	for (b2Fixture* f = m_fixtureList; f; f = f->m_next)
	{
		f->Synchronize(broadPhase, m_xf);
	}

	m_world->m_contactManager.FindNewContacts();
}

void b2Body::SynchronizeFixtures()
{
	b2Transform xf1;
	xf1.R.Set(m_sweep.a0);
	// PS3 ELF 0x156af4: same rounded sine products as SynchronizeTransform.
	const float32 c = xf1.R.col1.x, s = xf1.R.col1.y;
	const b2Vec2& lc = m_sweep.localCenter;
	xf1.position.x = m_sweep.c0.x - std::fmaf(c, lc.x, -b2PpuRound(s * lc.y));
	xf1.position.y = m_sweep.c0.y - std::fmaf(s, lc.x, b2PpuRound(c * lc.y));

	b2BroadPhase* broadPhase = &m_world->m_contactManager.m_broadPhase;
	for (b2Fixture* f = m_fixtureList; f; f = f->m_next)
	{
		f->Synchronize(broadPhase, xf1, m_xf);
	}
}
