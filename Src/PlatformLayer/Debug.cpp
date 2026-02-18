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
    
    // Entities Hierarchy
    {
        ImGui::Begin("Entities");

        DrawHierarchyNodeRecursive(gameMemory->SceneRoot, debug, gameMemory);

        ImGui::End();
    }

    // Entity Inspector
    {
        ImGui::Begin("Inspector");

        if (debug->SelectedEntity != 0)
        {
            Entity* selectedEntity = Entity_Get(debug->SelectedEntity);

            // Transform
            if (ImGui::TreeNodeEx("Transform", ImGuiTreeNodeFlags_DefaultOpen))
            {
                ImGui::Text("Local Values");
            
                // Local Position
                {
                    float* positionPointer = reinterpret_cast<float*>(&selectedEntity->Position);
                    ImGui::DragFloat3("Position", positionPointer, 0.1f, 0.0f, 0.0f, "%.3f");
                }

                // Local Rotation
                {
                    float* rotationPointer = reinterpret_cast<float*>(&selectedEntity->Rotation);
                    ImGui::DragFloat4("Rotation", rotationPointer, 0.1f, 0.0f, 0.0f, "%.3f");
                }

                // Local Scale
                {
                    float* scalePointer = reinterpret_cast<float*>(&selectedEntity->Scale);
                    ImGui::DragFloat3("Scale", scalePointer, 0.1f, 0, 0, "%.3f");
                }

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

                ImGui::TreePop();
            }
        }

        ImGui::End();
    }
}