#include "Utils.h"
#include "Platform.h"

extern GameMemory g_GameMemory;

u64 Random_U64() // SplitMix64
{
    u64 z = (g_GameMemory.RandomState += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

glm::vec3 IntersectPlaneRay(Plane* plane, Ray* ray)
{
    const float EPSILON = 1e-6f;

    float denom = glm::dot(ray->Direction, plane->Normal);
    if (fabs(denom) < EPSILON) return glm::vec3(0.0f);

    float t = glm::dot(plane->Point - ray->Origin, plane->Normal) / denom;
    if (t < 0.0f) return glm::vec3(0.0f); // rejects instersections behind the ray's origin

    return ray->Origin + t * ray->Direction;
}

glm::vec3 ProjectPointOntoLine(glm::vec3 point, Line line)
{
	f32 magnitudeSquared = (line.Direction.x * line.Direction.x) + (line.Direction.y * line.Direction.y) + (line.Direction.z * line.Direction.z);
	glm::vec3 projected = line.Direction * (glm::dot(point - line.Point, line.Direction) / magnitudeSquared);
	return line.Point = projected;
}

f32 PointPlaneSignedDistance(glm::vec3 point, Plane* plane)
{
    glm::vec3 projected = ProjectPointOntoLine(point, { plane->Point, plane->Normal });
    return glm::length(projected) * glm::sign(glm::dot(projected, plane->Normal));
}

bool PointInTriangle(glm::vec2 p, glm::vec2 a, glm::vec2 b, glm::vec2 c)
{
    f32 c1 = Cross2D(b - a, p - a);
    f32 c2 = Cross2D(c - b, p - b);
    f32 c3 = Cross2D(a - c, p - c);

    bool hasNegative = c1 < 0.0f || c2 < 0.0f || c3 < 0.0f;
    bool hasPositive = c1 > 0.0f || c2 > 0.0f || c3 > 0.0f;
    
    return !(hasNegative && hasPositive);
}

bool Triangulate(glm::vec2* vertices, u32 vertexCount, glm::uvec3* triangles)
{
    enum VertexType
    {
        VertexType_Convex,
        VertexType_Reflex,
    };

    struct Vertex
    {
        u32 Index;
        VertexType Type;
        Vertex* Next;
        Vertex* Prev;
    };

    Marker marker = Arena_Marker(g_GameMemory.FrameArena);
    Vertex* polygon = ALLOC(g_GameMemory.FrameArena, Vertex, vertexCount);
    
    for (i32 i = 0; i < vertexCount; i++)
    {
        polygon[i].Index = i;
        polygon[i].Prev = &polygon[(i + vertexCount - 1) % vertexCount];
        polygon[i].Next = &polygon[(i + 1) % vertexCount];

        glm::vec2 a = vertices[(i + vertexCount - 1) % vertexCount];
        glm::vec2 b = vertices[i];
        glm::vec2 c = vertices[(i + 1) % vertexCount];

        bool isConvex = Cross2D(b-a, c-b) > 0;
        polygon[i].Type = isConvex
            ? VertexType_Convex
            : VertexType_Reflex;
    }

    u32 trigCount = 0;
    u32 remainingVertices = vertexCount;
    while (remainingVertices > 3)
    {
        bool foundEartip = false;
        Vertex* eartip = polygon;
        for (u32 i = 0; i < remainingVertices; i++)
        {
            if (eartip->Type == VertexType_Reflex)
            {
                eartip = eartip->Next;
                continue;
            }

            glm::vec2 a = vertices[eartip->Prev->Index];
            glm::vec2 b = vertices[eartip->Index];
            glm::vec2 c = vertices[eartip->Next->Index];

            bool containsReflex = false;
            Vertex* candidate = eartip->Next->Next;
            for (i32 j = 0; j < remainingVertices - 3; j++)
            {
                if (candidate->Type == VertexType_Reflex)
                {
                    containsReflex = PointInTriangle(vertices[candidate->Index], a, b, c);
                    if (containsReflex) break;
                }

                candidate = candidate->Next;
            }

            if (!containsReflex)
            {
                foundEartip = true;
                break;
            }

            eartip = eartip->Next;
        }
        if (!foundEartip) return false;

        Vertex* prev = eartip->Prev;
        Vertex* next = eartip->Next;

        if (eartip == polygon)
        {
            polygon = next;
        }

        triangles[trigCount++] = glm::uvec3(prev->Index, eartip->Index, next->Index);

        prev->Next = next;
        next->Prev = prev;

        remainingVertices--;

        if (prev->Type == VertexType_Reflex)
        {
            glm::vec2 a = vertices[prev->Prev->Index];
            glm::vec2 b = vertices[prev->Index];
            glm::vec2 c = vertices[prev->Next->Index];

            bool isConvex = Cross2D(b - a, c - b) > 0;
            prev->Type = isConvex
                ? VertexType_Convex
                : VertexType_Reflex;
        }

        if (next->Type == VertexType_Reflex)
        {
            glm::vec2 a = vertices[next->Prev->Index];
            glm::vec2 b = vertices[next->Index];
            glm::vec2 c = vertices[next->Next->Index];

            bool isConvex = Cross2D(b - a, c - b) > 0;
            next->Type = isConvex
                ? VertexType_Convex
                : VertexType_Reflex;
        }
    }

    triangles[trigCount++] = glm::uvec3(polygon->Prev->Index, polygon->Index, polygon->Next->Index);

    Arena_Free(g_GameMemory.FrameArena, marker);

    return trigCount == (vertexCount - 2);
}

bool PointInPolygon(glm::vec2 point, glm::vec2* vertices, u32 vertexCount, glm::uvec3* triangles)
{
    for (u32 i = 0; i < vertexCount-2; i++)
    {
        if (PointInTriangle(point, 
            vertices[triangles[i].x], 
            vertices[triangles[i].y], 
            vertices[triangles[i].z])) return true;
    }

    return false;
}