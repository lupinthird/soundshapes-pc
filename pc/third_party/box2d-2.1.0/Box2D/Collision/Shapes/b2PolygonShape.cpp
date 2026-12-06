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

#include <Box2D/Collision/Shapes/b2PolygonShape.h>
#include <new>

b2Shape* b2PolygonShape::Clone(b2BlockAllocator* allocator) const
{
	void* mem = allocator->Allocate(sizeof(b2PolygonShape));
	b2PolygonShape* clone = new (mem) b2PolygonShape;
	*clone = *this;
	return clone;
}

void b2PolygonShape::SetAsBox(float32 hx, float32 hy)
{
	m_vertexCount = 4;
	m_vertices.resize(m_vertexCount);
	m_normals.resize(m_vertexCount);
	m_vertices[0].Set(-hx, -hy);
	m_vertices[1].Set( hx, -hy);
	m_vertices[2].Set( hx,  hy);
	m_vertices[3].Set(-hx,  hy);
	m_normals[0].Set(0.0f, -1.0f);
	m_normals[1].Set(1.0f, 0.0f);
	m_normals[2].Set(0.0f, 1.0f);
	m_normals[3].Set(-1.0f, 0.0f);
	m_centroid.SetZero();
}

void b2PolygonShape::SetAsBox(float32 hx, float32 hy, const b2Vec2& center, float32 angle)
{
	m_vertexCount = 4;
	m_vertices.resize(m_vertexCount);
	m_normals.resize(m_vertexCount);
	m_vertices[0].Set(-hx, -hy);
	m_vertices[1].Set( hx, -hy);
	m_vertices[2].Set( hx,  hy);
	m_vertices[3].Set(-hx,  hy);
	m_normals[0].Set(0.0f, -1.0f);
	m_normals[1].Set(1.0f, 0.0f);
	m_normals[2].Set(0.0f, 1.0f);
	m_normals[3].Set(-1.0f, 0.0f);
	m_centroid = center;

	// PS3 ELF 0x154234: cos then sin through libm _Sinx, followed by the
	// compiler's fused transform order for vertices and normals.
	const float32 c = b2PpuSinCos(angle, 1);
	const float32 s = b2PpuSinCos(angle, 0);
	for (int32 i = 0; i < m_vertexCount; ++i)
	{
		const b2Vec2 v = m_vertices[i];
		const float32 ys = v.y * s;
		const float32 xc = b2PpuFma(v.x, c, center.x);
		m_vertices[i].y = b2PpuFma(v.y, c, b2PpuFma(v.x, s, center.y));
		m_vertices[i].x = xc + -ys;

		const b2Vec2 n = m_normals[i];
		const float32 nys = n.y * s;
		const float32 nyc = n.y * c;
		m_normals[i].y = b2PpuFma(n.x, s, nyc);
		m_normals[i].x = b2PpuFma(n.x, c, -nys);
	}
}

void b2PolygonShape::SetAsEdge(const b2Vec2& v1, const b2Vec2& v2)
{
	m_vertexCount = 2;
	m_vertices.resize(m_vertexCount);
	m_normals.resize(m_vertexCount);
	m_vertices[0] = v1;
	m_vertices[1] = v2;
	m_centroid = 0.5f * (v1 + v2);
	m_normals[0] = b2Cross(v2 - v1, 1.0f);
	m_normals[0].Normalize();
	m_normals[1] = -m_normals[0];
}

// PS3 ComputeCentroid (ELF 0x153f20). GCC fast-math folds the zero
// reference point and 0.5*D/3 into D/6, fuses the accumulations, and the
// assert is gone: degenerate polygons scale by the constant 2^22.
static b2Vec2 ComputeCentroid(const b2Vec2* vs, int32 count)
{
	b2Vec2 c; c.Set(0.0f, 0.0f);

	if (count == 2)
	{
		c.x = (vs[0].x + vs[1].x) * 0.5f;
		c.y = (vs[0].y + vs[1].y) * 0.5f;
		return c;
	}

	float32 area = 0.0f;
	const float32 inv6 = 0.16666667f;
	for (int32 i = 0; i < count; ++i)
	{
		const b2Vec2& p2 = vs[i];
		const b2Vec2& p3 = i + 1 < count ? vs[i+1] : vs[0];

		const float32 D = static_cast<float32>(std::fma(static_cast<double>(p2.x), static_cast<double>(p3.y),
			-static_cast<double>(p2.y * p3.x)));
		const float32 weight = D * inv6;
		area = b2PpuFma(D, 0.5f, area);
		c.x = b2PpuFma(p2.x + p3.x, weight, c.x);
		c.y = b2PpuFma(p2.y + p3.y, weight, c.y);
	}

	const float32 scale = B2_FLT_EPSILON - area >= 0.0f ? 4194304.0f : 1.0f / area;
	c.x *= scale;
	c.y *= scale;
	return c;
}

// PS3 b2PolygonShape::Set (ELF 0x154038) has no vertex-count limit and no
// edge-length or convexity asserts; zero-length edges keep an unnormalized
// normal because Normalize skips them.
void b2PolygonShape::Set(const b2Vec2* vertices, int32 count)
{
	m_vertexCount = count;
	m_vertices.resize(count > 0 ? count : 0);
	m_normals.resize(count > 0 ? count : 0);

	for (int32 i = 0; i < m_vertexCount; ++i)
	{
		m_vertices[i] = vertices[i];
	}

	for (int32 i = 0; i < m_vertexCount; ++i)
	{
		int32 i1 = i;
		int32 i2 = i + 1 < m_vertexCount ? i + 1 : 0;
		b2Vec2 edge = m_vertices[i2] - m_vertices[i1];
		m_normals[i] = b2Cross(edge, 1.0f);
		m_normals[i].Normalize();
	}

	m_centroid = ComputeCentroid(m_vertices.data(), m_vertexCount);
}

bool b2PolygonShape::TestPoint(const b2Transform& xf, const b2Vec2& p) const
{
	b2Vec2 pLocal = b2MulT(xf.R, p - xf.position);

	for (int32 i = 0; i < m_vertexCount; ++i)
	{
		float32 dot = b2Dot(m_normals[i], pLocal - m_vertices[i]);
		if (dot > 0.0f)
		{
			return false;
		}
	}

	return true;
}

void b2PolygonShape::RayCast(b2RayCastOutput* output, const b2RayCastInput& input, const b2Transform& xf) const
{
	float32 lower = 0.0f, upper = input.maxFraction;

	// Put the ray into the polygon's frame of reference.
	b2Vec2 p1 = b2MulT(xf.R, input.p1 - xf.position);
	b2Vec2 p2 = b2MulT(xf.R, input.p2 - xf.position);
	b2Vec2 d = p2 - p1;
	int32 index = -1;

	output->hit = false;

	for (int32 i = 0; i < m_vertexCount; ++i)
	{
		// p = p1 + a * d
		// dot(normal, p - v) = 0
		// dot(normal, p1 - v) + a * dot(normal, d) = 0
		float32 numerator = b2Dot(m_normals[i], m_vertices[i] - p1);
		float32 denominator = b2Dot(m_normals[i], d);

		if (denominator == 0.0f)
		{	
			if (numerator < 0.0f)
			{
				return;
			}
		}
		else
		{
			// Note: we want this predicate without division:
			// lower < numerator / denominator, where denominator < 0
			// Since denominator < 0, we have to flip the inequality:
			// lower < numerator / denominator <==> denominator * lower > numerator.
			if (denominator < 0.0f && numerator < lower * denominator)
			{
				// Increase lower.
				// The segment enters this half-space.
				lower = numerator / denominator;
				index = i;
			}
			else if (denominator > 0.0f && numerator < upper * denominator)
			{
				// Decrease upper.
				// The segment exits this half-space.
				upper = numerator / denominator;
			}
		}

		if (upper < lower)
		{
			return;
		}
	}

	b2Assert(0.0f <= lower && lower <= input.maxFraction);

	if (index >= 0)
	{
		output->hit = true;
		output->fraction = lower;
		output->normal = b2Mul(xf.R, m_normals[index]);
		return;
	}
}

void b2PolygonShape::ComputeAABB(b2AABB* aabb, const b2Transform& xf) const
{
	b2Vec2 lower = b2Mul(xf, m_vertices[0]);
	b2Vec2 upper = lower;

	for (int32 i = 1; i < m_vertexCount; ++i)
	{
		b2Vec2 v = b2Mul(xf, m_vertices[i]);
		lower = b2Min(lower, v);
		upper = b2Max(upper, v);
	}

	b2Vec2 r(m_radius, m_radius);
	aabb->lowerBound = lower - r;
	aabb->upperBound = upper + r;
}

// PS3 ComputeMass (ELF 0x154a40): the stock integrals with the zero reference
// point and 0.25/3 folded, multiply-adds fused in source order, and no area
// assert (a degenerate polygon divides by its area).
void b2PolygonShape::ComputeMass(b2MassData* massData, float32 density) const
{
	if (m_vertexCount == 2)
	{
		massData->center.x = (m_vertices[0].x + m_vertices[1].x) * 0.5f;
		massData->center.y = (m_vertices[0].y + m_vertices[1].y) * 0.5f;
		massData->mass = 0.0f;
		massData->I = 0.0f;
		return;
	}

	const float32 inv6 = 0.16666667f;
	const float32 inv12 = 0.083333336f;
	b2Vec2 center; center.Set(0.0f, 0.0f);
	float32 area = 0.0f;
	float32 I = 0.0f;

	for (int32 i = 0; i < m_vertexCount; ++i)
	{
		const b2Vec2& p2 = m_vertices[i];
		const b2Vec2& p3 = i + 1 < m_vertexCount ? m_vertices[i+1] : m_vertices[0];

		const float32 D = static_cast<float32>(std::fma(static_cast<double>(p2.x), static_cast<double>(p3.y),
			-static_cast<double>(p2.y * p3.x)));
		const float32 sumY = b2PpuFma(p3.y, p3.y, b2PpuFma(p2.y, p2.y, p2.y * p3.y));
		const float32 sumX = b2PpuFma(p3.x, p3.x, b2PpuFma(p2.x, p2.x, p2.x * p3.x));
		const float32 weight = D * inv6;
		area = b2PpuFma(D, 0.5f, area);
		center.x = b2PpuFma(p2.x + p3.x, weight, center.x);
		center.y = b2PpuFma(p2.y + p3.y, weight, center.y);
		I = b2PpuFma(D, b2PpuFma(sumX, inv12, sumY * inv12), I);
	}

	massData->mass = area * density;
	const float32 invArea = 1.0f / area;
	massData->center.x = invArea * center.x;
	massData->center.y = invArea * center.y;
	massData->I = I * density;
}
