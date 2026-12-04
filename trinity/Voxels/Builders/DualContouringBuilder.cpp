// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "DualContouringBuilder.h"

namespace
{
using Mat3 = std::array<std::array<float, 3>, 3>;

constexpr float s_eigenTruncation = 0.01; // QEF eigenvalues below this fraction of the largest are dropped
constexpr int s_jacobiSweeps = 6; // cyclic Jacobi sweeps of the 3x3 QEF eigen decomposition
constexpr float s_eigenMinimum = 1e-6f; // QEF eigenvalues at or below this are dropped regardless of the largest
constexpr float s_flatMinTrace = 1e-6f; // QEFs with a smaller trace skip the flat fast path
constexpr float s_flatMargin = 0.9f; // safety factor on the flat test, leaving borderline QEFs to the full solve
constexpr int s_flatPowerIterations = 2; // power iterations for the dominant eigenvector of a flat QEF

/**
 * @brief Computes a gradient vector from a signed distance field at a given cell, using direct lookup at scale 1 or the grid's
 * interpolated sample gradients for other scales, falling back to sampled lookup for cells the grid has none for.
 * @param grid The sparse grid, whose cached sample gradients are used where it has them.
 * @param axes The block's split into bricks (SparseGrid::GetBlockAxes).
 * @param corner The cell's corner of the block, indexed as in SparseGrid::BlockCells.
 * @param field The signed distance field to query.
 * @param cell The integer cell coordinates used as the gradient sample position.
 * @param scale The sampling scale factor. A value of 1 uses direct cell gradient lookup; other values use scaled sampling.
 * @return The gradient vector at the requested position, obtained either directly or via scaled sampling.
 */
Vector3 GetGradient( const voxelUtils::SparseGrid& grid, const voxelUtils::SparseGrid::BlockAxes& axes, int32_t corner, const Tr2SignedDistanceField& field, const voxelUtils::DualGridBuilder::Int3& cell, int32_t scale )
{
	if( scale == 1 )
	{
		return field.GetGradient( cell[0], cell[1], cell[2] );
	}
	Vector3 gradient;
	if( grid.GetGradient( axes, corner, gradient ) )
	{
		return gradient;
	}
	return field.SampleGradient( Vector3( float( cell[0] ), float( cell[1] ), float( cell[2] ) ) / float( scale ) );
}

/**
 * @brief Cyclic Jacobi eigen decomposition of a symmetric 3x3 matrix.
 * @param a The symmetric 3x3 matrix to decompose. On return, a is diagonal (the eigenvalues).
 * @param v The matrix to store the eigenvectors. On return, the columns of v are the matching eigenvectors.
 */
void Eigendecompose( Mat3& a, Mat3& v )
{
	v = { { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
	for( int sweep = 0; sweep < s_jacobiSweeps; ++sweep )
	{
		for( int p = 0; p < 2; ++p )
		{
			for( int q = p + 1; q < 3; ++q )
			{
				if( std::abs( a[p][q] ) < 1e-9 )
				{
					continue;
				}
				// Rotation in the (p, q) plane zeroing a[p][q]: a = J^T a J, v = v J
				const float theta = ( a[q][q] - a[p][p] ) / ( 2 * a[p][q] );
				const float t = ( theta >= 0 ? 1.f : -1.f ) / ( std::abs( theta ) + std::sqrt( theta * theta + 1 ) );
				const float c = 1 / std::sqrt( t * t + 1 );
				const float s = t * c;
				for( int k = 0; k < 3; ++k )
				{
					const float akp = a[k][p];
					const float akq = a[k][q];
					a[k][p] = c * akp - s * akq;
					a[k][q] = s * akp + c * akq;
				}
				for( int k = 0; k < 3; ++k )
				{
					const float apk = a[p][k];
					const float aqk = a[q][k];
					a[p][k] = c * apk - s * aqk;
					a[q][k] = s * apk + c * aqk;
				}
				for( int k = 0; k < 3; ++k )
				{
					const float vkp = v[k][p];
					const float vkq = v[k][q];
					v[k][p] = c * vkp - s * vkq;
					v[k][q] = s * vkp + c * vkq;
				}
			}
		}
	}
}

/**
 * @brief Fast path of SolveQef for the common flat block, where only the largest eigenvalue of A^T A survives truncation.
 * The eigenvalues are bounded in closed form from the trace and the sum of the principal 2x2 minors, and the dominant
 * eigenvector is found by power iteration, which converges by the truncated eigenvalue ratio (at most s_eigenTruncation)
 * per step.
 * @param ata The symmetric positive semi-definite matrix A^T A.
 * @param atb The vector A^T b.
 * @param offset Receives the truncated pseudo-inverse solution when the block is flat.
 * @return False, leaving offset untouched, when the block cannot be proven flat; the caller then uses SolveQef.
 */
bool SolveFlatQef( const Mat3& ata, const Vector3& atb, Vector3& offset )
{
	// With eigenvalues l1 >= l2 >= l3 >= 0, trace T and minor sum M = l1 l2 + l1 l3 + l2 l3: s = l2 + l3 satisfies
	// ( T - s ) s <= M, and since l1 >= T / 3 also s <= 2T / 3. While M < 2T^2 / 9 this confines s below the smaller root of
	// ( T - s ) s = M, so ( T - s0 ) s0 >= M proves s <= s0. With s0 = c T / ( 1 + c ) that gives l2, l3 <= s <= c l1
	const float trace = ata[0][0] + ata[1][1] + ata[2][2];
	if( !( trace > s_flatMinTrace ) )
	{
		return false;
	}
	const float minors = ata[0][0] * ata[1][1] - ata[0][1] * ata[0][1] + ata[0][0] * ata[2][2] - ata[0][2] * ata[0][2] + ata[1][1] * ata[2][2] - ata[1][2] * ata[1][2];
	const float s0 = s_eigenTruncation * trace / ( 1 + s_eigenTruncation );
	if( minors > s_flatMargin * ( trace - s0 ) * s0 )
	{
		return false;
	}

	// Power iteration from the column of the largest diagonal entry, which has a dominant eigenvector component of at least
	// about 1 / sqrt( 3 ); each step is scaled by 1 / T to stay in range
	int32_t column = 0;
	if( ata[1][1] > ata[column][column] )
	{
		column = 1;
	}
	if( ata[2][2] > ata[column][column] )
	{
		column = 2;
	}
	const float invTrace = 1 / trace;
	Vector3 v = { ata[0][column] * invTrace, ata[1][column] * invTrace, ata[2][column] * invTrace };
	Vector3 av;
	for( int iteration = 0; iteration < s_flatPowerIterations; ++iteration )
	{
		for( int r = 0; r < 3; ++r )
		{
			av[r] = ( ata[r][0] * v[0] + ata[r][1] * v[1] + ata[r][2] * v[2] ) * invTrace;
		}
		v = av;
	}

	// offset = u ( u . atb ) / l1 for the unit eigenvector u = v / |v|, with l1 = v . A v / |v|^2
	for( int r = 0; r < 3; ++r )
	{
		av[r] = ata[r][0] * v[0] + ata[r][1] * v[1] + ata[r][2] * v[2];
	}
	const float vav = v[0] * av[0] + v[1] * av[1] + v[2] * av[2];
	const float vv = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
	if( !( vav > s_eigenMinimum * vv ) )
	{
		return false;
	}
	const float projection = ( v[0] * atb[0] + v[1] * atb[1] + v[2] * atb[2] ) / vav;
	for( int j = 0; j < 3; ++j )
	{
		offset[j] = v[j] * projection;
	}
	return true;
}

/**
 * @brief Solves the QEF normal equations with a truncated pseudo-inverse from the eigen decomposition of A^T A.
 * @param ata The symmetric positive semi-definite matrix A^T A; overwritten by the decomposition.
 * @param atb The vector A^T b.
 * @param offset Receives V diag( 1 / lambda, truncated ) V^T A^T b.
 */
void SolveQef( Mat3& ata, const Vector3& atb, Vector3& offset )
{
	Mat3 eigenvectors;
	Eigendecompose( ata, eigenvectors );
	const float largest = std::max( { ata[0][0], ata[1][1], ata[2][2] } );
	offset = { 0.0, 0.0, 0.0 };
	for( int k = 0; k < 3; ++k )
	{
		const float lambda = ata[k][k];
		if( lambda <= s_eigenTruncation * largest || lambda <= s_eigenMinimum )
		{
			continue;
		}
		const float projection = ( eigenvectors[0][k] * atb[0] + eigenvectors[1][k] * atb[1] + eigenvectors[2][k] * atb[2] ) / lambda;
		for( int j = 0; j < 3; ++j )
		{
			offset[j] += eigenvectors[j][k] * projection;
		}
	}
}

}

namespace voxelUtils
{

DualContouringBuilder::DualContouringBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams ) :
	DualGridBuilder( std::move( inputSettings ), outputSettings, subdivision, tessellation, relaxIterations, cutParams )
{
}

DualContouringBuilder::GeneratedMesh DualContouringBuilder::CreateBuffers( cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	return CreateBuffersImpl( GetDualVertex, true, allocator, buffers, cancel );
}

/**
 * @brief Computes a dual-contouring vertex for a voxel block by finding sign-change edge crossings, fitting a local QEF with normal-equation/eigendecomposition 
 * stabilization, and clamping the result inside the block before converting to scaled space.
 * @param grid The sparse grid containing occupancy, field values and cached sample gradients.
 * @param field Signed-distance field used to evaluate gradients at crossing endpoints.
 * @param block Integer block coordinate (minimum cell corner) where the dual vertex is generated.
 * @param scale Grid-to-output scale factor used to map block-local coordinates to final position.
 * @return A Vector3 position of the block's dual vertex in scaled coordinates, constrained to remain within the block interior margin.
 */
Vector3 DualContouringBuilder::GetDualVertex( const voxelUtils::SparseGrid& grid, const Tr2SignedDistanceField& field, const voxelUtils::DualGridBuilder::Int3& block, int32_t scale )
{
	// Minimiser of the quadric error sum( ( n_i . ( x - p_i ) )^2 ) over the sign crossings p_i on the block's 12 edges with
	// unit SDF gradients n_i. Solved about the crossings' mass point with a truncated pseudo-inverse, so flat and edge-like
	// blocks fall back toward the mass point along their unconstrained directions, then clamped to the block's inset unit
	// cube and scaled back into grid cell space

	// Crossings are relative to the block's minimum cell to keep the solve well conditioned
	const voxelUtils::SparseGrid::BlockAxes axes = grid.GetBlockAxes( block );
	const voxelUtils::SparseGrid::BlockCells cells = grid.GetBlock( axes );

	// Each corner is shared by three edges, so its gradient is looked up at most once
	std::array<Vector3, 8> gradients;
	uint32_t loadedGradients = 0;
	const auto cornerGradient = [&]( int32_t corner ) -> const Vector3& {
		if( !( loadedGradients & ( 1u << corner ) ) )
		{
			loadedGradients |= 1u << corner;
			const Int3 cell = { block[0] + ( corner & 1 ), block[1] + ( ( corner >> 1 ) & 1 ), block[2] + ( corner >> 2 ) };
			gradients[corner] = GetGradient( grid, axes, corner, field, cell, scale );
		}
		return gradients[corner];
	};

	std::array<Vector3, 12> points;
	std::array<Vector3, 12> normals;
	int32_t count = 0;
	for( const BlockEdge& edge : s_blockEdges )
	{
		const Int3& lo = edge.lo;
		const Int3& hi = edge.hi;
		const int32_t ia = edge.loCorner;
		const int32_t ib = edge.hiCorner;
		if( cells.occupancy[ia] == cells.occupancy[ib] )
		{
			continue;
		}
		const float da = cells.field[ia];
		const float db = cells.field[ib];
		float t = 0.5;
		// NaN is a cell without a field value, so split the edge
		if( !std::isnan( da ) && !std::isnan( db ) && da != db )
		{
			t = std::min( std::max( da / ( da - db ), float( 0.0 ) ), float( 1.0 ) );
		}
		const Vector3& ga = cornerGradient( ia );
		const Vector3& gb = cornerGradient( ib );
		Vector3& point = points[count];
		Vector3& normal = normals[count];
		for( int j = 0; j < 3; ++j )
		{
			point[j] = lo[j] + t * ( hi[j] - lo[j] );
		}
		normal = ga + t * ( gb - ga );
		const float length = Length( normal );
		if( length > 1e-6 )
		{
			normal /= length;
		}
		else
		{
			// Flat field, the crossing only contributes to the mass point
			normal = { 0.0, 0.0, 0.0 };
		}
		++count;
	}

	Vector3 massPoint = { 0.0, 0.0, 0.0 };
	for( int32_t i = 0; i < count; ++i )
	{
		massPoint += points[i] / static_cast<float>( count );
	}

	// Normal equations A^T A x = A^T b about the mass point, b_i = n_i . ( p_i - massPoint )
	Mat3 ata = {};
	Vector3 atb = { 0.0, 0.0, 0.0 };
	for( int32_t i = 0; i < count; ++i )
	{
		const auto& n = normals[i];
		const float b = n[0] * ( points[i][0] - massPoint[0] ) + n[1] * ( points[i][1] - massPoint[1] ) + n[2] * ( points[i][2] - massPoint[2] );
		for( int r = 0; r < 3; ++r )
		{
			for( int c = 0; c < 3; ++c )
			{
				ata[r][c] += n[r] * n[c];
			}
			atb[r] += n[r] * b;
		}
	}

	// x = massPoint + V diag( 1 / lambda, truncated ) V^T A^T b
	Vector3 offset = { 0.0, 0.0, 0.0 };
	if( !SolveFlatQef( ata, atb, offset ) )
	{
		SolveQef( ata, atb, offset );
	}

	Vector3 result;
	for( int j = 0; j < 3; ++j )
	{
		const float position = std::min( std::max( massPoint[j] + offset[j], s_roamMargin ), float( 1.0 - s_roamMargin ) );
		result[j] = ( block[j] + position ) / scale;
	}
	return result;
}

}