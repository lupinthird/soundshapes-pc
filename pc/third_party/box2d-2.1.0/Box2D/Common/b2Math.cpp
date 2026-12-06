/*
* Copyright (c) 2007-2009 Erin Catto http://www.gphysics.com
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

#include <Box2D/Common/b2Math.h>

const b2Vec2 b2Vec2_zero(0.0f, 0.0f);
const b2Mat22 b2Mat22_identity(1.0f, 0.0f, 0.0f, 1.0f);
const b2Transform b2XForm_identity(b2Vec2_zero, b2Mat22_identity);

namespace
{

b2Vec3 ppuCross(const b2Vec3& a, const b2Vec3& b)
{
	b2Vec3 result;
	result.x = b2PpuFms(a.y, b.z, b2PpuRound(a.z * b.y));
	result.y = b2PpuFms(a.z, b.x, b2PpuRound(a.x * b.z));
	result.z = b2PpuFms(a.x, b.y, b2PpuRound(a.y * b.x));
	return result;
}

float32 ppuDot(const b2Vec3& a, const b2Vec3& b)
{
	float32 result = b2PpuFma(a.x, b.x, b2PpuRound(a.z * b.z));
	return b2PpuFma(a.y, b.y, result);
}

}

/// Solve A * x = b, where b is a column vector. This is more efficient
/// than computing the inverse in one-shot cases.
b2Vec3 b2Mat33::Solve33(const b2Vec3& b) const
{
	const b2Vec3 cross23 = ppuCross(col2, col3);
	float32 det = ppuDot(col1, cross23);
	if (det != 0.0f)
	{
		det = 1.0f / det;
	}
	b2Vec3 x;
	x.x = det * ppuDot(b, cross23);
	x.y = det * ppuDot(col1, ppuCross(b, col3));
	x.z = det * ppuDot(col1, ppuCross(col2, b));
	return x;
}

/// Solve A * x = b, where b is a column vector. This is more efficient
/// than computing the inverse in one-shot cases.
b2Vec2 b2Mat33::Solve22(const b2Vec2& b) const
{
	float32 a11 = col1.x, a12 = col2.x, a21 = col1.y, a22 = col2.y;
	float32 det = b2PpuFms(a11, a22, b2PpuRound(a12 * a21));
	if (det != 0.0f)
	{
		det = 1.0f / det;
	}
	b2Vec2 x;
	x.x = det * b2PpuFms(a22, b.x, b2PpuRound(a12 * b.y));
	x.y = det * b2PpuFms(a11, b.y, b2PpuRound(a21 * b.x));
	return x;
}
