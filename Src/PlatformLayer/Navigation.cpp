#include "Navigation.h"
#include "Entity.h"
#include "Assets.h"
#include "Rendering.h"
#include "RecastAlloc.h"
#include "DetourAlloc.h"
#include "DetourNavMeshBuilder.h"

extern GameMemory g_GameMemory;

static Pool* s_NavigationPathPool;

static void* RecastAlloc(size_t size, rcAllocHint hint)
{
	return hint == RC_ALLOC_PERM
		? ALLOC(g_GameMemory.PermanentArena, u8, size)
		: ALLOC(g_GameMemory.FrameArena, u8, size);
}

static void RecastFree(void* ptr)
{
	
}

static void* DetourAlloc(size_t size, dtAllocHint hint)
{
	return hint == DT_ALLOC_PERM
		? ALLOC(g_GameMemory.PermanentArena, u8, size)
		: ALLOC(g_GameMemory.FrameArena, u8, size);
}

static void DetourFree(void* ptr)
{
	
}

void Navigation_Init(GameMemory* gameMemory)
{
	NavigationSettings* settings = ALLOC(gameMemory->PermanentArena, NavigationSettings, 1);
	settings->CellSize = 0.1f;
	settings->CellHeight = 0.1f;
	settings->AgentHeight = 1.0f;
	settings->AgentRadius = 0.3f;
	settings->AgentMaxClimb = 0.05f;
	settings->AgentMaxSlope = 15.0f;
	settings->RegionMinSize = 4;
	settings->RegionMergeSize = 30;
	settings->EdgeMaxLen = 20;
	settings->EdgeMaxError = 1.0f;
	settings->VertsPerPoly = 6;
	settings->DetailSampleDist = 6;
	settings->DetailSampleMaxError = 1;
	settings->PartitionType = NavigationPartitionType_Watershed;
	settings->FilterLowHangingObstacles = true;
	settings->FilterLedgeSpans = true;
	settings->FilterWalkableLowHeightSpans = true;
	
	gameMemory->NavigationSettings = settings;
		
	rcAllocSetCustom(RecastAlloc, RecastFree);
	dtAllocSetCustom(DetourAlloc, DetourFree);

	Allocator backing = Wrap(AllocatorType::Arena, gameMemory->PermanentArena);
	s_NavigationPathPool = Pool_InitAllocator(backing, sizeof(glm::vec3) * ENTITY_AI_MAX_PATH_COUNT, 64);
}

NavMesh* Navigation_BuildNavMesh(EntityHandle rootId, NavigationSettings* settings)
{
	// NOTE(yarik): BIG Mesh data
	u64 indicesCount = 0;
	u64 verticesCount = 0;
	u64 trianglesCount = 0;
	int* indices;
	float* vertices;

	// NOTE(yarik): Build BIG Mesh from entity hierarchy
	{
		// NOTE(yarik): Count indices and vertices
		{
			// TODO(yarik): Replace with Typed iterator
			EntityIteratorFlags iteratorFlags =
				EntityIteratorFlags_DoNotSkipStartingEntity
				| EntityIteratorFlags_Hierarchical_SkipDisabled;
			EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, iteratorFlags, rootId);
			while (Entity_IteratorNext(&iterator))
			{
				Entity* entity = Entity_Get(iterator.Current);
				
				if (entity->Type == EntityType_Geometry && entity->Graphics.ModelId != 0)
				{
					Asset* model = Assets_Get(entity->Graphics.ModelId, AssetType_Model);
					for (i32 i = 0; i < model->Model.MeshCount; i++)
					{
						Asset* mesh = Assets_Get(model->Model.Meshes[i], AssetType_Mesh);
						indicesCount += mesh->Mesh.IndexCount;
						verticesCount += mesh->Mesh.VertexCount;
					}
				}
			}
		}

		Assert(indicesCount % 3 == 0);
		trianglesCount = indicesCount / 3;
				
		indices = ALLOC(g_GameMemory.FrameArena, int, indicesCount);
		vertices = ALLOC(g_GameMemory.FrameArena, float, verticesCount * 3);

		int* indicesCurrent = indices;
		float* verticesCurrent = vertices;

		int indicesOffset = 0;

		// NOTE(yarik): Copy indices and vertices into two big arrays
		{
			// TODO(yarik): Add StaticAssert
			Assert(sizeof(VertexIndex) < sizeof(int) && "Size of VertexIndex assumed to be less than sizeof(int). If it's wrong, replace copying code with memcpy()");

			// TODO(yarik): Replace with Typed iterator
			EntityIteratorFlags iteratorFlags =
				EntityIteratorFlags_DoNotSkipStartingEntity
				| EntityIteratorFlags_Hierarchical_SkipDisabled;
			EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, iteratorFlags, rootId);
			while (Entity_IteratorNext(&iterator))
			{
				Entity* entity = Entity_Get(iterator.Current);
				if (entity->Type == EntityType_Geometry && entity->Graphics.ModelId)
				{
					Asset* model = Assets_Get(entity->Graphics.ModelId, AssetType_Model);
					for (i32 i = 0; i < model->Model.MeshCount; i++)
					{
						Asset* mesh = Assets_Get(model->Model.Meshes[i], AssetType_Mesh);

						// NOTE(yarik): Recast expects vertices as float array
						for (i32 i = 0; i < mesh->Mesh.VertexCount; i++)
						{
							glm::vec4 vertex = glm::vec4(mesh->Mesh.VertexBuffer[i], 1.0f);
							glm::vec4 worldSpaceVertex = entity->WorldTRS * vertex;

							verticesCurrent[i * 3 + 0] = worldSpaceVertex.x;
							verticesCurrent[i * 3 + 1] = worldSpaceVertex.y;
							verticesCurrent[i * 3 + 2] = worldSpaceVertex.z;
						}
						verticesCurrent += (mesh->Mesh.VertexCount * 3);

						// NOTE(yarik): Recast expects triangles as int array
						for (i32 i = 0; i < mesh->Mesh.IndexCount; i++)
						{
							indicesCurrent[i] = mesh->Mesh.IndexBuffer[i] + indicesOffset;
						}
						indicesCurrent += mesh->Mesh.IndexCount;
						
						indicesOffset += mesh->Mesh.VertexCount;
					}
				}
			}
		}

		Assert(indicesCurrent == (indices + indicesCount) && "There is an error in indices copying");
		Assert(verticesCurrent == (vertices + verticesCount * 3) && "There is an error in vertices copying");
	}

	float boundsMin[3];
	float boundsMax[3];
	rcCalcBounds(vertices, verticesCount, boundsMin, boundsMax);

	NavMesh* navMesh = ALLOC(g_GameMemory.PermanentArena, NavMesh, 1);
	*navMesh = {};

	// NOTE(yarik): Upload BIG Mesh
#if 0
	{
		GeometryVertex* vs = ALLOC(g_GameMemory.FrameArena, GeometryVertex, verticesCount);
		VertexIndex* is = ALLOC(g_GameMemory.FrameArena, VertexIndex, indicesCount);

		for (i32 i = 0; i < verticesCount; i++)
		{
			vs[i].Position = *(glm::vec3*)&vertices[i * 3];
			vs[i].Normal = {};
			vs[i].UV = glm::vec2(0.0f, 1.0f);
		}

		// NOTE(yarik): Vertex Normals
		for (i32 i = 0; i < trianglesCount; i++)
		{
			GeometryVertex* v0 = &vs[indices[i * 3 + 0]];
			GeometryVertex* v1 = &vs[indices[i * 3 + 1]];
			GeometryVertex* v2 = &vs[indices[i * 3 + 2]];

			glm::vec3 edge0 = v1->Position - v0->Position;
			glm::vec3 edge1 = v2->Position - v0->Position;
			glm::vec3 normal = glm::cross(edge0, edge1);
			normal = glm::normalize(normal);

			v0->Normal = normal;
			v1->Normal = normal;
			v2->Normal = normal;
		}

		for (i32 i = 0; i < indicesCount; i++)
		{
			is[i] = (VertexIndex)indices[i];
		}

		Mesh bigMesh = Mesh{};
		bigMesh.IndexCount = indicesCount;
		bigMesh.VertexCount = verticesCount;
		Renderer_UploadMesh(&bigMesh, vs, verticesCount, is, indicesCount);

		navMesh->BigMesh = bigMesh;
	}
#endif

	// Build NavMesh
	{
		navMesh->Settings = *settings;

		rcContext dummyContext;
		rcConfig config;

		// Step 1. Initialize build config.
		{
			// Init build configuration from GUI
			memset(&config, 0, sizeof(rcConfig));
			config.cs = settings->CellSize;
			config.ch = settings->CellHeight;
			config.walkableSlopeAngle = settings->AgentMaxSlope;
			config.walkableHeight = (int)ceilf(settings->AgentHeight / settings->CellHeight);
			config.walkableClimb = (int)floorf(settings->AgentMaxClimb / settings->CellHeight);
			config.walkableRadius = (int)ceilf(settings->AgentRadius / settings->CellSize);
			config.maxEdgeLen = (int)(settings->EdgeMaxLen / settings->CellSize);
			config.maxSimplificationError = settings->EdgeMaxError;
			config.minRegionArea = (int)rcSqr(settings->RegionMinSize);		// Note: area = size*size
			config.mergeRegionArea = (int)rcSqr(settings->RegionMergeSize);	// Note: area = size*size
			config.maxVertsPerPoly = (int)settings->VertsPerPoly;
			config.detailSampleDist = settings->DetailSampleDist < 0.9f ? 0 : settings->CellSize * settings->DetailSampleDist;
			config.detailSampleMaxError = settings->CellHeight * settings->DetailSampleMaxError;

			// Set the area where the navigation will be build.
			// Here the bounds of the input mesh are used, but the
			// area could be specified by an user defined box, etc.
			rcVcopy(config.bmin, boundsMin);
			rcVcopy(config.bmax, boundsMax);
			rcCalcGridSize(config.bmin, config.bmax, config.cs, &config.width, &config.height);

			// Reset build times gathering.
			dummyContext.resetTimers();

			// Start the build process.	
			dummyContext.startTimer(RC_TIMER_TOTAL);

			dummyContext.log(RC_LOG_PROGRESS, "Building navigation:");
			dummyContext.log(RC_LOG_PROGRESS, " - %d x %d cells", config.width, config.height);
			dummyContext.log(RC_LOG_PROGRESS, " - %.1fK verts, %.1fK tris", verticesCount / 1000.0f, trianglesCount / 1000.0f);
		}

		// Step 2. Rasterize input polygon soup.
		{
			// Allocate voxel heightfield where we rasterize our input data to.
			navMesh->HeightField = rcAllocHeightfield();
			if (!navMesh->HeightField)
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Out of memory 'solid'.");
				return false;
			}
			if (!rcCreateHeightfield(&dummyContext, *navMesh->HeightField, config.width, config.height, config.bmin, config.bmax, config.cs, config.ch))
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not create solid heightfield.");
				return false;
			}

			// Allocate array that can hold triangle area types.
			// If you have multiple meshes you need to process, allocate
			// an array which can hold the max number of triangles you need to process.
			navMesh->TriangleAreas = ALLOC(g_GameMemory.PermanentArena, u8, trianglesCount);

			if (!navMesh->TriangleAreas)
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Out of memory 'm_triareas' (%d).", navMesh->TriangleAreas);
				return false;
			}

			// Find triangles which are walkable based on their slope and rasterize them.
			// If your input data is multiple meshes, you can transform them here, calculate
			// the are type for each of the meshes and rasterize them.
			memset(navMesh->TriangleAreas, 0, trianglesCount * sizeof(u8));
			rcMarkWalkableTriangles(&dummyContext, config.walkableSlopeAngle, vertices, verticesCount, indices, trianglesCount, navMesh->TriangleAreas);
			if (!rcRasterizeTriangles(&dummyContext, vertices, verticesCount, indices, navMesh->TriangleAreas, trianglesCount, *navMesh->HeightField, config.walkableClimb))
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not rasterize triangles.");
				return false;
			}

#if 0
			if (!m_keepInterResults)
			{
				delete[] m_triareas;
				navMesh->TriangleAreas = 0;
			}
#endif
		}

		// Step 3. Filter walkables surfaces.
		{
			// Once all geometry is rasterized, we do initial pass of filtering to
			// remove unwanted overhangs caused by the conservative rasterization
			// as well as filter spans where the character cannot possibly stand.
			if (settings->FilterLowHangingObstacles)
			{
				rcFilterLowHangingWalkableObstacles(&dummyContext, config.walkableClimb, *navMesh->HeightField);
			}

			if (settings->FilterLedgeSpans)
			{
				rcFilterLedgeSpans(&dummyContext, config.walkableHeight, config.walkableClimb, *navMesh->HeightField);
			}

			if (settings->FilterWalkableLowHeightSpans)
			{
				rcFilterWalkableLowHeightSpans(&dummyContext, config.walkableHeight, *navMesh->HeightField);
			}
		}

		// Step 4. Partition walkable surface to simple regions.
		{
			// Compact the heightfield so that it is faster to handle from now on.
			// This will result more cache coherent data as well as the neighbours
			// between walkable cells will be calculated.
			navMesh->CompactHeightField = rcAllocCompactHeightfield();
			if (!navMesh->CompactHeightField)
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Out of memory 'chf'.");
				return false;
			}
			if (!rcBuildCompactHeightfield(&dummyContext, config.walkableHeight, config.walkableClimb, *navMesh->HeightField, *navMesh->CompactHeightField))
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not build compact data.");
				return false;
			}

#if 0
			if (!m_keepInterResults)
			{
				rcFreeHeightField(navMesh->HeightField);
				navMesh->HeightField = 0;
			}
#endif
			
			// Erode the walkable area by agent radius.
			if (!rcErodeWalkableArea(&dummyContext, config.walkableRadius, *navMesh->CompactHeightField))
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not erode.");
				return false;
			}

			// (Optional) Mark areas.
#if 0
			const ConvexVolume* vols = m_geom->getConvexVolumes();
			for (int i = 0; i < m_geom->getConvexVolumeCount(); ++i)
			{
				rcMarkConvexPolyArea(&dummyContext, vols[i].verts, vols[i].nverts, vols[i].hmin, vols[i].hmax, (unsigned char)vols[i].area, *navMesh->CompactHeightField);
			}
#endif

			// Partition the heightfield so that we can use simple algorithm later to triangulate the walkable areas.
			// There are 3 martitioning methods, each with some pros and cons:
			// 1) Watershed partitioning
			//   - the classic Recast partitioning
			//   - creates the nicest tessellation
			//   - usually slowest
			//   - partitions the heightfield into nice regions without holes or overlaps
			//   - the are some corner cases where this method creates produces holes and overlaps
			//      - holes may appear when a small obstacles is close to large open area (triangulation can handle this)
			//      - overlaps may occur if you have narrow spiral corridors (i.e stairs), this make triangulation to fail
			//   * generally the best choice if you precompute the nacmesh, use this if you have large open areas
			// 2) Monotone partioning
			//   - fastest
			//   - partitions the heightfield into regions without holes and overlaps (guaranteed)
			//   - creates long thin polygons, which sometimes causes paths with detours
			//   * use this if you want fast navmesh generation
			// 3) Layer partitoining
			//   - quite fast
			//   - partitions the heighfield into non-overlapping regions
			//   - relies on the triangulation code to cope with holes (thus slower than monotone partitioning)
			//   - produces better triangles than monotone partitioning
			//   - does not have the corner cases of watershed partitioning
			//   - can be slow and create a bit ugly tessellation (still better than monotone)
			//     if you have large open areas with small obstacles (not a problem if you use tiles)
			//   * good choice to use for tiled navmesh with medium and small sized tiles

			if (settings->PartitionType == NavigationPartitionType_Watershed)
			{
				// Prepare for region partitioning, by calculating distance field along the walkable surface.
				if (!rcBuildDistanceField(&dummyContext, *navMesh->CompactHeightField))
				{
					dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not build distance field.");
					return false;
				}

				// Partition the walkable surface into simple regions without holes.
				if (!rcBuildRegions(&dummyContext, *navMesh->CompactHeightField, 0, config.minRegionArea, config.mergeRegionArea))
				{
					dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not build watershed regions.");
					return false;
				}
			}
			else if (settings->PartitionType == NavigationPartitionType_Monotone)
			{
				// Partition the walkable surface into simple regions without holes.
				// Monotone partitioning does not need distancefield.
				if (!rcBuildRegionsMonotone(&dummyContext, *navMesh->CompactHeightField, 0, config.minRegionArea, config.mergeRegionArea))
				{
					dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not build monotone regions.");
					return false;
				}
			}
			else // NavigationPartitionType_Layers
			{
				// Partition the walkable surface into simple regions without holes.
				if (!rcBuildLayerRegions(&dummyContext, *navMesh->CompactHeightField, 0, config.minRegionArea))
				{
					dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not build layer regions.");
					return false;
				}
			}
		}

		// Step 5. Trace and simplify region contours.
		{
			// Create contours.
			navMesh->ContourSet = rcAllocContourSet();
			if (!navMesh->ContourSet)
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Out of memory 'cset'.");
				return false;
			}
			if (!rcBuildContours(&dummyContext, *navMesh->CompactHeightField, config.maxSimplificationError, config.maxEdgeLen, *navMesh->ContourSet))
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not create contours.");
				return false;
			}
		}

		// Step 6. Build polygons mesh from contours.
		{
			// Build polygon navmesh from the contours.
			navMesh->PolyMesh = rcAllocPolyMesh();
			if (!navMesh->PolyMesh)
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Out of memory 'pmesh'.");
				return false;
			}
			if (!rcBuildPolyMesh(&dummyContext, *navMesh->ContourSet, config.maxVertsPerPoly, *navMesh->PolyMesh))
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not triangulate contours.");
				return false;
			}
		}

		// Step 7. Create detail mesh which allows to access approximate height on each polygon.
		{
			navMesh->PolyMeshDetail = rcAllocPolyMeshDetail();
			if (!navMesh->PolyMeshDetail)
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Out of memory 'pmdtl'.");
				return false;
			}

			if (!rcBuildPolyMeshDetail(&dummyContext, *navMesh->PolyMesh, *navMesh->CompactHeightField, config.detailSampleDist, config.detailSampleMaxError, *navMesh->PolyMeshDetail))
			{
				dummyContext.log(RC_LOG_ERROR, "buildNavigation: Could not build detail mesh.");
				return false;
			}

#if 0
			if (!m_keepInterResults)
			{
				rcFreeCompactHeightfield(navMesh->CompactHeightField);
				navMesh->CompactHeightField = 0;
				rcFreeContourSet(navMesh->ContourSet);
				navMesh->ContourSet = 0;
			}
#endif
		}

		// At this point the navigation mesh data is ready, you can access it from m_pmesh.
		// See duDebugDrawPolyMesh or dtCreateNavMeshData as examples how to access the data.

		// (Optional) Step 8. Create Detour data from Recast poly mesh.
		{
			// The GUI may allow more max points per polygon than Detour can handle.
			// Only build the detour navmesh if we do not exceed the limit.
			if (config.maxVertsPerPoly <= DT_VERTS_PER_POLYGON)
			{
				unsigned char* navData = 0;
				int navDataSize = 0;

				// Update poly flags from areas.
				for (int i = 0; i < navMesh->PolyMesh->npolys; ++i)
				{
					if (navMesh->PolyMesh->areas[i] == RC_WALKABLE_AREA)
					{
						navMesh->PolyMesh->areas[i] = POLYAREA_GROUND;
					}

					if (navMesh->PolyMesh->areas[i] == POLYAREA_GROUND
						|| navMesh->PolyMesh->areas[i] == POLYAREA_GRASS
						|| navMesh->PolyMesh->areas[i] == POLYAREA_ROAD)
					{
						navMesh->PolyMesh->flags[i] = POLYFLAGS_WALK;
					}
					else if (navMesh->PolyMesh->areas[i] == POLYAREA_WATER)
					{
						navMesh->PolyMesh->flags[i] = POLYFLAGS_SWIM;
					}
					else if (navMesh->PolyMesh->areas[i] == POLYAREA_DOOR)
					{
						navMesh->PolyMesh->flags[i] = POLYFLAGS_WALK | POLYFLAGS_DOOR;
					}
				}

				dtNavMeshCreateParams params;
				memset(&params, 0, sizeof(params));
				params.verts = navMesh->PolyMesh->verts;
				params.vertCount = navMesh->PolyMesh->nverts;
				params.polys = navMesh->PolyMesh->polys;
				params.polyAreas = navMesh->PolyMesh->areas;
				params.polyFlags = navMesh->PolyMesh->flags;
				params.polyCount = navMesh->PolyMesh->npolys;
				params.nvp = navMesh->PolyMesh->nvp;
				params.detailMeshes = navMesh->PolyMeshDetail->meshes;
				params.detailVerts = navMesh->PolyMeshDetail->verts;
				params.detailVertsCount = navMesh->PolyMeshDetail->nverts;
				params.detailTris = navMesh->PolyMeshDetail->tris;
				params.detailTriCount = navMesh->PolyMeshDetail->ntris;

				// TODO(yarik): Add OffMeshConnections
				// NOTE(yarik): OffMeshConnections are manually added connections between polygons/regions
				params.offMeshConVerts = 0;
				params.offMeshConRad = 0;
				params.offMeshConDir = 0;
				params.offMeshConAreas = 0;
				params.offMeshConFlags = 0;
				params.offMeshConUserID = 0;
				params.offMeshConCount = 0;
				
				params.walkableHeight = settings->AgentHeight;
				params.walkableRadius = settings->AgentRadius;
				params.walkableClimb = settings->AgentMaxClimb;
				rcVcopy(params.bmin, navMesh->PolyMesh->bmin);
				rcVcopy(params.bmax, navMesh->PolyMesh->bmax);
				params.cs = config.cs;
				params.ch = config.ch;
				params.buildBvTree = true;

				if (!dtCreateNavMeshData(&params, &navData, &navDataSize))
				{
					dummyContext.log(RC_LOG_ERROR, "Could not build Detour navmesh.");
					return false;
				}

				navMesh->NavMesh = dtAllocNavMesh();
				if (!navMesh->NavMesh)
				{
					dtFree(navData);
					dummyContext.log(RC_LOG_ERROR, "Could not create Detour navmesh");
					return false;
				}

				dtStatus status;

				status = navMesh->NavMesh->init(navData, navDataSize, DT_TILE_FREE_DATA);
				if (dtStatusFailed(status))
				{
					dtFree(navData);
					dummyContext.log(RC_LOG_ERROR, "Could not init Detour navmesh");
					return false;
				}

				navMesh->NavMeshQuery = dtAllocNavMeshQuery();
				status = navMesh->NavMeshQuery->init(navMesh->NavMesh, 2048);
				if (dtStatusFailed(status))
				{
					dummyContext.log(RC_LOG_ERROR, "Could not init Detour navmesh query");
					return false;
				}
			}
		}

		dummyContext.stopTimer(RC_TIMER_TOTAL);

#if 0
		// Show performance stats.
		duLogBuildTimes(dummyContext, dummyContext.getAccumulatedTime(RC_TIMER_TOTAL));
		dummyContext.log(RC_LOG_PROGRESS, ">> Polymesh: %d vertices  %d polygons", navMesh->PolyMesh->nverts, navMesh->PolyMesh->npolys);

		m_totalBuildTimeMs = dummyContext.getAccumulatedTime(RC_TIMER_TOTAL) / 1000.0f;
#endif
	}

	return navMesh;
}

Mesh Navigation_UploadPolyMeshDetailToGpu(NavMesh* navMesh)
{
	Mesh polyMeshDetailMesh = Mesh{};
	polyMeshDetailMesh.IndexCount = navMesh->PolyMeshDetail->ntris * 3;
	polyMeshDetailMesh.VertexCount = navMesh->PolyMeshDetail->nverts;

	VertexIndex* indices = ALLOC(g_GameMemory.FrameArena, VertexIndex, polyMeshDetailMesh.IndexCount);
	GeometryVertex* geometry = ALLOC(g_GameMemory.FrameArena, GeometryVertex, polyMeshDetailMesh.VertexCount);

	i32 verticesProcessed = 0;
	i32 indicesProcessed = 0;

	// NOTE(yarik): RecastDemo/Source/RecastDebugDraw.cpp: line 970
	for (i32 i = 0; i < navMesh->PolyMeshDetail->nmeshes; i++)
	{
		u32* rcMesh = &navMesh->PolyMeshDetail->meshes[i * 4];
		u32 bverts = rcMesh[0]; // NOTE(yarik): I have no fucking idea what 'b' prefix means... 'buffer' maybe???
		u32 btris = rcMesh[2];
		u32 vertsCount = rcMesh[1];
		i32 trisCount = (i32)rcMesh[3];
		f32* meshVertices = &navMesh->PolyMeshDetail->verts[bverts * 3];
		u8* meshTriangles = &navMesh->PolyMeshDetail->tris[btris * 4];

		for (i32 i = 0; i < vertsCount; i++)
		{
			geometry[verticesProcessed + i].Position = *(glm::vec3*)&meshVertices[i * 3];
			geometry[verticesProcessed + i].Normal = {};
			geometry[verticesProcessed + i].UV = glm::vec2(0.0f, 1.0f);
		}

		i32 indicesOffset = verticesProcessed;
		verticesProcessed += vertsCount;

		for (i32 j = 0; j < trisCount; j++)
		{
			u8* triangle = &meshTriangles[j * 4];

			indices[indicesProcessed + j * 3 + 0] = triangle[0] + indicesOffset;
			indices[indicesProcessed + j * 3 + 1] = triangle[1] + indicesOffset;
			indices[indicesProcessed + j * 3 + 2] = triangle[2] + indicesOffset;
		}

		u64 indicesCount = trisCount * 3;
		indicesProcessed += indicesCount;
	}

	// NOTE(yarik): Vertex Normals
	i32 trianglesCount = navMesh->PolyMeshDetail->ntris;
	for (i32 i = 0; i < trianglesCount; i++)
	{
		GeometryVertex* v0 = &geometry[indices[i * 3 + 0]];
		GeometryVertex* v1 = &geometry[indices[i * 3 + 1]];
		GeometryVertex* v2 = &geometry[indices[i * 3 + 2]];

		glm::vec3 edge0 = v1->Position - v0->Position;
		glm::vec3 edge1 = v2->Position - v0->Position;
		glm::vec3 normal = glm::cross(edge0, edge1);
		normal = glm::normalize(normal);

		v0->Normal = normal;
		v1->Normal = normal;
		v2->Normal = normal;
	}

	Assert(indicesProcessed == polyMeshDetailMesh.IndexCount);
	Assert(verticesProcessed == polyMeshDetailMesh.VertexCount);

	Renderer_UploadMesh(&polyMeshDetailMesh, geometry, polyMeshDetailMesh.VertexCount, indices, polyMeshDetailMesh.IndexCount);

	return polyMeshDetailMesh;
}

// TODO(yarik): Introduce & Return error codes
NavigationPath Navigation_FindPath(glm::vec3 start, glm::vec3 end)
{
	World* world = (World*)g_GameMemory.World;
	NavMesh* navMesh = world->NavMesh;

	dtQueryFilter filter = {};
	filter.setIncludeFlags(0xffff);
	filter.setExcludeFlags(0);

	f32 searchBox[3] = { 2, 4, 2 };

	dtPolyRef startPoly;
	f32 startNearest[3];
	navMesh->NavMeshQuery->findNearestPoly((f32*)&start, searchBox, &filter, &startPoly, startNearest);

	dtPolyRef endPoly;
	f32 endNearest[3];
	navMesh->NavMeshQuery->findNearestPoly((f32*)&end, searchBox, &filter, &endPoly, endNearest);

	dtPolyRef* polyPath = ALLOC(g_GameMemory.FrameArena, dtPolyRef, ENTITY_AI_MAX_PATH_COUNT);
	i32 polyCount;
	navMesh->NavMeshQuery->findPath(startPoly, endPoly, startNearest, endNearest, &filter, polyPath, &polyCount, ENTITY_AI_MAX_PATH_COUNT);

	NavigationPath straightPath = NavigationPath{};
	straightPath.Positions = (glm::vec3*)Pool_Alloc(s_NavigationPathPool, s_NavigationPathPool->ChunkSize);

	u8 straightFlags[ENTITY_AI_MAX_PATH_COUNT];
	dtPolyRef straightPolys[ENTITY_AI_MAX_PATH_COUNT];
	navMesh->NavMeshQuery->findStraightPath(
		startNearest, endNearest,
		polyPath, polyCount,
		(f32*)straightPath.Positions,
		straightFlags,
		straightPolys,
		(i32*)&straightPath.Count,
		ENTITY_AI_MAX_PATH_COUNT);

	return straightPath;
}

void Navigation_FreePath(NavigationPath navigationPath)
{
	if (navigationPath.Count > 0
		&& navigationPath.Positions != nullptr)
	{
		Pool_Free(s_NavigationPathPool, navigationPath.Positions);
	}
}

// [ ] Add Convex Volumes
// [ ] Add Off Mesh Connections
// [ ] Cache BIG Mesh