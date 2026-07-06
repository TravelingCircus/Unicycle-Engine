#pragma once
#include <Common.h>
#include <Platform.h>
#include "Assets.h"
#include <Recast.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshQuery.h>

enum NavigationPartitionType
{
	NavigationPartitionType_Watershed,
	NavigationPartitionType_Monotone,
	NavigationPartitionType_Layers,
};

struct NavigationSettings
{
	float CellSize;
	float CellHeight;

	float AgentHeight;
	float AgentRadius;
	float AgentMaxClimb;
	float AgentMaxSlope;

	float RegionMinSize;
	float RegionMergeSize;

	float EdgeMaxLen;
	float EdgeMaxError;

	float VertsPerPoly;

	float DetailSampleDist;
	float DetailSampleMaxError;

	NavigationPartitionType PartitionType;

	bool FilterLowHangingObstacles;
	bool FilterLedgeSpans;
	bool FilterWalkableLowHeightSpans;
};

/// These are just sample areas to use consistent values across the samples.
/// The user should specify these base on his needs.
enum PolyAreas
{
	POLYAREA_GROUND,
	POLYAREA_WATER,
	POLYAREA_ROAD,
	POLYAREA_DOOR,
	POLYAREA_GRASS,
	POLYAREA_JUMP
};

enum PolyFlags
{
	POLYFLAGS_WALK = BIT(1),		// Ability to walk (ground, grass, road)
	POLYFLAGS_SWIM = BIT(2),		// Ability to swim (water).
	POLYFLAGS_DOOR = BIT(3),		// Ability to move through doors.
	POLYFLAGS_JUMP = BIT(4),		// Ability to jump.
	POLYFLAGS_OFFMESH = BIT(5),		// Off-Mesh Polygon
	POLYFLAGS_DISABLED = BIT(6),	// Disabled polygon
	POLYFLAGS_ALL = 0xffff			// All abilities.
};

// NOTE(yarik): Connection is two points A and B. If it's unidirectional, then it is A -> B.
typedef u8 OffMeshConnectionDirection;
enum OffMeshConnectionDirection_
{
	OffMeshConnectionDirection_Unidirectional = 0,
	OffMeshConnectionDirection_Bidirectional = DT_OFFMESH_CON_BIDIR,
};

// NOTE(yarik): Connections array should be size of ConnectionsCount * 2, Radii and Directions arrays - size of ConnectionsCount.
struct OffMeshConnections
{
	u64 ConnectionsCount;
	f32* ConnectionsRadii;
	glm::vec3* Connections;
	OffMeshConnectionDirection* ConnectionsDirections;
};

struct NavMesh
{
	NavigationSettings Settings;

	u8* TriangleAreas;
	rcHeightfield* HeightField;
	rcCompactHeightfield* CompactHeightField;
	rcContourSet* ContourSet;
	rcPolyMesh* PolyMesh;
	rcPolyMeshDetail* PolyMeshDetail;

	dtNavMesh* NavMesh;
	dtNavMeshQuery* NavMeshQuery;
};

struct NavigationPath
{
	u64 Count;
	glm::vec3* Positions;
};

void Navigation_Init(GameMemory* gameMemory);
bool Navigation_BuildNavMeshRecast(NavigationSettings* settings, f32* vertices, u64 verticesCount, i32* indices, u64 trianglesCount, NavMesh* outNavMesh);
bool Navigation_BuildNavMeshDetour(NavigationSettings* settings, OffMeshConnections offMesh, NavMesh* recastNavMesh, NavMesh* outNavMesh);
NavMesh* Navigation_BuildNavMesh(NavigationSettings* settings, EntityHandle rootId);
Mesh Navigation_UploadPolyMeshDetailToGpu(NavMesh* navMesh);

NavigationPath Navigation_FindPath(glm::vec3 start, glm::vec3 end);
void Navigation_FreePath(NavigationPath* navigationPath);