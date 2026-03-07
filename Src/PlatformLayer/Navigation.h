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
	POLYFLAGS_WALK = Bit(1),		// Ability to walk (ground, grass, road)
	POLYFLAGS_SWIM = Bit(2),		// Ability to swim (water).
	POLYFLAGS_DOOR = Bit(3),		// Ability to move through doors.
	POLYFLAGS_JUMP = Bit(4),		// Ability to jump.
	POLYFLAGS_DISABLED = Bit(5),	// Disabled polygon
	POLYFLAGS_ALL = 0xffff			// All abilities.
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

	bool DrawBigMesh;
	Mesh BigMesh;

	bool DrawPolyMeshDetail;
	Mesh PolyMeshDetailMesh;
};

void Navigation_Init(GameMemory* gameMemory);
NavMesh* Navigation_BuildNavMesh(EntityId rootId, NavigationSettings* settings);