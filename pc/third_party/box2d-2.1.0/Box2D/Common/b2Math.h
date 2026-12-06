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

#ifndef B2_MATH_H
#define B2_MATH_H

#include <Box2D/Common/b2Settings.h>

#include <cmath>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

/// This function is used to ensure that a floating point number is
/// not a NaN or infinity.
inline bool b2IsValid(float32 x)
{
	if (x != x)
	{
		// NaN.
		return false;
	}

	float32 infinity = std::numeric_limits<float32>::infinity();
	return -infinity < x && x < infinity;
}

/// This is a approximate yet fast inverse square-root.
inline float32 b2InvSqrt(float32 x)
{
	union
	{
		float32 x;
		int32 i;
	} convert;

	convert.x = x;
	float32 xhalf = 0.5f * x;
	convert.i = 0x5f3759df - (convert.i >> 1);
	x = convert.x;
	x = x * (1.5f - xhalf * x * x);
	return x;
}

#define	b2Sqrt(x)	sqrtf(x)
#define	b2Atan2(y, x)	atan2f(y, x)

/// PPU single-precision fused multiply-add (fmadds a*c+b) as executed by
/// RPCS3 with accurate DFMA: a double fma rounded to single.
inline float32 b2PpuFma(float32 a, float32 c, float32 b)
{
	return static_cast<float32>(std::fma(static_cast<double>(a), static_cast<double>(c), static_cast<double>(b)));
}

/// Rounds to single precision and blocks FMA contraction through this value.
/// GCC 4.1 for the PPU leaves sums of negated products unfused, e.g.
/// b2MulT(R, -v) and b2Cross(e, -w); ports of those sites use this barrier.
inline float32 b2PpuRound(float32 x)
{
#if defined(__GNUC__) && (defined(__x86_64__) || (defined(__i386__) && defined(__SSE_MATH__)))
	__asm__("" : "+x"(x));
#elif defined(__GNUC__) && defined(__aarch64__)
	__asm__("" : "+w"(x));
#else
	volatile float32 v = x;
	x = v;
#endif
	return x;
}

/// PPU fsel: (a >= 0) ? ge : lt, selecting lt when a is NaN.
inline float32 b2PpuSel(float32 a, float32 ge, float32 lt)
{
	return a >= 0.0f ? ge : lt;
}

/// PPU fmsubs: a*c - b with a single rounding.
inline float32 b2PpuFms(float32 a, float32 c, float32 b)
{
	return std::fmaf(a, c, -b);
}

/// PPU fnmsubs: -(a*c - b), i.e. b - a*c with an exact zero becoming -0.
inline float32 b2PpuFnms(float32 a, float32 c, float32 b)
{
	return -std::fmaf(a, c, -b);
}

/// PPU fnmadds: -(a*c + b).
inline float32 b2PpuFnma(float32 a, float32 c, float32 b)
{
	return -std::fmaf(a, c, b);
}

/// b2Clamp(a, lo, hi) as compiled for the PPU: fsel on a - hi, then on m - lo.
/// A NaN input yields lo.
inline float32 b2PpuClamp(float32 a, float32 lo, float32 hi)
{
	float32 m = static_cast<double>(a) - hi >= 0.0 ? hi : a;
	return static_cast<double>(m) - lo >= 0.0 ? m : lo;
}

/// b2Clamp(a, 0, 1) as compiled for the PPU (two fsels): NaN gives 0.
inline float32 b2PpuClamp01(float32 a)
{
	float32 m = b2PpuSel(a - 1.0f, 1.0f, a);
	return b2PpuSel(m, m, 0.0f);
}

/// Cell PPU frsqrte estimate (RPCS3 ppu_frsqrte_lut) for positive normals.
inline double b2PpuRsqrte(double b)
{
	static const uint32_t mantissas[16] =
	{
		0x000f1000u, 0x000d8000u, 0x000c0000u, 0x000a8000u,
		0x00098000u, 0x00088000u, 0x00080000u, 0x00070000u,
		0x00060000u, 0x0004c000u, 0x0003c000u, 0x00030000u,
		0x00020000u, 0x00018000u, 0x00010000u, 0x00008000u,
	};
	uint64_t bits;
	std::memcpy(&bits, &b, sizeof bits);
	const uint64_t i = bits >> 49;
	const uint64_t expv = (i >> 3) & 0x7ff;
	if ((i >> 14) != 0 || expv == 0 || expv == 0x7ff)
	{
		return 1.0 / std::sqrt(b);
	}
	const uint32_t exp = static_cast<uint32_t>(0x3fe00000ull - (((expv + 0x1c01) >> 1) << 20));
	const uint64_t out = static_cast<uint64_t>(mantissas[8 ^ (i & 0xf)] | exp) << 32;
	double result;
	std::memcpy(&result, &out, sizeof result);
	return result;
}

/// GCC 4.1.1 PPU fast-math 1/sqrt(x): frsqrte then three Newton steps
/// y += (1 - x*y*y) * (0.5*y), each fused and rounded to single.
inline float32 b2PpuRsqrt(float32 x)
{
	double y = b2PpuRsqrte(x);
	for (int32 step = 0; step < 3; ++step)
	{
		const float32 t = static_cast<float32>(static_cast<double>(x) * y);
		const float32 h = static_cast<float32>(y * 0.5);
		const float32 e = static_cast<float32>(-std::fma(static_cast<double>(t), y, -1.0));
		y = static_cast<float32>(std::fma(static_cast<double>(e), static_cast<double>(h), y));
	}
	return static_cast<float32>(y);
}

/// PS3 libm _Sinx (ELF 0x1dd1ac), behind every Box2D cosf/sinf: quadrant
/// offset 0 is sinf, 1 is cosf. Arguments beyond +/-40.7 are first reduced
/// with fmodf by the single-precision 2*pi; Cody-Waite pi/2 reduction and
/// the minimax polynomials then use fused PPU multiply-adds.
inline float32 b2PpuSinCos(float32 x, uint32_t qoff)
{
	auto bitsToFloat = [](uint32_t bits)
	{
		float32 value;
		std::memcpy(&value, &bits, sizeof value);
		return value;
	};
	uint32_t bits;
	std::memcpy(&bits, &x, sizeof bits);
	const uint32_t magnitude = bits & 0x7fffffffu;
	if (magnitude >= 0x7f800000u)
	{
		return magnitude == 0x7f800000u ? bitsToFloat(0x7fc00000u) : x;
	}
	if (magnitude == 0)
	{
		return qoff != 0 ? 1.0f : x;
	}
	if (static_cast<double>(x) < -40.7 || static_cast<double>(x) > 40.7)
	{
		x = std::fmod(x, bitsToFloat(0x40c90fdbu));
	}
	const float32 g = x * bitsToFloat(0x3f22f983u);
	const int32 quadrant = static_cast<int32>(g > 0.0f ? g + 0.5f : g - 0.5f);
	const uint32_t q = (static_cast<uint32_t>(quadrant) & 3u) + qoff;
	const float32 n = static_cast<float32>(quadrant);
	float32 r = b2PpuFma(n, bitsToFloat(0xbfc90fdau), x);
	r = b2PpuFma(n, bitsToFloat(0xb3a22169u), r);
	const float32 epsilon = bitsToFloat(0x39800000u);
	if (-epsilon < r && r < epsilon)
	{
		if (q & 1u)
		{
			r = 1.0f;
		}
	}
	else
	{
		const float32 w = r * r;
		if (q & 1u)
		{
			float32 p = b2PpuFma(w, bitsToFloat(0xbab24993u), bitsToFloat(0x3d2aa036u));
			p = b2PpuFma(w, p, -bitsToFloat(0x3effffdfu));
			r = b2PpuFma(w, p, 1.0f);
		}
		else
		{
			const float32 t = r * w;
			float32 p = b2PpuFma(w, bitsToFloat(0xb94c8c6eu), bitsToFloat(0x3c088342u));
			p = b2PpuFma(w, p, -bitsToFloat(0x3e2aaaa1u));
			r = b2PpuFma(t, p, r);
		}
	}
	return (q & 2u) ? -r : r;
}

inline float32 b2Abs(float32 a)
{
	return a > 0.0f ? a : -a;
}

/// A 2D column vector.
struct b2Vec2
{
	/// Default constructor does nothing (for performance).
	b2Vec2() {}

	/// Construct using coordinates.
	b2Vec2(float32 x, float32 y) : x(x), y(y) {}

	/// Set this vector to all zeros.
	void SetZero() { x = 0.0f; y = 0.0f; }

	/// Set this vector to some specified coordinates.
	void Set(float32 x_, float32 y_) { x = x_; y = y_; }

	/// Negate this vector.
	b2Vec2 operator -() const { b2Vec2 v; v.Set(-x, -y); return v; }
	
	/// Read from and indexed element.
	float32 operator () (int32 i) const
	{
		return (&x)[i];
	}

	/// Write to an indexed element.
	float32& operator () (int32 i)
	{
		return (&x)[i];
	}

	/// Add a vector to this vector.
	void operator += (const b2Vec2& v)
	{
		x += v.x; y += v.y;
	}
	
	/// Subtract a vector from this vector.
	void operator -= (const b2Vec2& v)
	{
		x -= v.x; y -= v.y;
	}

	/// Multiply this vector by a scalar.
	void operator *= (float32 a)
	{
		x *= a; y *= a;
	}

	/// Get the length of this vector (the norm).
	float32 Length() const
	{
		return b2Sqrt(x * x + y * y);
	}

	/// Get the length squared. For performance, use this instead of
	/// b2Vec2::Length (if possible).
	float32 LengthSquared() const
	{
		return x * x + y * y;
	}

	/// Convert this vector into a unit vector. Returns the length.
	/// PS3: GCC 4.1.1 fast-math emits fsqrts for the epsilon test but scales
	/// by frsqrte refined with three fused Newton steps (ELF 0x154150 and
	/// all 21 other Box2D sites), not by 1/length.
	float32 Normalize()
	{
		float32 lengthSquared = b2PpuFma(x, x, y * y);
		float32 length = std::sqrt(lengthSquared);
		if (length < B2_FLT_EPSILON)
		{
			return 0.0f;
		}
		float32 invLength = b2PpuRsqrt(lengthSquared);
		x *= invLength;
		y *= invLength;

		return length;
	}

	/// Does this vector contain finite coordinates?
	bool IsValid() const
	{
		return b2IsValid(x) && b2IsValid(y);
	}

	float32 x, y;
};

/// A 2D column vector with 3 elements.
struct b2Vec3
{
	/// Default constructor does nothing (for performance).
	b2Vec3() {}

	/// Construct using coordinates.
	b2Vec3(float32 x, float32 y, float32 z) : x(x), y(y), z(z) {}

	/// Set this vector to all zeros.
	void SetZero() { x = 0.0f; y = 0.0f; z = 0.0f; }

	/// Set this vector to some specified coordinates.
	void Set(float32 x_, float32 y_, float32 z_) { x = x_; y = y_; z = z_; }

	/// Negate this vector.
	b2Vec3 operator -() const { b2Vec3 v; v.Set(-x, -y, -z); return v; }

	/// Add a vector to this vector.
	void operator += (const b2Vec3& v)
	{
		x += v.x; y += v.y; z += v.z;
	}

	/// Subtract a vector from this vector.
	void operator -= (const b2Vec3& v)
	{
		x -= v.x; y -= v.y; z -= v.z;
	}

	/// Multiply this vector by a scalar.
	void operator *= (float32 s)
	{
		x *= s; y *= s; z *= s;
	}

	float32 x, y, z;
};

/// A 2-by-2 matrix. Stored in column-major order.
struct b2Mat22
{
	/// The default constructor does nothing (for performance).
	b2Mat22() {}

	/// Construct this matrix using columns.
	b2Mat22(const b2Vec2& c1, const b2Vec2& c2)
	{
		col1 = c1;
		col2 = c2;
	}

	/// Construct this matrix using scalars.
	b2Mat22(float32 a11, float32 a12, float32 a21, float32 a22)
	{
		col1.x = a11; col1.y = a21;
		col2.x = a12; col2.y = a22;
	}

	/// Construct this matrix using an angle. This matrix becomes
	/// an orthonormal rotation matrix.
	explicit b2Mat22(float32 angle)
	{
		// TODO_ERIN compute sin+cos together.
		float32 c = b2PpuSinCos(angle, 1), s = b2PpuSinCos(angle, 0);
		col1.x = c; col2.x = -s;
		col1.y = s; col2.y = c;
	}

	/// Initialize this matrix using columns.
	void Set(const b2Vec2& c1, const b2Vec2& c2)
	{
		col1 = c1;
		col2 = c2;
	}

	/// Initialize this matrix using an angle. This matrix becomes
	/// an orthonormal rotation matrix.
	void Set(float32 angle)
	{
		float32 c = b2PpuSinCos(angle, 1), s = b2PpuSinCos(angle, 0);
		col1.x = c; col2.x = -s;
		col1.y = s; col2.y = c;
	}

	/// Set this to the identity matrix.
	void SetIdentity()
	{
		col1.x = 1.0f; col2.x = 0.0f;
		col1.y = 0.0f; col2.y = 1.0f;
	}

	/// Set this matrix to all zeros.
	void SetZero()
	{
		col1.x = 0.0f; col2.x = 0.0f;
		col1.y = 0.0f; col2.y = 0.0f;
	}

	/// Extract the angle from this matrix (assumed to be
	/// a rotation matrix).
	float32 GetAngle() const
	{
		return b2Atan2(col1.y, col1.x);
	}

	b2Mat22 GetInverse() const
	{
		float32 a = col1.x, b = col2.x, c = col1.y, d = col2.y;
		b2Mat22 B;
		float32 det = a * d - b * c;
		if (det != 0.0f)
		{
			det = 1.0f / det;
		}
		B.col1.x =  det * d;	B.col2.x = -det * b;
		B.col1.y = -det * c;	B.col2.y =  det * a;
		return B;
	}

	/// Solve A * x = b, where b is a column vector. This is more efficient
	/// than computing the inverse in one-shot cases.
	b2Vec2 Solve(const b2Vec2& b) const
	{
		float32 a11 = col1.x, a12 = col2.x, a21 = col1.y, a22 = col2.y;
		float32 det = a11 * a22 - a12 * a21;
		if (det != 0.0f)
		{
			det = 1.0f / det;
		}
		b2Vec2 x;
		x.x = det * (a22 * b.x - a12 * b.y);
		x.y = det * (a11 * b.y - a21 * b.x);
		return x;
	}

	b2Vec2 col1, col2;
};

/// A 3-by-3 matrix. Stored in column-major order.
struct b2Mat33
{
	/// The default constructor does nothing (for performance).
	b2Mat33() {}

	/// Construct this matrix using columns.
	b2Mat33(const b2Vec3& c1, const b2Vec3& c2, const b2Vec3& c3)
	{
		col1 = c1;
		col2 = c2;
		col3 = c3;
	}

	/// Set this matrix to all zeros.
	void SetZero()
	{
		col1.SetZero();
		col2.SetZero();
		col3.SetZero();
	}

	/// Solve A * x = b, where b is a column vector. This is more efficient
	/// than computing the inverse in one-shot cases.
	b2Vec3 Solve33(const b2Vec3& b) const;

	/// Solve A * x = b, where b is a column vector. This is more efficient
	/// than computing the inverse in one-shot cases. Solve only the upper
	/// 2-by-2 matrix equation.
	b2Vec2 Solve22(const b2Vec2& b) const;

	b2Vec3 col1, col2, col3;
};

/// A transform contains translation and rotation. It is used to represent
/// the position and orientation of rigid frames.
struct b2Transform
{
	/// The default constructor does nothing (for performance).
	b2Transform() {}

	/// Initialize using a position vector and a rotation matrix.
	b2Transform(const b2Vec2& position, const b2Mat22& R) : position(position), R(R) {}

	/// Set this to the identity transform.
	void SetIdentity()
	{
		position.SetZero();
		R.SetIdentity();
	}

	/// Set this based on the position and angle.
	void Set(const b2Vec2& p, float32 angle)
	{
		position = p;
		R.Set(angle);
	}

	/// Calculate the angle that the rotation matrix represents.
	float32 GetAngle() const
	{
		return b2Atan2(R.col1.y, R.col1.x);
	}

	b2Vec2 position;
	b2Mat22 R;
};

/// This describes the motion of a body/shape for TOI computation.
/// Shapes are defined with respect to the body origin, which may
/// no coincide with the center of mass. However, to support dynamics
/// we must interpolate the center of mass position.
struct b2Sweep
{
	/// Get the interpolated transform at a specific time.
	/// @param alpha is a factor in [0,1], where 0 indicates t0.
	void GetTransform(b2Transform* xf, float32 alpha) const;

	/// Advance the sweep forward, yielding a new initial state.
	/// @param t the new initial time.
	void Advance(float32 t);

	b2Vec2 localCenter;	///< local center of mass position
	b2Vec2 c0, c;		///< center world positions
	float32 a0, a;		///< world angles
	float32 t0;			///< time interval = [t0,1], where t0 is in [0,1]
};


extern const b2Vec2 b2Vec2_zero;
extern const b2Mat22 b2Mat22_identity;
extern const b2Transform b2XForm_identity;

/// Perform the dot product on two vectors.
inline float32 b2Dot(const b2Vec2& a, const b2Vec2& b)
{
	return a.x * b.x + a.y * b.y;
}

/// Perform the cross product on two vectors. In 2D this produces a scalar.
inline float32 b2Cross(const b2Vec2& a, const b2Vec2& b)
{
	return a.x * b.y - a.y * b.x;
}

/// Perform the cross product on a vector and a scalar. In 2D this produces
/// a vector.
inline b2Vec2 b2Cross(const b2Vec2& a, float32 s)
{
	return b2Vec2(s * a.y, -s * a.x);
}

/// Perform the cross product on a scalar and a vector. In 2D this produces
/// a vector.
inline b2Vec2 b2Cross(float32 s, const b2Vec2& a)
{
	return b2Vec2(-s * a.y, s * a.x);
}

/// Multiply a matrix times a vector. If a rotation matrix is provided,
/// then this transforms the vector from one frame to another.
inline b2Vec2 b2Mul(const b2Mat22& A, const b2Vec2& v)
{
	return b2Vec2(A.col1.x * v.x + A.col2.x * v.y, A.col1.y * v.x + A.col2.y * v.y);
}

/// Multiply a matrix transpose times a vector. If a rotation matrix is provided,
/// then this transforms the vector from one frame to another (inverse transform).
inline b2Vec2 b2MulT(const b2Mat22& A, const b2Vec2& v)
{
	return b2Vec2(b2Dot(v, A.col1), b2Dot(v, A.col2));
}

/// b2MulT(A, -v) as compiled for the PPU: the negated products are rounded
/// and summed without fusion (ELF b2Distance, b2SeparationFunction::Evaluate).
inline b2Vec2 b2PpuMulTNeg(const b2Mat22& A, const b2Vec2& v)
{
	return b2Vec2(b2PpuRound(-v.x * A.col1.x) + b2PpuRound(-v.y * A.col1.y),
		b2PpuRound(-v.x * A.col2.x) + b2PpuRound(-v.y * A.col2.y));
}

/// Add two vectors component-wise.
inline b2Vec2 operator + (const b2Vec2& a, const b2Vec2& b)
{
	return b2Vec2(a.x + b.x, a.y + b.y);
}

/// Subtract two vectors component-wise.
inline b2Vec2 operator - (const b2Vec2& a, const b2Vec2& b)
{
	return b2Vec2(a.x - b.x, a.y - b.y);
}

inline b2Vec2 operator * (float32 s, const b2Vec2& a)
{
	return b2Vec2(s * a.x, s * a.y);
}

inline bool operator == (const b2Vec2& a, const b2Vec2& b)
{
	return a.x == b.x && a.y == b.y;
}

inline float32 b2Distance(const b2Vec2& a, const b2Vec2& b)
{
	b2Vec2 c = a - b;
	return c.Length();
}

inline float32 b2DistanceSquared(const b2Vec2& a, const b2Vec2& b)
{
	b2Vec2 c = a - b;
	return b2Dot(c, c);
}

inline b2Vec3 operator * (float32 s, const b2Vec3& a)
{
	return b2Vec3(s * a.x, s * a.y, s * a.z);
}

/// Add two vectors component-wise.
inline b2Vec3 operator + (const b2Vec3& a, const b2Vec3& b)
{
	return b2Vec3(a.x + b.x, a.y + b.y, a.z + b.z);
}

/// Subtract two vectors component-wise.
inline b2Vec3 operator - (const b2Vec3& a, const b2Vec3& b)
{
	return b2Vec3(a.x - b.x, a.y - b.y, a.z - b.z);
}

/// Perform the dot product on two vectors.
inline float32 b2Dot(const b2Vec3& a, const b2Vec3& b)
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

/// Perform the cross product on two vectors.
inline b2Vec3 b2Cross(const b2Vec3& a, const b2Vec3& b)
{
	return b2Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

inline b2Mat22 operator + (const b2Mat22& A, const b2Mat22& B)
{
	return b2Mat22(A.col1 + B.col1, A.col2 + B.col2);
}

// A * B
inline b2Mat22 b2Mul(const b2Mat22& A, const b2Mat22& B)
{
	return b2Mat22(b2Mul(A, B.col1), b2Mul(A, B.col2));
}

// A^T * B
inline b2Mat22 b2MulT(const b2Mat22& A, const b2Mat22& B)
{
	b2Vec2 c1(b2Dot(A.col1, B.col1), b2Dot(A.col2, B.col1));
	b2Vec2 c2(b2Dot(A.col1, B.col2), b2Dot(A.col2, B.col2));
	return b2Mat22(c1, c2);
}

/// Multiply a matrix times a vector.
inline b2Vec3 b2Mul(const b2Mat33& A, const b2Vec3& v)
{
	return v.x * A.col1 + v.y * A.col2 + v.z * A.col3;
}

inline b2Vec2 b2Mul(const b2Transform& T, const b2Vec2& v)
{
	float32 x = T.position.x + T.R.col1.x * v.x + T.R.col2.x * v.y;
	float32 y = T.position.y + T.R.col1.y * v.x + T.R.col2.y * v.y;

	return b2Vec2(x, y);
}

inline b2Vec2 b2MulT(const b2Transform& T, const b2Vec2& v)
{
	return b2MulT(T.R, v - T.position);
}

inline b2Vec2 b2Abs(const b2Vec2& a)
{
	return b2Vec2(b2Abs(a.x), b2Abs(a.y));
}

inline b2Mat22 b2Abs(const b2Mat22& A)
{
	return b2Mat22(b2Abs(A.col1), b2Abs(A.col2));
}

template <typename T>
inline T b2Min(T a, T b)
{
	return a < b ? a : b;
}

inline b2Vec2 b2Min(const b2Vec2& a, const b2Vec2& b)
{
	return b2Vec2(b2Min(a.x, b.x), b2Min(a.y, b.y));
}

template <typename T>
inline T b2Max(T a, T b)
{
	return a > b ? a : b;
}

inline b2Vec2 b2Max(const b2Vec2& a, const b2Vec2& b)
{
	return b2Vec2(b2Max(a.x, b.x), b2Max(a.y, b.y));
}

template <typename T>
inline T b2Clamp(T a, T low, T high)
{
	return b2Max(low, b2Min(a, high));
}

inline b2Vec2 b2Clamp(const b2Vec2& a, const b2Vec2& low, const b2Vec2& high)
{
	return b2Max(low, b2Min(a, high));
}

template<typename T> inline void b2Swap(T& a, T& b)
{
	T tmp = a;
	a = b;
	b = tmp;
}

/// "Next Largest Power of 2
/// Given a binary integer value x, the next largest power of 2 can be computed by a SWAR algorithm
/// that recursively "folds" the upper bits into the lower bits. This process yields a bit vector with
/// the same most significant 1 as x, but all 1's below it. Adding 1 to that value yields the next
/// largest power of 2. For a 32-bit value:"
inline uint32 b2NextPowerOfTwo(uint32 x)
{
	x |= (x >> 1);
	x |= (x >> 2);
	x |= (x >> 4);
	x |= (x >> 8);
	x |= (x >> 16);
	return x + 1;
}

inline bool b2IsPowerOfTwo(uint32 x)
{
	bool result = x > 0 && (x & (x - 1)) == 0;
	return result;
}

inline void b2Sweep::GetTransform(b2Transform* xf, float32 alpha) const
{
	xf->position = (1.0f - alpha) * c0 + alpha * c;
	float32 angle = (1.0f - alpha) * a0 + alpha * a;
	xf->R.Set(angle);

	// Shift to origin
	xf->position -= b2Mul(xf->R, localCenter);
}

// PS3 ELF 0x330380 / 0x1593f8: NaN-inclusive guards, c0 = fma(1-alpha, c0, round(alpha*c)).
inline void b2Sweep::Advance(float32 t)
{
	if (!(t0 >= t))
	{
		float32 span = 1.0f - t0;
		if (!(span <= B2_FLT_EPSILON))
		{
			float32 alpha = (t - t0) / span;
			float32 beta = 1.0f - alpha;
			c0.x = b2PpuFma(beta, c0.x, b2PpuRound(alpha * c.x));
			c0.y = b2PpuFma(beta, c0.y, b2PpuRound(alpha * c.y));
			a0 = b2PpuFma(beta, a0, b2PpuRound(alpha * a));
			t0 = t;
		}
	}
}

#endif
