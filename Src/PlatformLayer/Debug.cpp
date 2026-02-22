#include "Debug.h"
#include "Entity.h"
#include "Rendering.h"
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

    if (!ImGui::GetIO().WantCaptureMouse
        && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        EntityId entityUnderCursor = *_idPickBuffer.MappedBuffer;
        debug->SelectedEntity = entityUnderCursor;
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
                    case EntityType_Geometry:
                        entityTypeZ = "Geometry";
                        break;
                    case EntityType_Player:
                        entityTypeZ = "Player";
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
                    float* positionPointer = reinterpret_cast<float*>(&selectedEntity->Transform.Position);
                    ImGui::DragFloat3("##Position", positionPointer, 0.1f, 0.0f, 0.0f, "%.3f");
                }

                // Local Rotation
                {
                    ImGui::Text("Rotation (Quaternion)");
                    float* rotationPointer = reinterpret_cast<float*>(&selectedEntity->Transform.Rotation);
                    ImGui::DragFloat4("##Rotation", rotationPointer, 0.1f, 0.0f, 0.0f, "%.3f");
                }

                // Local Scale
                {
                    ImGui::Text("Scale");
                    float* scalePointer = reinterpret_cast<float*>(&selectedEntity->Transform.Scale);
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

                    glm::mat4x4 worldMatrix = Entity_GetWorldTransform(debug->SelectedEntity);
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
}