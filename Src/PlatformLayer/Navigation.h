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