// Copyright © 2026 CCP ehf.

#pragma once

#include "BaseMeshBuilder.h"
#include "../Utilities/Tr2SurfaceCuts.h"
#include "../Utilities/SparseGrid.h"
#include "../Utilities/VoxelGeometryHelpers.h"

namespace voxelUtils
{

/**
 * @brief Common ground of the dual methods. Cell centers sit at integer lattice coordinates, a dual vertex lives in every 2x2x2
 * block of cells with mixed occupancy, and every occupancy sign-change edge emits the quad joining the four blocks sharing
 * it. Cells outside the grid read as empty, so the surface closes at the grid boundary. m_subdivision > 1 runs the
 * construction on a lattice subdivided k-fold whose field is the trilinear interpolation of the SDF. Derived builders
 * decide where the dual vertex goes.
 */
class DualGridBuilder : public BaseMeshBuilder
{
public:
	DualGridBuilder( InputSettings inputSettings, OutputSettings outputSettings, uint32_t subdivision, uint32_t tessellation, uint32_t relaxIterations, const Tr2SurfaceCutParams& cutParams );

	static constexpr uint32_t s_maxTessellation = 8;

	using Int3 = std::array<int32_t, 3>;
protected:
	/**
	 * @brief One of the 12 edges of a block's 2x2x2 cell cube: its low and high corners relative to the block's minimum cell.
	 */
	struct BlockEdge
	{
		int32_t axis;
		Int3 lo;
		Int3 hi;
		int32_t loCorner; // lo and hi as SparseGrid::BlockCells corner indices
		int32_t hiCorner;
	};

	static bool NeedsCurvature( EnumFilter<GeometryComponents> outputComponents );

	static constexpr float s_roamMargin = 0.015; // dual vertex clamp cube inset, keeps neighboring vertices apart

	// (u, v) per axis, right-handed: u x v = +axis
	static constexpr std::array<std::array<int, 2>, 3> s_axisUV = { { { 1, 2 }, { 2, 0 }, { 0, 1 } } };

	// The block's edges ordered by axis, then du, then dv over that axis's (u, v). A constant table keeps the corners out of
	// runtime-indexed stack stores, whose reloads cannot be store-forwarded and stall every edge
	static constexpr std::array<BlockEdge, 12> s_blockEdges = [] {
		std::array<BlockEdge, 12> edges = {};
		size_t e = 0;
		for( int32_t axis = 0; axis < 3; ++axis )
		{
			for( int32_t du = 0; du < 2; ++du )
			{
				for( int32_t dv = 0; dv < 2; ++dv )
				{
					BlockEdge& edge = edges[e++];
					edge.axis = axis;
					edge.lo = { 0, 0, 0 };
					edge.lo[s_axisUV[axis][0]] = du;
					edge.lo[s_axisUV[axis][1]] = dv;
					edge.hi = edge.lo;
					edge.hi[axis] = 1;
					edge.loCorner = edge.lo[0] + 2 * edge.lo[1] + 4 * edge.lo[2];
					edge.hiCorner = edge.loCorner + ( 1 << axis );
				}
			}
		}
		return edges;
	}();


	static Int3 DimensionsToInt3( const Tr2VoxelData::Dimensions& dims );

	// The four blocks sharing an edge, as (u, v) offsets of their minimum cells from the edge's low cell, counter-clockwise seen
	// from +axis
	static constexpr std::array<std::array<int32_t, 2>, 4> s_quadUV = { { { -1, -1 }, { 0, -1 }, { 0, 0 }, { -1, 0 } } };

	/**
	 * @brief The dual vertices of the blocks, each created on first use. A block's vertex index is stored at its minimum cell's
	 * place in the cell data of the grid. A block next to a crossing always has that cell in a band brick; the map is a fallback
	 * that keeps the sweep whole if one does not.
	 */
	template <typename GetDualVertex, typename AddVertexData>
	class DualVertices
	{
	public:
		DualVertices( const voxelUtils::SparseGrid& grid, GetDualVertex& getDualVertex, AddVertexData& addVertexData, std::vector<Vector3>& positions ) :
			m_grid( grid ),
			m_getDualVertex( getDualVertex ),
			m_addVertexData( addVertexData ),
			m_positions( positions ),
			m_slotVertices( grid.m_bandBricks.size() * grid.m_cellsPerBrick, s_none )
		{
		}

		/**
		 * @brief The index of a block's dual vertex. A new vertex is placed by getDualVertex and given the solid and empty cells
		 * of the crossing edge that asked for it.
		 */
		uint32_t Get( const Int3& block, const Int3& solidCell, const Int3& emptyCell )
		{
			size_t brick;
			size_t cell;
			m_grid.Locate( block, brick, cell );
			const uint32_t slot = m_grid.m_brickSlots[brick];
			uint32_t& vertex = slot != voxelUtils::SparseGrid::s_noSlot ? m_slotVertices[size_t( slot ) * m_grid.m_cellsPerBrick + cell] :
																		  m_otherVertices.try_emplace( brick * m_grid.m_cellsPerBrick + cell, s_none ).first->second;
			if( vertex == s_none )
			{
				vertex = uint32_t( m_positions.size() );
				m_positions.push_back( m_getDualVertex( block ) );
				m_addVertexData( solidCell, emptyCell );
			}
			return vertex;
		}

	private:
		static constexpr uint32_t s_none = std::numeric_limits<uint32_t>::max();

		const voxelUtils::SparseGrid& m_grid;
		GetDualVertex& m_getDualVertex;
		AddVertexData& m_addVertexData;
		std::vector<Vector3>& m_positions;
		std::vector<uint32_t> m_slotVertices; // per cell of a slot, the vertex of the block with that minimum cell
		std::unordered_map<size_t, uint32_t> m_otherVertices; // keyed by brick index * cells per brick + cell index
	};

	/**
	 * @brief Emits a quad for every occupancy sign change, as 4 indices into shared dual vertices (one per block, placed by
	 * getDualVertex), wound counter-clockwise seen from the empty side.
	 * @tparam GetDualVertex The callable type used to compute a vertex position from a block coordinate.
	 * @tparam AddVertexData The callable type used to record per-vertex data of a newly created vertex.
	 * @param grid The sparse grid whose band bricks are scanned for surface crossings.
	 * @param cancel An atomic cancellation flag; if set during processing, the function stops early and returns.
	 * @param getDualVertex A callable that takes a block coordinate and returns the corresponding dual vertex position.
	 * @param addVertexData A callable invoked once per new dual vertex with the solid and empty lattice cells of the sign change edge that created it.
	 * @param positions Output vertex-position array. New dual vertices are appended as needed and indexed by generated quads.
	 * @param quads Output index array for quads. For each emitted face, four vertex indices are appended in winding order.
	 */
	template <typename GetDualVertex, typename AddVertexData>
	static void Sweep( const voxelUtils::SparseGrid& grid, const std::atomic<bool>& cancel, GetDualVertex getDualVertex, AddVertexData addVertexData, std::vector<Vector3>& positions, std::vector<uint32_t>& quads )
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		DualVertices<GetDualVertex, AddVertexData> vertices( grid, getDualVertex, addVertexData, positions );
		SweepAxis<0>( grid, cancel, vertices, quads );
		SweepAxis<1>( grid, cancel, vertices, quads );
		SweepAxis<2>( grid, cancel, vertices, quads );
	}

	/**
	 * @brief Emits the quads of the sign changes on the edges along one axis (see Sweep). Each edge joins a low cell to its
	 * +Axis neighbour, the high cell. Low cells are visited row by row (cells sharing y and z), and within a row only in band
	 * bricks, since every sign change has its low cell in one.
	 * @tparam Axis The axis of the edges: 0 = x, 1 = y, 2 = z.
	 */
	template <int Axis, typename Vertices>
	static void SweepAxis( const voxelUtils::SparseGrid& grid, const std::atomic<bool>& cancel, Vertices& vertices, std::vector<uint32_t>& quads )
	{
		const Int3& latticeDims = grid.m_latticeDims;
		const int32_t scale = grid.m_scale;
		const uint8_t* cellOccupancy = grid.m_cellOccupancy.data();
		// Cell data index step from a cell to its +Axis neighbour in the same brick
		const size_t axisStride = grid.m_cellStrides[Axis];
		// Low cells start at -1 along Axis, so the ring cell below the lattice gives the faces on its low boundary. Along the
		// other axes they start at 0: a row of ring cells is all empty, so none of its edges cross
		Int3 firstCell = { 0, 0, 0 };
		firstCell[Axis] = -1;

		for( int32_t z = firstCell[2]; z < latticeDims[2]; ++z )
		{
			if( cancel )
			{
				return;
			}
			const int32_t brickZ = grid.GetBrickCoord( z );
			const int32_t localZ = z - brickZ * scale;
			for( int32_t y = firstCell[1]; y < latticeDims[1]; ++y )
			{
				const int32_t brickY = grid.GetBrickCoord( y );
				const int32_t localY = y - brickY * scale;
				// Band bricks come in ascending x, so quads are emitted in lattice order
				const auto [first, last] = grid.GetBandRow( brickY, brickZ );
				for( auto bandBrick = first; bandBrick != last; ++bandBrick )
				{
					// The row's low cells within this brick, clipped to firstCell[0]..latticeDims[0]-1
					const int32_t brickFirstX = bandBrick->x * scale;
					int32_t xBegin = std::max( brickFirstX, firstCell[0] );
					const int32_t xEnd = std::min( brickFirstX + scale, latticeDims[0] );
					if( xBegin >= xEnd )
					{
						continue;
					}
					const size_t brickIndex = grid.GetBrickIndex( bandBrick->x, brickY, brickZ );
					// The brick across this brick's +Axis face, holding the high cells of the edges leaving its last layer
					const size_t nextBrickIndex = brickIndex + grid.m_brickStrides[Axis];

					// Most band bricks are only there because of the band's dilation, and are uniform. A uniform brick has no sign
					// changes inside, so only the edges from its last layer along Axis into the next brick can cross, and none of
					// them when the next brick is uniform the same way
					uint8_t brickOccupancy;
					if( grid.GetUniformOccupancy( brickIndex, brickOccupancy ) )
					{
						if constexpr( Axis != 0 )
						{
							// The whole row lies in one layer along y or z; skip it unless that is the last layer
							if( ( Axis == 1 ? localY : localZ ) != scale - 1 )
							{
								continue;
							}
						}
						uint8_t nextBrickOccupancy;
						if( grid.GetUniformOccupancy( nextBrickIndex, nextBrickOccupancy ) && nextBrickOccupancy == brickOccupancy )
						{
							continue;
						}
						if constexpr( Axis == 0 )
						{
							// Along x the last layer is the row's last cell in the brick
							xBegin = brickFirstX + scale - 1;
						}
					}

					// Cell data index of the brick's first cell, and of the row's first cell in the brick
					const size_t slotStart = size_t( bandBrick->slot ) * grid.m_cellsPerBrick;
					const size_t rowStart = slotStart + grid.m_cellStrides[1] * size_t( localY ) + grid.m_cellStrides[2] * size_t( localZ );

					// A high cell is usually the low cell's neighbour in the same brick. For a low cell on the brick's last layer, it
					// is on the next brick's first layer instead: in the next brick's slot at the same local offset less
					// ( scale - 1 ) along Axis, or of the next brick's uniform occupancy when it has no slot. nextSlotOffset is the
					// cell data index step between the two; it may wrap, as unsigned arithmetic does, and is only used when the
					// next brick has a slot
					const uint32_t nextSlot = grid.m_brickSlots[nextBrickIndex];
					const size_t nextSlotOffset = size_t( nextSlot ) * grid.m_cellsPerBrick - slotStart - axisStride * size_t( scale - 1 );
					const uint8_t nextBrickSolid = grid.m_brickSolid[nextBrickIndex];
					const auto getHighOccupancy = [&]( size_t lowCellIndex, int32_t lowLocalAlongAxis ) -> uint8_t {
						if( lowLocalAlongAxis + 1 < scale )
						{
							return cellOccupancy[lowCellIndex + axisStride];
						}
						return nextSlot != voxelUtils::SparseGrid::s_noSlot ? cellOccupancy[lowCellIndex + nextSlotOffset] : nextBrickSolid;
					};

					for( int32_t x = xBegin; x < xEnd; ++x )
					{
						const int32_t localX = x - brickFirstX;
						const size_t lowCellIndex = rowStart + size_t( localX );
						const uint8_t lowOccupancy = cellOccupancy[lowCellIndex];
						const uint8_t highOccupancy = getHighOccupancy( lowCellIndex, Axis == 0 ? localX : Axis == 1 ? localY :
																													   localZ );
						if( lowOccupancy != highOccupancy )
						{
							EmitQuad<Axis>( { x, y, z }, lowOccupancy != 0, vertices, quads );
						}
					}
				}
			}
		}
	}

	/**
	 * @brief Emits the quad of a sign change on the edge from lowCell to its +Axis neighbour: the dual vertices of the four
	 * blocks sharing the edge, wound counter-clockwise seen from the empty side.
	 */
	template <int Axis, typename Vertices>
	static void EmitQuad( const Int3& lowCell, bool lowSolid, Vertices& vertices, std::vector<uint32_t>& quads )
	{
		constexpr int u = s_axisUV[Axis][0];
		constexpr int v = s_axisUV[Axis][1];
		Int3 highCell = lowCell;
		++highCell[Axis];
		const Int3& solidCell = lowSolid ? lowCell : highCell;
		const Int3& emptyCell = lowSolid ? highCell : lowCell;
		std::array<uint32_t, 4> quad;
		for( size_t i = 0; i < 4; ++i )
		{
			Int3 block = lowCell;
			block[u] += s_quadUV[i][0];
			block[v] += s_quadUV[i][1];
			quad[i] = vertices.Get( block, solidCell, emptyCell );
		}
		if( !lowSolid )
		{
			// The low cell is the empty side, so the quad faces -Axis
			std::reverse( quad.begin(), quad.end() );
		}
		quads.insert( quads.end(), quad.begin(), quad.end() );
	}

	/**
	 * @brief Shading normals with hard edges. The triangles around a vertex fall into fans, joined across the edges they share
	 * where the two fold less than s_shadingSplitDegrees, and every fan gets its own copy of the vertex shaded with the
	 * fan's area-weighted normal; every copy keeps the smooth normal for displacement. Triangles under s_minShadingArea
	 * (grid cell units) have unreliable normals, so they never split: they join every fan they share an edge with, and a
	 * vertex they join into a single fan shades with its smooth normal. Returns the shading normals, with positions,
	 * normals, curvatures, data tags and indices rewritten to the split vertices. Curvatures and data tags that were not
	 * computed are empty and stay so.
	 */
	static std::vector<Vector3> SplitNormals( std::vector<Vector3>& positions, std::vector<Vector3>& normals, std::vector<float>& curvature, std::vector<float>& smoothedCurvature, std::vector<DataTag>& dataTags, std::vector<uint32_t>& indices );

	/**
	 * @brief A finished triangle mesh with its per-vertex attributes. Attributes that were not computed are empty.
	 */
	struct TriangleMesh
	{
		std::vector<Vector3> positions;
		std::vector<Vector3> normals;
		std::vector<Vector3> shadingNormals;
		std::vector<float> curvature;
		std::vector<float> smoothedCurvature;
		std::vector<DataTag> dataTags;
		std::vector<uint32_t> indices;
	};

	/**
	 * @brief The layout shared by every triangle tessellated factor-fold. A triangle's vertices are numbered by slot: its 3
	 * corners, then factor - 1 vertices along each side k stepping away from corner k, then the interior vertices. Grid point
	 * ( i, j ) sits at barycentric weights ( ( factor - i - j ) / factor, i / factor, j / factor ) of the corners.
	 */
	struct TessellationPattern
	{
		explicit TessellationPattern( uint32_t n ) :
			factor( n ),
			interiorCount( ( n - 1 ) * ( n - 2 ) / 2 )
		{
			for( uint32_t s = 0; s <= n; ++s )
			{
				edgeWeights[s] = float( s ) / float( n );
			}

			const uint8_t interiorStart = uint8_t( 3 + 3 * ( n - 1 ) );
			auto slot = [&]( uint32_t i, uint32_t j ) -> uint8_t {
				if( j == 0 )
				{
					return uint8_t( i == 0 ? 0 : i == n ? 1 :
														  3 + ( i - 1 ) ); // side 0, a to b
				}
				if( i == 0 )
				{
					return uint8_t( j == n ? 2 : 3 + 2 * ( n - 1 ) + ( n - j - 1 ) ); // side 2, c to a
				}
				if( i + j == n )
				{
					return uint8_t( 3 + ( n - 1 ) + ( j - 1 ) ); // side 1, b to c
				}
				// Interior points are numbered row by row, rows j = 1.. holding i = 1..n - j - 1
				return uint8_t( interiorStart + ( j - 1 ) * ( n - 2 ) - ( j - 1 ) * ( j - 2 ) / 2 + ( i - 1 ) );
			};

			for( uint32_t j = 1; j < n; ++j )
			{
				for( uint32_t i = 1; i + j < n; ++i )
				{
					interiorWeights.push_back( { edgeWeights[n - i - j], edgeWeights[i], edgeWeights[j] } );
				}
			}
			// Both sub-triangle kinds keep the winding of the corners
			for( uint32_t j = 0; j < n; ++j )
			{
				for( uint32_t i = 0; i + j < n; ++i )
				{
					triangles.insert( triangles.end(), { slot( i, j ), slot( i + 1, j ), slot( i, j + 1 ) } );
					if( i + j + 1 < n )
					{
						triangles.insert( triangles.end(), { slot( i + 1, j ), slot( i + 1, j + 1 ), slot( i, j + 1 ) } );
					}
				}
			}
		}

		uint32_t factor;
		uint32_t interiorCount;
		std::array<float, s_maxTessellation + 1> edgeWeights = {}; // s / factor
		std::vector<std::array<float, 3>> interiorWeights; // corner weights of the interior slots, in slot order
		std::vector<uint8_t> triangles; // slots of the sub-triangles, 3 each
	};

	/**
	 * @brief Writes one attribute of the tessellated mesh: the source vertices, then the vertices of every edge, then the
	 * interior vertices of every triangle, in the order Tessellate numbers them. An attribute that was not computed stays empty.
	 * @param in The attribute of the source vertices.
	 * @param edges The edges of the source mesh.
	 * @param indices The source triangle indices.
	 * @param pattern The tessellation layout.
	 * @param vertexCount The vertex count of the tessellated mesh.
	 * @param finish Maps a blended value and the value of its first source to the stored value.
	 * @return The attribute of the tessellated mesh.
	 */
	template <typename T, typename Finish>
	static std::vector<T> TessellateAttribute( const std::vector<T>& in, const voxelUtils::MeshEdges& edges, const std::vector<uint32_t>& indices, const TessellationPattern& pattern, size_t vertexCount, Finish finish )
	{
		std::vector<T> out;
		if( in.empty() )
		{
			return out;
		}
		const uint32_t n = pattern.factor;
		out.reserve( vertexCount );
		out.insert( out.end(), in.begin(), in.end() );
		// Weights depend only on the step from the lower vertex, and the two-way sum commutes, so an edge whose endpoints are
		// copies of another edge's (SplitNormals) blends bit-identical values whichever way round its copies are numbered
		for( const auto& [lo, hi] : edges.endpoints )
		{
			for( uint32_t s = 1; s < n; ++s )
			{
				out.push_back( finish( in[lo] * pattern.edgeWeights[n - s] + in[hi] * pattern.edgeWeights[s], in[lo] ) );
			}
		}
		if( pattern.interiorCount > 0 )
		{
			for( size_t t = 0; t < indices.size(); t += 3 )
			{
				const T& a = in[indices[t]];
				const T& b = in[indices[t + 1]];
				const T& c = in[indices[t + 2]];
				for( const auto& w : pattern.interiorWeights )
				{
					out.push_back( finish( a * w[0] + b * w[1] + c * w[2], a ) );
				}
			}
		}
		return out;
	}

	/**
	 * @brief Uniformly tessellates every triangle into factor^2 by splitting each edge into factor segments. The new vertices
	 * interpolate every attribute linearly (normals renormalized), so the surface stays flat; they are there for vertex
	 * shaders that displace at high frequency, not to follow the field or the cuts. Edge vertices are shared by the triangles
	 * using the same edge, and the copies SplitNormals makes along hard edges get bit-identical positions and smooth normals,
	 * so displacement opens no cracks. The vertex count is known from the edges up front, so every attribute is written in
	 * one pass of its own.
	 * @param mesh The mesh to tessellate; its vertices keep their indices in the result.
	 * @param edges The edges of the mesh, from FindEdges; they can be shared by every factor the mesh is tessellated with.
	 * @param factor Segments per edge, 2..Tr2VoxelGeometry::s_maxTessellation.
	 * @param cancel A flag to cancel the operation.
	 * @return The tessellated mesh.
	 */
	static TriangleMesh Tessellate( const TriangleMesh& mesh, const voxelUtils::MeshEdges& edges, uint32_t factor, const std::atomic<bool>& cancel );

	/**
	 * @brief Computes signed curvature per vertex: how far the vertex stands out of its quad-perimeter ring along its normal, over the ring's
	 * mean edge length, so positive on ridges and negative in crevices. Each output is that raw value after its own number
	 * of smoothing passes (half the vertex plus half its ring's mean), centered on the mesh's median so a gently convex
	 * body reads neutral.
	 * @param positions The positions of the vertices.
	 * @param normals The normals of the vertices.
	 * @param neighbors The quad-perimeter adjacency of the vertices.
	 * @param outputComponents The components to compute; curvature and/or smoothed curvature.
	 * @return A pair of vectors: the first is the raw curvature values, the second is the smoothed curvature values.
	 */
	std::pair<std::vector<float>, std::vector<float>> ComputeCurvature( const std::vector<Vector3>& positions, const std::vector<Vector3>& normals, const voxelUtils::PolygonNeighbors& neighbors, EnumFilter<GeometryComponents> outputComponents );

	/**
	 * @brief Jacobi Laplacian smoothing: each vertex moves a fraction s_relaxAlpha toward the mean of its quad-perimeter neighbours
	 * @param positions The positions of the vertices.
	 * @param neighbors The quad-perimeter adjacency of the vertices.
	 * @param cancel A flag to cancel the operation.
	 */
	void Relax( std::vector<Vector3>& positions, const voxelUtils::PolygonNeighbors& neighbors, const std::atomic<bool>& cancel ) const;

	template <typename GetDualVertex>
	GeneratedMesh CreateBuffersImpl( GetDualVertex getDualVertex, bool withGradients, cmf::MemoryAllocator& allocator, cmf::BufferManager& buffers, const std::atomic<bool>& cancel )
	{
		TRINITY_STATS_ZONE( __FUNCTION__ );
		if( m_dimensions.width == 0 || m_dimensions.height == 0 || m_dimensions.depth == 0 )
		{
			return {};
		}

		int32_t scale = int32_t( std::max( m_subdivision, 1u ) );

		const auto& field = GetSignedDistanceField( cancel );
		if( cancel )
		{
			return {};
		}
		// Cuts come from the full resolution field for every LOD, so coarser LODs cut along the same planes
		const Tr2SurfaceCuts surfaceCuts( field, m_dimensions, m_cutParams );
		// Downsampled copy for the coarser LODs; the cached field stays at full resolution
		std::optional<Tr2SignedDistanceField> downsampledField;
		const Tr2SignedDistanceField* lodField = &field;

		cmf::Span<cmf::VertexElement> decl = CreateVertexDeclaration( allocator );
		cmf::Span<cmf::MeshLod> lods;
		float positionScale = 1.0f;
		uint32_t tessellation = std::max( m_tessellation, 1u );

		for( uint32_t lod = 0; lod < m_outputSettings.lodLevels; )
		{
			auto grid = SparseGrid( *lodField, scale, withGradients, cancel );
			if( cancel )
			{
				return {};
			}

			std::vector<Vector3> positions;
			std::vector<DataTag> dataTags;
			std::vector<uint32_t> quads;
			// Without a data tag channel the requested element reads zero
			const bool sampleDataTags = m_outputSettings.components.HasBit( GeometryComponents::DataTags ) && m_inputSettings.HasDataTagChannel();
			const int32_t fieldScale = int32_t( positionScale );
			Sweep(
				grid,
				cancel,
				[&]( const Int3& block ) { return getDualVertex( grid, *lodField, block, scale ); },
				[&]( const Int3& solidCell, const Int3& emptyCell ) {
					if( sampleDataTags )
					{
						dataTags.push_back( { GetDataTag( solidCell, scale, fieldScale ), GetDataTag( emptyCell, scale, fieldScale ) } );
					}
				},
				positions,
				quads );
			if( cancel )
			{
				return {};
			}
			if( m_outputSettings.components.HasBit( GeometryComponents::DataTags ) && !sampleDataTags )
			{
				dataTags.assign( positions.size(), {} );
			}
			if( quads.empty() )
			{
				return { lods, decl };
			}
			// Relax and curvature share the adjacency; surface cuts move vertices but keep the topology
			voxelUtils::PolygonNeighbors neighbors;
			if( m_relaxIterations > 0 || NeedsCurvature( m_outputSettings.components ) )
			{
				neighbors = voxelUtils::PolygonNeighbors( positions.size(), 4, quads );
			}
			Relax( positions, neighbors, cancel );
			if( cancel )
			{
				return {};
			}
			ApplySurfaceCuts( surfaceCuts, m_cutParams, positionScale, positions, quads, cancel );
			if( cancel )
			{
				return {};
			}
			TriangleMesh mesh;
			mesh.indices = voxelUtils::Triangulate( positions, quads );
			mesh.normals = voxelUtils::ComputeNormals( positions, mesh.indices );
			std::tie( mesh.curvature, mesh.smoothedCurvature ) = ComputeCurvature( positions, mesh.normals, neighbors, m_outputSettings.components );
			if( m_outputSettings.components.HasBit( GeometryComponents::SplitNormals ) )
			{
				mesh.shadingNormals = SplitNormals( positions, mesh.normals, mesh.curvature, mesh.smoothedCurvature, dataTags, mesh.indices );
			}
			mesh.positions = std::move( positions );
			mesh.dataTags = std::move( dataTags );

			// A downsampled cell centre sits in the middle of the full resolution cells it merged
			const float gridOffset = ( positionScale - 1.f ) * 0.5f;
			const Vector3 offset = Vector3( float( m_dimensions.width ), float( m_dimensions.height ), float( m_dimensions.depth ) ) * -0.5f + Vector3( 0.5f, 0.5f, 0.5f ) + Vector3( gridOffset, gridOffset, gridOffset );
			const uint32_t latticeSize = uint32_t( std::max( { grid.m_latticeDims[0], grid.m_latticeDims[1], grid.m_latticeDims[2] } ) * scale );

			// Tessellation LODs share this mesh and its edges and come before any coarser geometry; each halves the factor down to
			// the bare mesh
			const voxelUtils::MeshEdges edges = tessellation > 1 ? voxelUtils::FindEdges( mesh.indices, mesh.positions.size() ) : voxelUtils::MeshEdges{};
			for( ; lod < m_outputSettings.lodLevels; ++lod )
			{
				const TriangleMesh tessellated = tessellation > 1 ? Tessellate( mesh, edges, tessellation, cancel ) : TriangleMesh{};
				if( cancel )
				{
					return {};
				}
				const TriangleMesh& emitted = tessellation > 1 ? tessellated : mesh;
				cmf::Modify( lods, allocator ).emplace_back( AllocateBuffers( allocator, buffers, positionScale, offset, decl, emitted.positions, emitted.normals, emitted.shadingNormals, emitted.curvature, emitted.smoothedCurvature, emitted.dataTags, emitted.indices ) );
				if( lod > 0 )
				{
					lods[lod].threshold = latticeSize * tessellation * 3;
				}
				if( tessellation == 1 )
				{
					++lod;
					break;
				}
				tessellation /= 2;
			}
			if( lod == m_outputSettings.lodLevels )
			{
				break;
			}

			if( scale == 1 )
			{
				if( !downsampledField )
				{
					downsampledField = field;
				}
				downsampledField->DownSample();
				lodField = &*downsampledField;
				positionScale *= 2.0f;
			}
			else
			{
				scale = std::max( 1, scale / 2 );
			}
		}
		return { lods, decl };
	}

	/**
	 * @brief Data tag of the grid voxel nearest to a lattice cell. Cells of the empty ring around the lattice read the
	 * nearest voxel inside the grid.
	 * @param cell The lattice cell, -1..lattice per axis.
	 * @param scale The lattice subdivision.
	 * @param fieldScale Grid cells per field cell, 2^n after the field has been downsampled n times.
	 * @return The data tag channel value of the voxel.
	 */
	float GetDataTag( const Int3& cell, int32_t scale, int32_t fieldScale ) const;

	const uint32_t m_subdivision;
	const uint32_t m_tessellation;
	const Tr2SurfaceCutParams m_cutParams;
	const uint32_t m_relaxIterations;

private:
	static constexpr float s_cutRampSlope = 0.6f; // a cut grows at most this much per cell of mesh distance from a feature
	static constexpr float s_relaxAlpha = 0.5; // Laplacian relaxation strength per iteration
	static constexpr float s_shadingSplitDegrees = 120.f; // adjacent triangles folding wider than this split the shading normal
	static constexpr float s_minShadingArea = 0.05f; // triangles smaller than this, in grid cell units, shade with the smooth normal
	static constexpr uint32_t s_curvaturePasses = 2; // smoothing passes of the curvature element
	static constexpr uint32_t s_smoothedCurvaturePasses = 8; // smoothing passes of the smoothed curvature element, wide enough to hide per-cell ripple
};

}