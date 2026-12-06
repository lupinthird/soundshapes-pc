/*
* Copyright (c) 2009 Erin Catto http://www.gphysics.com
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

#ifndef B2_DYNAMIC_TREE_H
#define B2_DYNAMIC_TREE_H

#include <Box2D/Collision/b2Collision.h>

#define b2_nullNode (-1)

/// A node in the dynamic tree. The client does not interact with this directly.
struct b2DynamicTreeNode
{
	bool IsLeaf() const
	{
		return child1 == b2_nullNode;
	}

	/// This is the fattened AABB.
	b2AABB aabb;

	//int32 userData;
	void* userData;

	union
	{
		int32 parent;
		int32 next;
	};

	int32 child1;
	int32 child2;
};

/// A dynamic tree arranges data in a binary tree to accelerate
/// queries such as volume queries and ray casts. Leafs are proxies
/// with an AABB. In the tree we expand the proxy AABB by b2_fatAABBFactor
/// so that the proxy AABB is bigger than the client object. This allows the client
/// object to move by small amounts without triggering a tree update.
///
/// Nodes are pooled and relocatable, so we use node indices rather than pointers.
class b2DynamicTree
{
public:

	/// Constructing the tree initializes the node pool.
	b2DynamicTree();

	/// Destroy the tree, freeing the node pool.
	~b2DynamicTree();

	/// Create a proxy. Provide a tight fitting AABB and a userData pointer.
	int32 CreateProxy(const b2AABB& aabb, void* userData);

	/// Destroy a proxy. This asserts if the id is invalid.
	void DestroyProxy(int32 proxyId);

	/// Move a proxy with a swepted AABB. If the proxy has moved outside of its fattened AABB,
	/// then the proxy is removed from the tree and re-inserted. Otherwise
	/// the function returns immediately.
	/// @return true if the proxy was re-inserted.
	bool MoveProxy(int32 proxyId, const b2AABB& aabb1, const b2Vec2& displacement);

	/// Perform some iterations to re-balance the tree.
	void Rebalance(int32 iterations);

	/// Get proxy user data.
	/// @return the proxy user data or 0 if the id is invalid.
	void* GetUserData(int32 proxyId) const;

	/// Get the fat AABB for a proxy.
	const b2AABB& GetFatAABB(int32 proxyId) const;

	/// Compute the height of the tree.
	int32 ComputeHeight() const;

	/// Query an AABB for overlapping proxies. The callback class
	/// is called for each proxy that overlaps the supplied AABB.
	template <typename T>
	void Query(T* callback, const b2AABB& aabb) const;

	/// Ray-cast against the proxies in the tree. This relies on the callback
	/// to perform a exact ray-cast in the case were the proxy contains a shape.
	/// The callback also performs the any collision filtering. This has performance
	/// roughly equal to k * log(n), where k is the number of collisions and n is the
	/// number of proxies in the tree.
	/// @param input the ray-cast input data. The ray extends from p1 to p1 + maxFraction * (p2 - p1).
	/// @param callback a callback class that is called for each proxy that is hit by the ray.
	template <typename T>
	void RayCast(T* callback, const b2RayCastInput& input) const;

private:

	int32 AllocateNode();
	void FreeNode(int32 node);

	void InsertLeaf(int32 node);
	void RemoveLeaf(int32 node);

	int32 ComputeHeight(int32 nodeId) const;

	int32 m_root;

	b2DynamicTreeNode* m_nodes;
	int32 m_nodeCount;
	int32 m_nodeCapacity;

	int32 m_freeList;

	/// This is used incrementally traverse the tree for re-balancing.
	uint32 m_path;

	int32 m_insertionCount;
};

// PS3 ELF tree helpers (GCC 4.1.1 fsel forms; see 0x152568/0x152a70/0x15a450).
// min(a, b) = (a - b >= 0) ? b : a and max(a, b) = (b - a >= 0) ? b : a, so a
// NaN difference selects a; abs(a) = (0 - a >= 0) ? -a : a.
inline float32 b2TreePpuMin(float32 a, float32 b)
{
	return b2PpuSel(a - b, b, a);
}

inline float32 b2TreePpuMax(float32 a, float32 b)
{
	return b2PpuSel(b - a, b, a);
}

inline float32 b2TreePpuAbs(float32 a)
{
	return b2PpuSel(0.0f - a, -a, a);
}

inline void b2TreePpuCombine(b2AABB* out, const b2AABB& a, const b2AABB& b)
{
	out->lowerBound.x = b2TreePpuMin(a.lowerBound.x, b.lowerBound.x);
	out->lowerBound.y = b2TreePpuMin(a.lowerBound.y, b.lowerBound.y);
	out->upperBound.x = b2TreePpuMax(a.upperBound.x, b.upperBound.x);
	out->upperBound.y = b2TreePpuMax(a.upperBound.y, b.upperBound.y);
}

/// Ancestor containment in InsertLeaf/RemoveLeaf: the first three bounds are
/// tested as "not greater" (NaN passes), the last as "<=" (NaN fails).
inline bool b2TreePpuContains(const b2AABB& outer, const b2AABB& inner)
{
	return !(outer.lowerBound.x > inner.lowerBound.x) && !(outer.lowerBound.y > inner.lowerBound.y) &&
		!(inner.upperBound.x > outer.upperBound.x) && inner.upperBound.y <= outer.upperBound.y;
}

/// |c(aabb) - center|_1 with the center delta fused as sum*0.5 - center.
inline float32 b2TreePpuCenterNorm(const b2AABB& aabb, const b2Vec2& center)
{
	float32 dx = b2PpuFms(aabb.lowerBound.x + aabb.upperBound.x, 0.5f, center.x);
	float32 dy = b2PpuFms(aabb.lowerBound.y + aabb.upperBound.y, 0.5f, center.y);
	return b2TreePpuAbs(dx) + b2TreePpuAbs(dy);
}

inline void* b2DynamicTree::GetUserData(int32 proxyId) const
{
	b2Assert(0 <= proxyId && proxyId < m_nodeCapacity);
	return m_nodes[proxyId].userData;
}

inline const b2AABB& b2DynamicTree::GetFatAABB(int32 proxyId) const
{
	b2Assert(0 <= proxyId && proxyId < m_nodeCapacity);
	return m_nodes[proxyId].aabb;
}

template <typename T>
inline void b2DynamicTree::Query(T* callback, const b2AABB& aabb) const
{
	// PS3 ELF 0x32fb88/0x15a290: a shared static 1024-entry stack, unchecked.
	const int32 k_stackSize = 1024;
	int32 stack[k_stackSize];

	int32 count = 0;
	stack[count++] = m_root;

	while (count > 0)
	{
		int32 nodeId = stack[--count];
		if (nodeId == b2_nullNode)
		{
			continue;
		}

		const b2DynamicTreeNode* node = m_nodes + nodeId;

		if (b2TestOverlap(node->aabb, aabb))
		{
			if (node->IsLeaf())
			{
				bool proceed = callback->QueryCallback(nodeId);
				if (proceed == false)
				{
					return;
				}
			}
			else
			{
				b2Assert(count + 1 < k_stackSize);
				stack[count++] = node->child1;
				stack[count++] = node->child2;
			}
		}
	}
}

template <typename T>
inline void b2DynamicTree::RayCast(T* callback, const b2RayCastInput& input) const
{
	// PS3 ELF 0x15a450 (inlined in b2World::RayCast): a zero-length segment
	// returns without querying; fused separation axis and fsel bounds.
	b2Vec2 p1 = input.p1;
	b2Vec2 p2 = input.p2;
	b2Vec2 d = p2 - p1;
	if (b2PpuFma(d.x, d.x, d.y * d.y) <= 0.0f)
	{
		return;
	}
	b2Vec2 r = d;
	r.Normalize();

	// v is perpendicular to the segment.
	b2Vec2 v = b2Cross(1.0f, r);
	b2Vec2 abs_v(b2TreePpuAbs(v.x), b2TreePpuAbs(v.y));

	// Separating axis for segment (Gino, p80).
	// |dot(v, p1 - c)| > dot(|v|, h)

	float32 maxFraction = input.maxFraction;

	// Build a bounding box for the segment.
	b2AABB segmentAABB;
	{
		b2Vec2 t(b2PpuFma(d.x, maxFraction, p1.x), b2PpuFma(d.y, maxFraction, p1.y));
		segmentAABB.lowerBound.Set(b2TreePpuMin(p1.x, t.x), b2TreePpuMin(p1.y, t.y));
		segmentAABB.upperBound.Set(b2TreePpuMax(p1.x, t.x), b2TreePpuMax(p1.y, t.y));
	}

	const int32 k_stackSize = 1024;
	int32 stack[k_stackSize];

	int32 count = 0;
	stack[count++] = m_root;

	while (count > 0)
	{
		int32 nodeId = stack[--count];
		if (nodeId == b2_nullNode)
		{
			continue;
		}

		const b2DynamicTreeNode* node = m_nodes + nodeId;

		if (b2TestOverlap(node->aabb, segmentAABB) == false)
		{
			continue;
		}

		// Separating axis for segment (Gino, p80).
		// |dot(v, p1 - c)| > dot(|v|, h)
		const b2AABB& box = node->aabb;
		float32 dx = b2PpuFnms(box.lowerBound.x + box.upperBound.x, 0.5f, p1.x);
		float32 dy = b2PpuFnms(box.lowerBound.y + box.upperBound.y, 0.5f, p1.y);
		float32 hx = (box.upperBound.x - box.lowerBound.x) * 0.5f;
		float32 hy = (box.upperBound.y - box.lowerBound.y) * 0.5f;
		float32 dot = b2PpuFma(v.y, dy, v.x * dx);
		float32 extent = b2PpuFma(abs_v.x, hx, abs_v.y * hy);
		float32 separation = b2TreePpuAbs(dot) - extent;
		if (separation > 0.0f)
		{
			continue;
		}

		if (node->IsLeaf())
		{
			b2RayCastInput subInput;
			subInput.p1 = input.p1;
			subInput.p2 = input.p2;
			subInput.maxFraction = maxFraction;

			maxFraction = callback->RayCastCallback(subInput, nodeId);

			if (maxFraction == 0.0f)
			{
				return;
			}

			// Update segment bounding box.
			{
				b2Vec2 t(b2PpuFma(d.x, maxFraction, p1.x), b2PpuFma(d.y, maxFraction, p1.y));
				segmentAABB.lowerBound.Set(b2TreePpuMin(p1.x, t.x), b2TreePpuMin(p1.y, t.y));
				segmentAABB.upperBound.Set(b2TreePpuMax(p1.x, t.x), b2TreePpuMax(p1.y, t.y));
			}
		}
		else
		{
			b2Assert(count + 1 < k_stackSize);
			stack[count++] = node->child1;
			stack[count++] = node->child2;
		}
	}
}

#endif
