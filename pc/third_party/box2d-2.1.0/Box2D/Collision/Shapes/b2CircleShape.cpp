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

#include <Box2D/Collision/Shapes/b2CircleShape.h>
#include <new>

b2Shape* b2CircleShape::Clone(b2BlockAllocator* allocator) const
{
	void* mem = allocator->Allocate(sizeof(b2CircleShape));
	b2CircleShape* clone = new (mem) b2CircleShape;
	*clone = *this;
	return clone;
}

// PS3 ELF 0x153800: R * m_p rounds the col2 product before fusing col1.
static inline b2Vec2 b2PpuCircleCenter(const b2Transform& transform, const b2Vec2& p)
{
	const b2Mat22& R = transform.R;
	b2Vec2 offset;
	offset.x = std::fmaf(R.col1.x, p.x, b2PpuRound(R.col2.x * p.y));
	offset.y = std::fmaf(R.col1.y, p.x, b2PpuRound(R.col2.y * p.y));
	return b2Vec2(transform.position.x + offset.x, transform.position.y + offset.y);
}

bool b2CircleShape::TestPoint(const b2Transform& transform, const b2Vec2& p) const
{
	b2Vec2 center = b2PpuCircleCenter(transform, m_p);
	b2Vec2 d = p - center;
	float32 distSqr = std::fmaf(d.x, d.x, b2PpuRound(d.y * d.y));
	// PS3 ELF 0x153854: NaN distances count as inside.
	return !(distSqr > m_radius * m_radius);
}

// Collision Detection in Interactive 3D Environments by Gino van den Bergen
// From Section 3.1.2
// x = s + a * r
// norm(x) = radius
void b2CircleShape::RayCast(b2RayCastOutput* output, const b2RayCastInput& input, const b2Transform& transform) const
{
	b2Vec2 position = b2PpuCircleCenter(transform, m_p);
	b2Vec2 r = input.p2 - input.p1;
	b2Vec2 s = input.p1 - position;
	float32 rr = std::fmaf(r.x, r.x, b2PpuRound(r.y * r.y));
	float32 ss = std::fmaf(s.x, s.x, b2PpuRound(s.y * s.y));
	float32 c = std::fmaf(r.x, s.x, b2PpuRound(r.y * s.y));
	float32 b = b2PpuFnms(m_radius, m_radius, ss);
	float32 sigma = b2PpuFms(c, c, b2PpuRound(b * rr));

	// PS3 ELF 0x153918: a start inside the circle (or NaN) reports hit word 2
	// with zero normal/fraction; every retail consumer treats it as a hit.
	if (!(b >= 0.0f))
	{
		output->normal.SetZero();
		output->fraction = 0.0f;
		output->hit = true;
		return;
	}

	// Check for negative discriminant and short segment.
	if (sigma < 0.0f || !(rr >= B2_FLT_EPSILON))
	{
		output->hit = false;
		return;
	}

	// Find the point of intersection of the line with the circle.
	float32 a = -(c + std::sqrt(sigma));

	// Is the intersection point on the segment?
	if (a < 0.0f || a > input.maxFraction * rr)
	{
		output->hit = false;
		return;
	}

	a /= rr;
	output->hit = true;
	output->normal.x = std::fmaf(a, r.x, s.x);
	output->normal.y = std::fmaf(a, r.y, s.y);
	output->fraction = a;
	output->normal.Normalize();
}

void b2CircleShape::ComputeAABB(b2AABB* aabb, const b2Transform& transform) const
{
	b2Vec2 p = b2PpuCircleCenter(transform, m_p);
	aabb->lowerBound.Set(p.x - m_radius, p.y - m_radius);
	aabb->upperBound.Set(p.x + m_radius, p.y + m_radius);
}

void b2CircleShape::ComputeMass(b2MassData* massData, float32 density) const
{
	massData->mass = b2PpuRound(b2PpuRound(density * b2_pi) * m_radius) * m_radius;
	massData->center = m_p;

	// inertia about the local origin
	// PS3 ELF 0x153ac8: mass * fma(0.5r, r, dot(p, p)).
	float32 dot = std::fmaf(m_p.x, m_p.x, b2PpuRound(m_p.y * m_p.y));
	massData->I = massData->mass * std::fmaf(m_radius * 0.5f, m_radius, dot);
}
