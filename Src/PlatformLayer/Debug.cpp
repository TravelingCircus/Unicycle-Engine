#include "Debug.h"
#include "Entity.h"
#include "Rendering.h"
#include "Navigation.h"
#include <imgui.h>

extern IdPickBuffer _idPickBuffer;

void DrawHierarchyNodeRecursive(EntityId entityId, Debug* debug, GameMemory* gameMemory)
{
    Entity* entity = Entity_Get(entityId);

    char* entityName = Str_ToCStr(entity->Name, gameMemory->FrameArena);

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_None;
    flags |= ImGuiTreeNodeFlags_DefaultOpen;
    flags |= ImGuiTreeNodeFlags_OpenOnArrow;
    flags |= ImGuiTreeNodeFlags_SpanAvailWidth;
    flags |= ImGuiTreeNodeFlags_OpenOnDoubleClick;
    if (entity->FirstChild == 0) flags |= ImGuiTreeNodeFlags_Leaf;
    if (entity->Id == debug->SelectedEntity) flags |= ImGuiTreeNodeFlags_Selected;

    // Draw Tree Node
    {
        if (!entity->Enabled) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.5f, 0.5f, 1.0f));
       
        bool nodeOpen = ImGui::TreeNodeEx(entityName, flags);
    
        // NOTE(yarik): Should be called between ImGui::TreeNodeEx
        //              and ImGui::TreePop to function properly
        if (ImGui::IsItemFocused())
        {
            debug->SelectedEntity = entity->Id;
        }

        if (nodeOpen)
        {
            if (entity->FirstChild != 0)
            {
                DrawHierarchyNodeRecursive(entity->FirstChild, debug, gameMemory);
            }

            ImGui::TreePop();
        }

        if (!entity->Enabled) ImGui::PopStyleColor();
    }

    if (entity->NextSibling != 0)
    {
        DrawHierarchyNodeRecursive(entity->NextSibling, debug, gameMemory);
    }
}

void Debug_Update(GameMemory* gameMemory)
{
    Debug* debug = (Debug*)gameMemory->Debug;

    // Entity Selection
    {
        if (!ImGui::GetIO().WantCaptureMouse
            && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            EntityId entityUnderCursor = *_idPickBuffer.MappedBuffer;
            debug->SelectedEntity = entityUnderCursor;
        }
    }

    // World(Entities) Info
    {
        ImGui::Begin("World Info");

        Entities* world = (Entities*)gameMemory->Entities;

        ImGui::Text("Entities Count: %llu", world->EntitiesCount);
        ImGui::Text("Next Free Slot: %llu", world->NextFreeSlot);
        ImGui::Text("First Top Lebel Entity: %llu", world->FirstTopLevelEntity);

        ImGui::End();
    }

    // Entities Hierarchy
    {
        ImGui::Begin("Entities");

        Entities* world = (Entities*)gameMemory->Entities;
        if (world->FirstTopLevelEntity)
        {
            DrawHierarchyNodeRecursive(world->FirstTopLevelEntity, debug, gameMemory);
        }

        if (ImGui::BeginPopupContextWindow())
        {
            if (ImGui::Button("Remove Entity"))
            {
                Entity_Remove(debug->SelectedEntity);
                debug->SelectedEntity = 0;
                ImGui::CloseCurrentPopup();
            }

            if (ImGui::Button("Remove Parent (Currently doesn't preserve world transform)"))
            {
                Entity_SetParent(debug->SelectedEntity, 0);
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }

        ImGui::End();
    }

    // Entity Inspector
    {
        ImGui::Begin("Inspector");

        // NOTE(yarik): Does some magic to remove empty space after inputs
        ImGui::PushItemWidth(-FLT_MIN);

        if (debug->SelectedEntity != 0)
        {
            Entity* selectedEntity = Entity_Get(debug->SelectedEntity);

            // Entity Id
            {
                ImGui::Text("Id: %llu (%#010x)", selectedEntity->Id, selectedEntity->Id);
            }
            
            // Name Field
            {
                char* entityNameZ = Str_ToCStr(selectedEntity->Name, gameMemory->FrameArena);
                ImGui::Text("Name: %s", entityNameZ);
            }

            // Entity Type
            {
                char* entityTypeZ;
                switch (selectedEntity->Type)
                {
                    case EntityType_Nil:
                        entityTypeZ = "Nil";
                        break;
                    case EntityType_Player:
                        entityTypeZ = "Player";
                        break;
                    case EntityType_Target:
                        entityTypeZ = "Target";
                        break;
                    case EntityType_Geometry:
                        entityTypeZ = "Geometry";
                        break;
                    default:
                        entityTypeZ = "CASE NOT IMPLEMENTED";
                        Assert(false && "Case for Entity Type isn't implemented");
                        break;
                }

                ImGui::Text("Type: %s", entityTypeZ);
            }

            // Enabled
            {
                ImGui::Text("Enabled:");
                ImGui::SameLine();
                ImGui::Checkbox("##EntityEnabled", &selectedEntity->Enabled);
            }

            ImGui::NewLine();

            // Transform
            {
                // Local Position
                {
                    ImGui::Text("Position");
                    float* positionPointer = reinterpret_cast<float*>(&selectedEntity->Position);
                    ImGui::DragFloat3("##Position", positionPointer, 0.1f, 0.0f, 0.0f, "%.3f");
                }

                // Local Rotation
                {
                    ImGui::Text("Rotation (Quaternion)");
                    float* rotationPointer = reinterpret_cast<float*>(&selectedEntity->Rotation);
                    ImGui::DragFloat4("##Rotation", rotationPointer, 0.1f, 0.0f, 0.0f, "%.3f");
                }

                // Local Scale
                {
                    ImGui::Text("Scale");
                    float* scalePointer = reinterpret_cast<float*>(&selectedEntity->Scale);
                    ImGui::DragFloat3("##Scale", scalePointer, 0.1f, 0, 0, "%.3f");
                }

                ImGui::NewLine();

                // Local Transform Matrix
                {
                    ImGui::Text("Transform Matrix (Read Only)");

                    glm::mat4x4 localMatrix = Entity_GetLocalTransform(debug->SelectedEntity);
                    f32* row1 = (f32*)&localMatrix[0];
                    f32* row2 = (f32*)&localMatrix[1];
                    f32* row3 = (f32*)&localMatrix[2];
                    f32* row4 = (f32*)&localMatrix[3];
                    ImGui::InputFloat4("##LocalMatrixRow1", row1, "%.3f", ImGuiInputTextFlags_ReadOnly);
                    ImGui::InputFloat4("##LocalMatrixRow2", row2, "%.3f", ImGuiInputTextFlags_ReadOnly);
                    ImGui::InputFloat4("##LocalMatrixRow3", row3, "%.3f", ImGuiInputTextFlags_ReadOnly);
                    ImGui::InputFloat4("##LocalMatrixRow4", row4, "%.3f", ImGuiInputTextFlags_ReadOnly);
                }

                ImGui::NewLine();

                // World Transform Matrix
                {
                    ImGui::Text("World Transform Matrix (Read Only)");

                    glm::mat4x4 worldMatrix = Entity_GetGlobalTransform(debug->SelectedEntity);
                    f32* row1 = (f32*)&worldMatrix[0];
                    f32* row2 = (f32*)&worldMatrix[1];
                    f32* row3 = (f32*)&worldMatrix[2];
                    f32* row4 = (f32*)&worldMatrix[3];
                    ImGui::InputFloat4("##WorldMatrixRow1", row1, "%.3f", ImGuiInputTextFlags_ReadOnly);
                    ImGui::InputFloat4("##WorldMatrixRow2", row2, "%.3f", ImGuiInputTextFlags_ReadOnly);
                    ImGui::InputFloat4("##WorldMatrixRow3", row3, "%.3f", ImGuiInputTextFlags_ReadOnly);
                    ImGui::InputFloat4("##WorldMatrixRow4", row4, "%.3f", ImGuiInputTextFlags_ReadOnly);
                }
            }

            ImGui::NewLine();

            // Model
            {
                ImGui::Text("Model Id: %llu", selectedEntity->ModelId);
            }

            ImGui::NewLine();

            // Entity References
            {
                ImGui::Text("Parent Id: %llu", selectedEntity->Parent);
                ImGui::Text("First Child Id: %llu", selectedEntity->FirstChild);
                ImGui::Text("Prev Sibling Id: %llu", selectedEntity->PrevSibling);
                ImGui::Text("Next Sibling Id: %llu", selectedEntity->NextSibling);
            }
        }

        // NOTE(yarik): Need to pop after doing magic
        ImGui::PopItemWidth();

        ImGui::End();
    }

    // Navigation
    {
        ImGui::Begin("Navigation");

        NavigationSettings* settings = (NavigationSettings*)gameMemory->NavigationSettings;

        ImGui::Text("Rasterization");
        ImGui::SliderFloat("Cell Size",                 &settings->CellSize,                0.05f,  3.0f,   "%.2f");
        ImGui::SliderFloat("Cell Height",               &settings->CellHeight,              0.05f,  3.0f,   "%.2f");

        i32 sizeX = 0;
        i32 sizeZ = 0;
        i32 bakedSizeX = 0;
        i32 bakedSizeZ = 0;
        if (gameMemory->NavMesh)
        {
            NavMesh* navMesh = (NavMesh*)gameMemory->NavMesh;
            bakedSizeX = (i32)((navMesh->HeightField->bmax[0] - navMesh->HeightField->bmin[0]) / navMesh->HeightField->cs + 0.5f);
            bakedSizeZ = (i32)((navMesh->HeightField->bmax[2] - navMesh->HeightField->bmin[2]) / navMesh->HeightField->cs + 0.5f);
            sizeX = (i32)((navMesh->HeightField->bmax[0] - navMesh->HeightField->bmin[0]) / settings->CellSize + 0.5f);
            sizeZ = (i32)((navMesh->HeightField->bmax[2] - navMesh->HeightField->bmin[2]) / settings->CellSize + 0.5f);
        }
        ImGui::Text("Grid Size: %d x %d", sizeX, sizeZ);
        ImGui::Text("Baked Grid Size: %d x %d", bakedSizeX, bakedSizeZ);

        ImGui::Text("Agent");
        ImGui::SliderFloat("Height",                    &settings->AgentHeight,             0.05f,  5.0f,   "%.2f");
        ImGui::SliderFloat("Radius",                    &settings->AgentRadius,             0.05f,  5.0f,   "%.2f");
        ImGui::SliderFloat("Max Climb",                 &settings->AgentMaxClimb,           0.05f,  5.0f,   "%.2f");
        ImGui::SliderFloat("Max Slope",                 &settings->AgentMaxSlope,           0.0f,   90.0f,  "%.0f");

        ImGui::Text("Region");
        ImGui::SliderFloat("Min Region Size",           &settings->RegionMinSize,           0.0f,   150.0f, "%.0f");
        ImGui::SliderFloat("Merged Region Size",        &settings->RegionMergeSize,         0.0f,   150.0f, "%.0f");

        ImGui::Text("Partitioning");
        ImGui::RadioButton("Watershed",                 (int*)&settings->PartitionType,     NavigationPartitionType_Watershed);
        ImGui::RadioButton("Monotone",                  (int*)&settings->PartitionType,     NavigationPartitionType_Monotone);
        ImGui::RadioButton("Layers",                    (int*)&settings->PartitionType,     NavigationPartitionType_Layers);

        ImGui::Text("Filtering");
        ImGui::Checkbox("Low Hanging Obstacles",        &settings->FilterLowHangingObstacles);
        ImGui::Checkbox("Ledge Spans",                  &settings->FilterLedgeSpans);
        ImGui::Checkbox("Walkable Low Height Spans",    &settings->FilterWalkableLowHeightSpans);

        ImGui::Text("Polygonization");
        ImGui::SliderFloat("Max Edge Length",           &settings->EdgeMaxLen,              0.0f,   50.0f,  "%.0f");
        ImGui::SliderFloat("Max Edge Error",            &settings->EdgeMaxError,            0.1f,   3.0f,   "%.1f");
        ImGui::SliderFloat("Vertices Per Polygon",      &settings->VertsPerPoly,            3.0f,   6.0f,   "%.0f");

        ImGui::Text("Detail Mesh");
        ImGui::SliderFloat("Sample Distance",           &settings->DetailSampleDist,        0.0f,   16.0f,   "%.0f");
        ImGui::SliderFloat("Max Sample Error",          &settings->DetailSampleMaxError,    0.0f,   16.0f,   "%.0f");

        ImGui::NewLine();

        if (ImGui::Button("Build Nav Mesh"))
        {
            EntityId sceneRoot = 1;
            NavMesh* navMesh = Navigation_BuildNavMesh(sceneRoot, settings);
            navMesh->DrawPolyMeshDetail = true;

            navMesh->PolyMeshDetailMesh = {};
            navMesh->PolyMeshDetailMesh.IndexCount = navMesh->PolyMeshDetail->ntris * 3;
            navMesh->PolyMeshDetailMesh.VertexCount = navMesh->PolyMeshDetail->nverts;

            VertexIndex* indices = (VertexIndex*)Memory::Arena_Alloc(gameMemory->FrameArena, sizeof(VertexIndex) * navMesh->PolyMeshDetailMesh.IndexCount);
            GeometryVertex* geometry = (GeometryVertex*)Memory::Arena_Alloc(gameMemory->FrameArena, sizeof(GeometryVertex) * navMesh->PolyMeshDetailMesh.VertexCount);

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

            Assert(indicesProcessed == navMesh->PolyMeshDetailMesh.IndexCount);
            Assert(verticesProcessed == navMesh->PolyMeshDetailMesh.VertexCount);

            UploadMesh(&navMesh->PolyMeshDetailMesh, geometry, navMesh->PolyMeshDetailMesh.VertexCount, indices, navMesh->PolyMeshDetailMesh.IndexCount);

            gameMemory->NavMesh = navMesh;
        }

        ImGui::NewLine();

        if (gameMemory->NavMesh)
        {
            NavMesh* navMesh = (NavMesh*)gameMemory->NavMesh;

            ImGui::Text("Generated Nav Mesh");
            {
                ImGui::Checkbox("Draw BIG Mesh", &navMesh->DrawBigMesh);
                ImGui::Checkbox("Draw PolyMeshDetail", &navMesh->DrawPolyMeshDetail);

                ImGui::NewLine();

                ImGui::Text("Height Field");
                {
                    ImGui::Text("Cell Size: %.2f", navMesh->HeightField->cs);
                    ImGui::Text("Cell Height: %.2f", navMesh->HeightField->ch);
                    ImGui::Text("Size(W x H): %d x %d", navMesh->HeightField->width, navMesh->HeightField->height);
                    ImGui::Text("World Space Bounds (MIN): %f %f %f", navMesh->HeightField->bmin[0], navMesh->HeightField->bmin[1], navMesh->HeightField->bmin[2]);
                    ImGui::Text("World Space Bounds (MAX): %f %f %f", navMesh->HeightField->bmax[0], navMesh->HeightField->bmax[1], navMesh->HeightField->bmax[2]);
                }

                ImGui::NewLine();

                ImGui::Text("Poly Mesh");
                {
                    ImGui::Text("Number of vertices: %d", navMesh->PolyMesh->nverts);
                    ImGui::Text("Number of polygons: %d", navMesh->PolyMesh->npolys);
                    ImGui::Text("Number of polygons (MAX): %d", navMesh->PolyMesh->maxpolys);
                    ImGui::Text("Max Vertices per Polygon: %d", navMesh->PolyMesh->nvp);
                    ImGui::Text("World Space Bounds (MIN): %f %f %f", navMesh->PolyMesh->bmin[0], navMesh->PolyMesh->bmin[1], navMesh->PolyMesh->bmin[2]);
                    ImGui::Text("World Space Bounds (MAX): %f %f %f", navMesh->PolyMesh->bmax[0], navMesh->PolyMesh->bmax[1], navMesh->PolyMesh->bmax[2]);
                    ImGui::Text("Cell Size: %.2f", navMesh->PolyMesh->cs);
                    ImGui::Text("Cell Height: %.2f", navMesh->PolyMesh->ch);
                    ImGui::Text("AABB Border Size: %d", navMesh->PolyMesh->borderSize);
                    ImGui::Text("Max Edges Error In Mesh: %.2f", navMesh->PolyMesh->maxEdgeError);
                }

                ImGui::NewLine();

                ImGui::Text("Poly Mesh Detail");
                {
                    ImGui::Text("Number of Meshes: %d", navMesh->PolyMeshDetail->nmeshes);
                    ImGui::Text("Number of Vertices: %d", navMesh->PolyMeshDetail->nverts);
                    ImGui::Text("Number of Triangles: %d", navMesh->PolyMeshDetail->ntris);
                    ImGui::Text("Number of Indices: %d", navMesh->PolyMeshDetail->ntris * 3);
                }
            }

        }

        ImGui::End();
    }
}