#include <imgui_internal.h>
#include "Editor.h"
#include "Input.h"
#include "Entity.h"
#include "Physics.h"
#include "Rendering.h"
#include "Navigation.h"
#include "Serialization.h"
#include "AI.h"
#include "LLMPlanner.h"
#include "DecisionModel.h"
#include <imgui.h>
#include <DetourNavMesh.h>
#include <reactphysics3d/reactphysics3d.h>

extern GameMemory g_GameMemory;

String EditorWindowType_ToString(EditorWindowType value)
{
    switch (value)
    {
    case EditorWindowType_Invalid: return STR("Invalid"); break;

#define X(name, value) case EditorWindowType_##name : return STR(#name); break;
        EditorWindowType_VALUES()
#undef X
    default:
        {
            SDL_Log("Unknown editor window type");
            return STR("Unknown_EditorWindow_Type");
        } break;
    }
}

static bool Editor_ComboBox(const char* label, const char* preview)
{
    ImGuiContext& g = *GImGui;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems)
        return false;

    const ImGuiStyle& style = g.Style;
    const ImGuiID id = window->GetID(label);

    const float arrow_size = ImGui::GetFrameHeight();
    const ImVec2 label_size = ImGui::CalcTextSize(label, nullptr, true);
    const float w = ImGui::CalcItemWidth();

    const ImRect bb(
        window->DC.CursorPos,
        ImVec2(window->DC.CursorPos.x + w, window->DC.CursorPos.y + label_size.y + style.FramePadding.y * 2.0f));

    const ImRect total_bb(
        bb.Min,
        ImVec2(bb.Max.x + (label_size.x > 0.0f
            ? style.ItemInnerSpacing.x + label_size.x
            : 0.0f),
            bb.Max.y));

    ImGui::ItemSize(total_bb, style.FramePadding.y);
    if (!ImGui::ItemAdd(total_bb, id, &bb))
        return false;

    bool hovered, held;
    const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

    // Frame
    const ImU32 frame_col = ImGui::GetColorU32(
        hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg);

    const float value_x2 = bb.Max.x - arrow_size;

    ImGui::RenderNavCursor(bb, id);

    window->DrawList->AddRectFilled(
        bb.Min,
        ImVec2(value_x2, bb.Max.y),
        frame_col,
        style.FrameRounding,
        ImDrawFlags_RoundCornersLeft);

    // Arrow section
    window->DrawList->AddRectFilled(
        ImVec2(value_x2, bb.Min.y),
        bb.Max,
        ImGui::GetColorU32(hovered ? ImGuiCol_ButtonHovered : ImGuiCol_Button),
        style.FrameRounding,
        ImDrawFlags_RoundCornersRight);

    ImGui::RenderArrow(
        window->DrawList,
        ImVec2(value_x2 + style.FramePadding.y,
            bb.Min.y + style.FramePadding.y),
        ImGui::GetColorU32(ImGuiCol_Text),
        ImGuiDir_Down);

    ImGui::RenderFrameBorder(bb.Min, bb.Max, style.FrameRounding);

    // Preview text
    if (preview)
    {
        ImGui::RenderTextClipped(
            ImVec2(bb.Min.x + style.FramePadding.x, bb.Min.y + style.FramePadding.y),
            ImVec2(value_x2, bb.Max.y),
            preview,
            nullptr,
            nullptr);
    }

    // Label
    if (label_size.x > 0.0f)
    {
        ImGui::RenderText(
            ImVec2(bb.Max.x + style.ItemInnerSpacing.x,
                bb.Min.y + style.FramePadding.y),
            label);
    }

    return pressed;
}

static void Editor_AssetComboBox(char* comboBoxLabel, AssetType assetType, AssetHandle* selectedAsset)
{
#define FORMAT_NAME_WITH_HANDLE(asset) Str_Format(g_GameMemory.FrameArena, "%S [%u]", asset->Name, asset->Handle)

    AssetHandle resultAsset = *selectedAsset;

    Asset* previewAsset = Assets_Get(*selectedAsset, AssetType_None);
    String previewValue = previewAsset->Handle == ASSET_NIL_HANDLE
        ? STR("None")
        : FORMAT_NAME_WITH_HANDLE(previewAsset);
    char* previewValueС = Str_ToCStr(previewValue);

    if (ImGui::BeginCombo(comboBoxLabel, previewValueС))
    {
        if (ImGui::Selectable("Un-Select"))
        {
            resultAsset = ASSET_NIL_HANDLE;
        }

        ImGui::SeparatorText("Engine Assets");

        AssetIterator engineIterator = Assets_Iterator(assetType, AssetIteratorType_EngineOnly);
        while (Assets_IteratorNext(&engineIterator))
        {
            Asset* asset = Assets_Get(engineIterator.Current, assetType);

            bool isSelected = asset->Handle == *selectedAsset;

            ImGui::PushID(asset);

            char* label = Str_ToCStr(FORMAT_NAME_WITH_HANDLE(asset));
            if (ImGui::Selectable(label, isSelected))
            {
                resultAsset = asset->Handle;
            }

            ImGui::PopID();

            if (isSelected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }

        ImGui::SeparatorText("Game Assets");

        AssetIterator gameIterator = Assets_Iterator(assetType, AssetIteratorType_GameOnly);
        while (Assets_IteratorNext(&gameIterator))
        {
            Asset* asset = Assets_Get(gameIterator.Current, AssetType_Material);

            bool isSelected = asset->Handle == *selectedAsset;

            ImGui::PushID(asset);
            
            char* label = Str_ToCStr(FORMAT_NAME_WITH_HANDLE(asset));
            if (ImGui::Selectable(label, isSelected))
            {
                resultAsset = asset->Handle;
            }
            
            ImGui::PopID();

            if (isSelected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }

        ImGui::EndCombo();
    }

    *selectedAsset = resultAsset;

#undef FORMAT_NAME_WITH_HANDLE
}


static void Editor_LightLayerField(const char* name, LightLayers* valuePtr)
{
    i32 selectedCount = 0;
    for (u32 i = 0; i < 32; ++i)
    {
        selectedCount += (*valuePtr & (1u << i)) != 0;
    }

    char preview[32];
    if (selectedCount == 0) snprintf(preview, sizeof(preview), "None");
    else if (selectedCount == 32) snprintf(preview, sizeof(preview), "All");
    else snprintf(preview, sizeof(preview), "%d / 32 selected", selectedCount);

    ImGui::Text(name);

    if (ImGui::BeginCombo("##Light Layers Combo Box", preview))
    {
        if (ImGui::Button("All"))
        {
            *valuePtr = LightLayers_All;
        }

        ImGui::SameLine();

        if (ImGui::Button("None"))
        {
            *valuePtr = LightLayers_None;
        }

        ImGui::Separator();

#define X(name, value)                                      \
        {                                                   \
            LightLayers bit = LightLayers_##name;           \
            bool enabled = (*valuePtr & bit) != 0;          \
                                                            \
            if (ImGui::Checkbox(#name, &enabled))           \
            {                                               \
                if (enabled) *valuePtr |= bit;              \
                else *valuePtr &= ~bit;                     \
            }                                               \
        }

        LightLayers_VALUES()

#undef X

            ImGui::EndCombo();
    }
}

static void Editor_EntityComboBox(EntityHandle* value, EntityType expectedType = EntityType_Nil, EntityComponentFlags requiredComponents = EntityComponentFlags_None)
{
    Editor* editor = (Editor*)g_GameMemory.Editor;

    Entity* selectedEntity = Entity_Get(*value);
    bool entityValid = selectedEntity->Handle != ENTITY_NIL_HANDLE;

    if (!entityValid) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0xff, 0, 0, 0xff));

    String preview = entityValid
        ? Str_Format(g_GameMemory.FrameArena, "%S [%u]", selectedEntity->Name, selectedEntity->Handle)
        : STR("None");

    bool openCombo = Editor_ComboBox("##Combo Box Label", Str_ToCStr(preview));

    if (!entityValid) ImGui::PopStyleColor();

    // NOTE(yarik): Cached here in order to not accidentally call Pop, when 'Pick' button is pressed
    bool pickingEntity = editor->PickingEntity.Active;
    if (pickingEntity) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 0.6f, 0.2f, 0.8f));
    {
        ImGui::SameLine();
        if (ImGui::SmallButton("Pick"))
        {
            if (editor->PickingEntity.Active)
            {
                editor->PickingEntity = {};
            }
            else
            {
                editor->PickingEntity.Active = true;
                editor->PickingEntity.ExpectedType = expectedType;
                editor->PickingEntity.RequiredComponents = requiredComponents;
                editor->PickingEntity.HandleSetReference = value;
            }
        }
    }
    if (pickingEntity) ImGui::PopStyleColor();

    if (openCombo)
    {
        editor->EntityComboContext.Requested = true;
        editor->EntityComboContext.ExpectedType = expectedType;
        editor->EntityComboContext.RequiredComponents = requiredComponents;
        editor->EntityComboContext.Current = value;
    }
}

static bool Editor_EnumComboBox(const char* comboBoxLabel, String(*toStringFunc)(u32), u32* enumValue, u32 firstValue, u32 enumCount)
{
    bool newValueSelected = false;

    String valuePreview = toStringFunc(*enumValue);
    String comboLabel = Str_Format(g_GameMemory.FrameArena, "##%sComboBox", comboBoxLabel);

    ImGui::Text(comboBoxLabel);
    if (ImGui::BeginCombo(Str_ToCStr(comboLabel), Str_ToCStr(valuePreview)))
    {
        for (u32 i = firstValue; i < enumCount; i++)
        {
            String enumName = toStringFunc(i);

            bool selected = i == *enumValue;

            if (ImGui::Selectable(Str_ToCStr(enumName), &selected))
            {
                *enumValue = i;

                newValueSelected = true;
            }

            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }

        ImGui::EndCombo();
    }

    return newValueSelected;
}

void Editor_Init(GameMemory* gameMemory)
{
    Editor* editor = ALLOC(gameMemory->PermanentArena, Editor, 1);
    *editor = Editor{};

    editor->CameraSensitivity = 0.2f;
    editor->CameraDrag = 6.0f;
    editor->CameraSpeedMin = 3.0f;
    editor->CameraSpeedMax = 200.0f;
    editor->CameraAcceleration = 50.0f;

    gameMemory->Editor = editor;

    editor->SelectedEntityDeferred = ENTITY_NIL_HANDLE;
    editor->ActiveHandleType = GizmoType_TranslationHandle;

    editor->AccentColor = ImVec4(0.69f, 0.0f, 0.69f, 0.69f);

    for (u32 i = 0; i < EditorWindowType_Count; i++)
    {
        editor->Windows[i].Type = (EditorWindowType)i;
        editor->Windows[i].Open = true;
    }

    editor->MaterialEditor.FilePathBuffer = ALLOC(g_GameMemory.PermanentArena, char, MATERIAL_EDITOR_FILE_PATH_MAX_COUNT);
    editor->MaterialEditor.RefillFilePathBufferWithConfigDataPath = true;

    editor->ConfigApplied = gameMemory->Config;
    editor->ConfigEdited = gameMemory->Config;

    editor->PerformanceMonitor.FrameArena.SampleCount = 1024;
    editor->PerformanceMonitor.FrameArena.Samples = ALLOC(g_GameMemory.PermanentArena, f32, editor->PerformanceMonitor.FrameArena.SampleCount);
    editor->PerformanceMonitor.DeltaTime.SampleCount = 1024;
    editor->PerformanceMonitor.DeltaTime.Samples = ALLOC(g_GameMemory.PermanentArena, f32, editor->PerformanceMonitor.DeltaTime.SampleCount);
    
    editor->FindAndReplace.Log = ALLOC(g_GameMemory.PermanentArena, FindAndReplaceLogEntry, FIND_AND_REPLACE_LOG_MAX_COUNT);

    // Saving window open state
    {
        ImGuiContext* context = ImGui::GetCurrentContext();
        ImGuiSettingsHandler handler;
        handler.TypeName = "EditorSettings";
        handler.TypeHash = ImHashStr("EditorSettings");
    
        handler.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler*, const char* name) -> void* { return (void*)name; };
    
        handler.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
            char read[128];
            i32 value;
            if (sscanf(line, "%127[^=]=%d", read, &value) == 2) // read up to 127 characters followed by '=' and an integer. value 2 means "both" parsed correctly
            {
                Editor* editor = ((Editor*)g_GameMemory.Editor);
                String key = Str_FromCStr(read);

                for (u32 i = 1; i < EditorWindowType_Count; i++)
                {
                    if (!Str_Compare(key, EditorWindowType_ToString((EditorWindowType)i)))
                    {
                        editor->Windows[i].Open = !!value;
                        break;
                    }
                }

                if (Str_Compare(key, STR("AIDebugger.HighlightRoom")) == 0)
                {
                    editor->AIDebugger.HighlightRoom = !!value;
                }

                if (Str_Compare(key, STR("AIDebugger.HighlightEntity")) == 0)
                {
                    editor->AIDebugger.HighlightEntity = !!value;
                }
            }
        };
    
        handler.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* buf) {
            Editor* editor = ((Editor*)g_GameMemory.Editor);
    
            buf->appendf("[%s][State]\n", handler->TypeName);
            for (u32 i = 1; i < EditorWindowType_Count; i++)
            {
                String windowName = EditorWindowType_ToString((EditorWindowType)i);
                char* windowNameC = Str_ToCStr(windowName);
                buf->appendf("%s=%d\n", windowNameC, editor->Windows[i].Open);
            }

            buf->appendf("AIDebugger.HighlightRoom=%d\n", editor->AIDebugger.HighlightRoom);
            buf->appendf("AIDebugger.HighlightEntity=%d\n", editor->AIDebugger.HighlightEntity);
            
            buf->append("\n");
        };
    
        context->SettingsHandlers.push_back(handler);
    }

#if 0
    // Theme
    {
        ImGuiStyle& style = ImGui::GetStyle();

        style.WindowMinSize = ImVec2(160, 20);
        style.FramePadding = ImVec2(4, 2);
        style.ItemSpacing = ImVec2(6, 2);
        style.ItemInnerSpacing = ImVec2(6, 4);
        style.Alpha = 0.95f;
        style.WindowRounding = 4.0f;
        style.FrameRounding = 2.0f;
        style.IndentSpacing = 6.0f;
        style.ItemInnerSpacing = ImVec2(2, 4);
        style.ColumnsMinSpacing = 50.0f;
        style.GrabMinSize = 14.0f;
        style.GrabRounding = 16.0f;
        style.ScrollbarSize = 12.0f;
        style.ScrollbarRounding = 16.0f;

        ImVec4* colors = ImGui::GetStyle().Colors;
        colors[ImGuiCol_Text] = ImVec4(0.86f, 0.93f, 0.89f, 0.78f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.86f, 0.93f, 0.89f, 0.28f);
        colors[ImGuiCol_WindowBg] = ImVec4(0.16f, 0.16f, 0.17f, 1.00f);
        colors[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_PopupBg] = ImVec4(0.27f, 0.23f, 0.20f, 0.90f);
        colors[ImGuiCol_Border] = ImVec4(1.00f, 0.51f, 0.31f, 0.10f);
        colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.21f, 0.22f, 0.23f, 1.00f);
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.93f, 0.53f, 0.11f, 0.78f);
        colors[ImGuiCol_FrameBgActive] = ImVec4(0.95f, 0.50f, 0.10f, 1.00f);
        colors[ImGuiCol_TitleBg] = ImVec4(0.27f, 0.25f, 0.20f, 1.00f);
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.94f, 0.54f, 0.13f, 1.00f);
        colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.27f, 0.23f, 0.20f, 0.75f);
        colors[ImGuiCol_MenuBarBg] = ImVec4(0.27f, 0.23f, 0.20f, 0.47f);
        colors[ImGuiCol_ScrollbarBg] = ImVec4(0.27f, 0.22f, 0.20f, 1.00f);
        colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.16f, 0.12f, 0.09f, 1.00f);
        colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.92f, 0.61f, 0.18f, 0.78f);
        colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.92f, 0.64f, 0.18f, 1.00f);
        colors[ImGuiCol_CheckMark] = ImVec4(0.71f, 0.54f, 0.22f, 1.00f);
        colors[ImGuiCol_SliderGrab] = ImVec4(0.47f, 0.77f, 0.83f, 0.14f);
        colors[ImGuiCol_SliderGrabActive] = ImVec4(0.92f, 0.58f, 0.18f, 1.00f);
        colors[ImGuiCol_Button] = ImVec4(0.83f, 0.63f, 0.47f, 0.14f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.92f, 0.56f, 0.18f, 0.86f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.92f, 0.58f, 0.18f, 1.00f);
        colors[ImGuiCol_Header] = ImVec4(0.92f, 0.56f, 0.18f, 0.76f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.92f, 0.61f, 0.18f, 0.86f);
        colors[ImGuiCol_HeaderActive] = ImVec4(0.92f, 0.56f, 0.18f, 1.00f);
        colors[ImGuiCol_Separator] = ImVec4(0.19f, 0.16f, 0.14f, 1.00f);
        colors[ImGuiCol_SeparatorHovered] = ImVec4(0.92f, 0.50f, 0.18f, 0.78f);
        colors[ImGuiCol_SeparatorActive] = ImVec4(0.92f, 0.50f, 0.18f, 1.00f);
        colors[ImGuiCol_ResizeGrip] = ImVec4(0.47f, 0.77f, 0.83f, 0.04f);
        colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.92f, 0.53f, 0.18f, 0.78f);
        colors[ImGuiCol_ResizeGripActive] = ImVec4(0.92f, 0.50f, 0.18f, 1.00f);
        colors[ImGuiCol_InputTextCursor] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
        colors[ImGuiCol_TabHovered] = ImVec4(0.96f, 0.55f, 0.18f, 0.80f);
        colors[ImGuiCol_Tab] = ImVec4(0.61f, 0.38f, 0.10f, 0.86f);
        colors[ImGuiCol_TabSelected] = ImVec4(0.73f, 0.41f, 0.13f, 1.00f);
        colors[ImGuiCol_TabSelectedOverline] = ImVec4(0.98f, 0.59f, 0.18f, 1.00f);
        colors[ImGuiCol_TabDimmed] = ImVec4(0.15f, 0.10f, 0.07f, 0.97f);
        colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.42f, 0.27f, 0.14f, 1.00f);
        colors[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(0.50f, 0.50f, 0.50f, 0.00f);
        colors[ImGuiCol_DockingPreview] = ImVec4(0.98f, 0.60f, 0.26f, 0.70f);
        colors[ImGuiCol_DockingEmptyBg] = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
        colors[ImGuiCol_PlotLines] = ImVec4(0.86f, 0.93f, 0.89f, 0.63f);
        colors[ImGuiCol_PlotLinesHovered] = ImVec4(0.92f, 0.50f, 0.18f, 1.00f);
        colors[ImGuiCol_PlotHistogram] = ImVec4(0.86f, 0.93f, 0.89f, 0.63f);
        colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.92f, 0.42f, 0.18f, 1.00f);
        colors[ImGuiCol_TableHeaderBg] = ImVec4(0.19f, 0.19f, 0.20f, 1.00f);
        colors[ImGuiCol_TableBorderStrong] = ImVec4(0.31f, 0.31f, 0.35f, 1.00f);
        colors[ImGuiCol_TableBorderLight] = ImVec4(0.23f, 0.23f, 0.25f, 1.00f);
        colors[ImGuiCol_TableRowBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
        colors[ImGuiCol_TextLink] = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
        colors[ImGuiCol_TextSelectedBg] = ImVec4(0.92f, 0.18f, 0.29f, 0.43f);
        colors[ImGuiCol_TreeLines] = ImVec4(0.43f, 0.43f, 0.50f, 0.50f);
        colors[ImGuiCol_DragDropTarget] = ImVec4(1.00f, 1.00f, 0.00f, 0.90f);
        colors[ImGuiCol_NavCursor] = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
        colors[ImGuiCol_NavWindowingHighlight] = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
        colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.80f, 0.80f, 0.80f, 0.20f);
        colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.20f, 0.22f, 0.27f, 0.73f);
    }
#else
    {
        ImGuiStyle& style = ImGui::GetStyle();

        style.WindowMinSize = ImVec2(160, 20);
        style.WindowPadding = ImVec2(8, 2);
        style.FramePadding = ImVec2(4, 2);
        style.ItemSpacing = ImVec2(8, 2);
        style.ItemInnerSpacing = ImVec2(4, 4);
        style.Alpha = 0.95f;
        style.WindowRounding = 4.0f;
        style.FrameRounding = 2.0f;
        style.IndentSpacing = 16.0f;
        style.ItemInnerSpacing = ImVec2(2, 4);
        style.ColumnsMinSpacing = 50.0f;
        style.GrabMinSize = 16.0f;
        style.GrabRounding = 16.0f;
        style.ScrollbarSize = 12.0f;
        style.ScrollbarRounding = 8.0f;

        ImVec4* colors = style.Colors;
        colors[ImGuiCol_Text] = ImVec4(0.86f, 0.93f, 0.89f, 0.78f);
        colors[ImGuiCol_TextDisabled] = ImVec4(0.86f, 0.93f, 0.89f, 0.28f);
        colors[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.04f, 0.04f, 1.00f);
        colors[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_PopupBg] = ImVec4(0.17f, 0.13f, 0.11f, 0.95f);
        colors[ImGuiCol_Border] = ImVec4(0.58f, 0.99f, 0.53f, 0.21f);
        colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.19f, 0.13f, 0.12f, 1.00f);
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.10f, 0.52f, 0.21f, 0.78f);
        colors[ImGuiCol_FrameBgActive] = ImVec4(0.12f, 0.55f, 0.15f, 1.00f);
        colors[ImGuiCol_TitleBg] = ImVec4(0.03f, 0.10f, 0.01f, 1.00f);
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.00f, 0.26f, 0.03f, 1.00f);
        colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.20f, 0.22f, 0.27f, 0.75f);
        colors[ImGuiCol_MenuBarBg] = ImVec4(0.18f, 0.12f, 0.12f, 0.39f);
        colors[ImGuiCol_ScrollbarBg] = ImVec4(0.19f, 0.14f, 0.10f, 1.00f);
        colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.08f, 0.06f, 0.03f, 1.00f);
        colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.36f, 0.67f, 0.40f, 0.78f);
        colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.25f, 0.63f, 0.29f, 1.00f);
        colors[ImGuiCol_CheckMark] = ImVec4(0.24f, 0.52f, 0.27f, 1.00f);
        colors[ImGuiCol_SliderGrab] = ImVec4(0.06f, 0.59f, 0.19f, 0.50f);
        colors[ImGuiCol_SliderGrabActive] = ImVec4(0.29f, 0.68f, 0.26f, 1.00f);
        colors[ImGuiCol_Button] = ImVec4(0.47f, 0.77f, 0.83f, 0.14f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.10f, 0.61f, 0.17f, 0.86f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.10f, 0.58f, 0.10f, 1.00f);
        colors[ImGuiCol_Header] = ImVec4(0.07f, 0.32f, 0.07f, 0.75f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.09f, 0.58f, 0.11f, 0.86f);
        colors[ImGuiCol_HeaderActive] = ImVec4(0.09f, 0.50f, 0.09f, 1.00f);
        colors[ImGuiCol_Separator] = ImVec4(0.03f, 0.26f, 0.06f, 1.00f);
        colors[ImGuiCol_SeparatorHovered] = ImVec4(0.24f, 0.64f, 0.28f, 0.78f);
        colors[ImGuiCol_SeparatorActive] = ImVec4(0.23f, 0.61f, 0.27f, 1.00f);
        colors[ImGuiCol_ResizeGrip] = ImVec4(1.00f, 1.00f, 1.00f, 0.13f);
        colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.12f, 0.62f, 0.17f, 0.78f);
        colors[ImGuiCol_ResizeGripActive] = ImVec4(0.27f, 0.67f, 0.33f, 1.00f);
        colors[ImGuiCol_InputTextCursor] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
        colors[ImGuiCol_TabHovered] = ImVec4(0.27f, 0.95f, 0.25f, 0.80f);
        colors[ImGuiCol_Tab] = ImVec4(0.20f, 0.41f, 0.19f, 0.86f);
        colors[ImGuiCol_TabSelected] = ImVec4(0.23f, 0.55f, 0.24f, 1.00f);
        colors[ImGuiCol_TabSelectedOverline] = ImVec4(0.46f, 0.92f, 0.31f, 1.00f);
        colors[ImGuiCol_TabDimmed] = ImVec4(0.07f, 0.13f, 0.06f, 0.97f);
        colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.18f, 0.35f, 0.14f, 1.00f);
        colors[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(0.50f, 0.50f, 0.50f, 0.00f);
        colors[ImGuiCol_DockingPreview] = ImVec4(0.40f, 0.92f, 0.26f, 0.70f);
        colors[ImGuiCol_DockingEmptyBg] = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
        colors[ImGuiCol_PlotLines] = ImVec4(0.86f, 0.93f, 0.89f, 0.63f);
        colors[ImGuiCol_PlotLinesHovered] = ImVec4(0.26f, 0.73f, 0.29f, 1.00f);
        colors[ImGuiCol_PlotHistogram] = ImVec4(0.86f, 0.93f, 0.89f, 0.63f);
        colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.18f, 0.78f, 0.35f, 1.00f);
        colors[ImGuiCol_TableHeaderBg] = ImVec4(0.19f, 0.19f, 0.20f, 1.00f);
        colors[ImGuiCol_TableBorderStrong] = ImVec4(0.31f, 0.31f, 0.35f, 1.00f);
        colors[ImGuiCol_TableBorderLight] = ImVec4(0.23f, 0.23f, 0.25f, 1.00f);
        colors[ImGuiCol_TableRowBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
        colors[ImGuiCol_TextLink] = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
        colors[ImGuiCol_TextSelectedBg] = ImVec4(0.52f, 0.92f, 0.41f, 0.43f);
        colors[ImGuiCol_TreeLines] = ImVec4(0.34f, 0.32f, 0.32f, 1.00f);
        colors[ImGuiCol_DragDropTarget] = ImVec4(1.00f, 1.00f, 0.00f, 0.90f);
        colors[ImGuiCol_NavCursor] = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
        colors[ImGuiCol_NavWindowingHighlight] = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
        colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.80f, 0.80f, 0.80f, 0.20f);
        colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.20f, 0.22f, 0.27f, 0.73f);
    }
#endif

    // Normal
    {
        editor->Normal.Camera.Type = CameraType_Perspectice;
        editor->Normal.Camera.Position = glm::vec3(-3, 5, -9);
        editor->Normal.Camera.Orientation = glm::angleAxis(glm::radians(180.0f), glm::vec3(0, 1, 0))
            * glm::angleAxis(glm::radians(-45.0f), glm::vec3(1, 0, 0));
        editor->Normal.Camera.Perspective.FovDegrees = 60.0f;

        g_GameMemory.Camera = &editor->Normal.Camera;
    }

    // Rooms
    {
        editor->Rooms.Camera.Type = CameraType_Orthographic;
        editor->Rooms.Camera.Position = glm::vec3(0, 100, 0);
        editor->Rooms.Camera.Orientation = glm::angleAxis(glm::radians(180.0f), glm::vec3(0, 1, 0))
            * glm::angleAxis(glm::radians(-90.0f), glm::vec3(1, 0, 0));
        editor->Rooms.Camera.Orthographic.Size = 15.0f;
    }

    // Countdowm Window
    {
        CountdownWindow* countdownWindow = &editor->CountdownWindow;
        
        countdownWindow->TargetDate1 = SDL_DateTime{};
        countdownWindow->TargetDate1.year = 2026;
        countdownWindow->TargetDate1.month = 12;
        countdownWindow->TargetDate1.day = 15;
        countdownWindow->TargetDate1.hour = 11;
        countdownWindow->TargetDate1.utc_offset = 7200; // 2 Hours in seconds
        
        countdownWindow->TargetDate2 = SDL_DateTime{};
        countdownWindow->TargetDate2.year = 2026;
        countdownWindow->TargetDate2.month = 12;
        countdownWindow->TargetDate2.day = 16;
        countdownWindow->TargetDate2.hour = 12;
        countdownWindow->TargetDate2.utc_offset = 7200; // 2 Hours in seconds
        
        countdownWindow->TargetDate3 = SDL_DateTime{};
        countdownWindow->TargetDate3.year = 2026;
        countdownWindow->TargetDate3.month = 12;
        countdownWindow->TargetDate3.day = 17;
        countdownWindow->TargetDate3.hour = 12;
        countdownWindow->TargetDate3.utc_offset = 7200; // 2 Hours in seconds
        
        countdownWindow->TargetDate4 = SDL_DateTime{};
        countdownWindow->TargetDate4.year = 2026;
        countdownWindow->TargetDate4.month = 12;
        countdownWindow->TargetDate4.day = 22;
        countdownWindow->TargetDate4.hour = 10;
        countdownWindow->TargetDate4.utc_offset = 7200; // 2 Hours in seconds
    }
}

// CONSIDER(yarik): Refactor with EntityIterator_Hierarchical?
//                  In order to do so, EntityIteratorFlags_Hierarchical_DoNotSkipPoppedParents
//                  should be introduced, in order to call some logic after all Entity's children have been processed.
//                  Also, some "Skip Current's Children" control should be added,
//                  which would be set externally and would force iterator to skip children of current Entity.
//
// FUTURE(yarik):   DO NOT REFACTOR IT WITH EntityIterator_Hierarchical:
//                  1. Complexity of the EntityIterator_Hierarchical would fucking explode;
//                  2. User of such configuration of the EntityIterator_Hierarchical would need to maintain
//                  his own external stack, where he would store values needed in second('popped') iteration over parent;
void DrawHierarchyNodeRecursive(EntityHandle entityId, Editor* editor)
{
    Entity* entity = Entity_Get(entityId);
    if (entity->Handle == ENTITY_NIL_HANDLE)
    {
        return;
    }
    
    if (entity->Type == EntityType_Root)
    {
        DrawHierarchyNodeRecursive(entity->FirstChild, editor);
        return;
    }

    char* entityName = Str_ToCStr(entity->Name, g_GameMemory.FrameArena);

    bool selected = entity->Handle == editor->SelectedEntity;
    bool hasChildren = entity->FirstChild != ENTITY_NIL_HANDLE;

    bool isPrefabInstance = HAS_FLAGS(entity->Flags, EntityFlags_PrefabInstance);

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_None;
    flags |= ImGuiTreeNodeFlags_DefaultOpen;
    flags |= ImGuiTreeNodeFlags_OpenOnArrow;
    flags |= ImGuiTreeNodeFlags_DrawLinesFull;
    flags |= ImGuiTreeNodeFlags_SpanAvailWidth;
    flags |= ImGuiTreeNodeFlags_OpenOnDoubleClick;
    if (selected) flags |= ImGuiTreeNodeFlags_Selected;
    if (!hasChildren) flags |= ImGuiTreeNodeFlags_Leaf;

    // Draw Tree Node
    {        
        if (!entity->Enabled) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.5f, 0.5f, 1.0f));

        if (isPrefabInstance)
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();

            ImVec2 p0 = ImGui::GetCursorScreenPos();
            float row_height = ImGui::GetTextLineHeightWithSpacing();

            ImVec2 p1 = ImVec2(
                p0.x + ImGui::GetContentRegionAvail().x,
                p0.y + row_height);

            dl->AddRectFilled(
                p0,
                p1,
                ImGui::GetColorU32(ImGui::GetStyle().Colors[ImGuiCol_FrameBg]));
        }

        bool nodeOpen = ImGui::TreeNodeEx(entity, flags, "%s", entityName);

        if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
        {
            ImGui::SetKeyboardFocusHere(-1);
        }

        // Update UI focus to new SelectedEntity
        if (selected && editor->SelectedEntityChanged)
        {
            ImGuiID id = ImGui::GetItemID();
            ImGuiWindow* window = ImGui::GetCurrentWindow();
        
            ImGui::SetFocusID(id, window);
        }

        // NOTE(yarik): Should be called between ImGui::TreeNodeEx
        //              and ImGui::TreePop (even if *nodeOpen* is FALSE),
        //              to function properly
        if (ImGui::IsItemFocused())
        {
            editor->SelectedEntityDeferred = entity->Handle;
        }

        // Drag & Drop
        {
            
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
            {
                ImGui::SetDragDropPayload("EntityHandle", &entity->Handle, sizeof(EntityHandle));

                ImGui::EndDragDropSource();
            }

            ImVec2 nodeRectMin = ImGui::GetItemRectMin();
            ImVec2 nodeRectMax = ImGui::GetItemRectMax();
            ImVec2 nodeRectSize = ImGui::GetItemRectSize();

            Assert((u32)nodeRectSize.y == 13 && "Currently This is Hard-Coded Requirement. By Default Node Rect Height is 13");

            ImGui::PushStyleColor(ImGuiCol_DragDropTarget, editor->AccentColor);

            // Drag & Drop Top Area
            {
                ImRect dragDropTopBB = ImRect(ImVec2(nodeRectMin.x, nodeRectMin.y - 4.0f), ImVec2(nodeRectMax.x, nodeRectMin.y + 2.0f));
                String dragDropTopName = Str_Format(g_GameMemory.FrameArena, "NodeDragDropTargetTop%u", entity->Handle);
                if (ImGui::BeginDragDropTargetCustom(dragDropTopBB, ImGui::GetID(Str_ToCStr(dragDropTopName))))
                {
                    const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("EntityHandle");
                    if (payload)
                    {
                        Assert(payload->DataSize == sizeof(EntityHandle));
                        EntityHandle dragDropEntity = *(const EntityHandle*)payload->Data;
                        
                        Entity_Hierarchy_InsertBefore(dragDropEntity, entity->Handle);
                    }

                    ImGui::EndDragDropTarget();
                }
            }

            // Drag & Drop Middle Area
            {
                ImRect dragDropMiddleBB = ImRect(ImVec2(nodeRectMin.x, nodeRectMin.y + 2.0f), ImVec2(nodeRectMax.x, nodeRectMax.y));
                String dragDropMiddleName = Str_Format(g_GameMemory.FrameArena, "NodeDragDropTargetMiddle%u", entity->Handle);
                if (ImGui::BeginDragDropTargetCustom(dragDropMiddleBB, ImGui::GetID(Str_ToCStr(dragDropMiddleName))))
                {
                    const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("EntityHandle");
                    if (payload)
                    {
                        Assert(payload->DataSize == sizeof(EntityHandle));
                        EntityHandle dragDropEntity = *(const EntityHandle*)payload->Data;

                        Entity_Hierarchy_InsertAsLastChild(dragDropEntity, entity->Handle);
                    }

                    ImGui::EndDragDropTarget();
                }
            }

            // Drag & Drop Bottom Area
            if (entity->NextSibling == ENTITY_NIL_HANDLE)
            {
                ImRect dragDropBottomBB = ImRect(ImVec2(nodeRectMin.x, nodeRectMax.y), ImVec2(nodeRectMax.x, nodeRectMax.y + 6.0f));
                String dragDropBottomName = Str_Format(g_GameMemory.FrameArena, "NodeDragDropTargetBottom%u", entity->Handle);
                if (ImGui::BeginDragDropTargetCustom(dragDropBottomBB, ImGui::GetID(Str_ToCStr(dragDropBottomName))))
                {
                    const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("EntityHandle");
                    if (payload)
                    {
                        Assert(payload->DataSize == sizeof(EntityHandle));
                        EntityHandle dragDropEntity = *(const EntityHandle*)payload->Data;
                        
                        Entity_Hierarchy_InsertAfter(dragDropEntity, entity->Handle);
                    }

                    ImGui::EndDragDropTarget();
                }
            }
            
            ImGui::PopStyleColor();
        }

        if (nodeOpen)
        {
            if (hasChildren)
            {
                DrawHierarchyNodeRecursive(entity->FirstChild, editor);
            }

            ImGui::TreePop();
        }

        if (!entity->Enabled) ImGui::PopStyleColor();
    }

    if (entity->NextSibling != ENTITY_NIL_HANDLE)
    {
        DrawHierarchyNodeRecursive(entity->NextSibling, editor);
    }
}

void Highlight_Arrow(glm::vec3 position)
{
    Debug_Arrow(position + glm::vec3(0, 5, 0), position + glm::vec3(0, 2, 0), green, 0.075, 0.15f, true, false);
}

void Highlight_Arrow(EntityHandle entityHandle)
{
    Entity* entity = Entity_Get(entityHandle);
    if (entity->Handle != ENTITY_NIL_HANDLE)
    {
        Highlight_Arrow(entity->WorldTRS[3]);
    }
}

void DrawDoorGizmos(Entity* door)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;
    Editor* editor = (Editor*)g_GameMemory.Editor;

    Entity* parent = Entity_Get(door->Parent);

    glm::vec3* links[2] = 
    {
        &door->Data.Door.OffMeshLinkA,
        &door->Data.Door.OffMeshLinkB,
    };

    glm::u32* roomTags[2] =
    {
        &door->Data.Door.RoomA,
        &door->Data.Door.RoomB,
    };

    glm::vec3 worldPositions[2] = {};

    for (u32 i = 0; i < 2; i++)
    {
        Material* material = &Assets_Get(assets->Engine.Materials.EditorZ, AssetType_Material)->Material;
        if (editor->Mode == EditorMode_Rooms)
        {
            Entity* selectedEntity = Entity_Get(editor->SelectedEntity);
            if (selectedEntity->Type != EntityType_Room || editor->SelectedEntity != *roomTags[i])
            {
                material = &Assets_Get(assets->Engine.Materials.EditorNeutral, AssetType_Material)->Material;
            }
        }
        
        glm::vec4 position = parent->WorldTRS * glm::vec4(*links[i], 1);
        glm::vec2 flatPosition = glm::vec2(position.x, position.z);
        worldPositions[i] = position;
        GizmoId gizmoId = ((ENTITY_IDX(door->Handle) >> 8) ^ (ENTITY_IDX(door->Handle) & 0xFF)) | (i << 15);
        if (Editor_2DVertexHandle(gizmoId, &flatPosition, material, true))
        {
            *links[i] = glm::vec3(glm::inverse(parent->WorldTRS) * glm::vec4(flatPosition.x, 0, flatPosition.y, 1));

            EntityHandle roomHandle = Entity_FindRoom(flatPosition);
            
            // Add Door to Room's Doors
            Entity* room = Entity_Get(roomHandle);
            {
                bool found = false;
                for (i32 j = 0; j < room->Data.Room.DoorsCount; j++)
                {
                    Entity* roomDoor = Entity_Get(room->Data.Room.Doors[j]);
                    if (door->Handle == roomDoor->Handle)
                    {
                        found = true;
                        break;
                    }
                }
                
                if (!found)
                {
                    if (room->Data.Room.DoorsCount >= ROOM_MAX_DOORS_COUNT)
                    {
                        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Exceeded ROOM_MAX_DOORS_COUNT doors limit.");
                    }

                    room->Data.Room.Doors[room->Data.Room.DoorsCount % ROOM_MAX_DOORS_COUNT] = door->Handle;
                    room->Data.Room.DoorsCount++;
                }
            }

            // Assing Room to Door's Rooms
            *roomTags[i] = roomHandle;
            editor->SelectedEntityDeferred = roomHandle;
        }
    }

    bool bidirectional = door->Data.Door.ConnectionDirection == OffMeshConnectionDirection_Bidirectional;
    Debug_Arrow(worldPositions[0], worldPositions[1], red, 0.05f, 0.1f, false, bidirectional);
}

void DrawRoomGizmos(EntityHandle roomHandle, glm::vec3 color, bool highlightDoors = false)
{
    Entity* room = Entity_Get(roomHandle);
    if (room->Handle == ENTITY_NIL_HANDLE)
    {
        return;
    }

    if (room->Data.Room.VerticesCount < 3)
    {
        room->Data.Room.VerticesCount = 3;
        room->Data.Room.Vertices[0] = glm::vec2(1, 0);
        room->Data.Room.Vertices[1] = glm::vec2(0, 1);
        room->Data.Room.Vertices[2] = glm::vec2(-1, 0);
    }

    if (!room->Data.Room.Triangulated)
    {
        if (!Triangulate(room->Data.Room.Vertices, room->Data.Room.VerticesCount, room->Data.Room.Triangles))
        {
            SDL_Log("Error: Failed to triangulate room mesh!");
        }
    }

    u32 drawVertexCount = room->Data.Room.VerticesCount;
    GeometryVertex* vertices = ALLOC(g_GameMemory.FrameArena, GeometryVertex, drawVertexCount);
    for (u32 i = 0; i < drawVertexCount; i++)
    {
        vertices[i].Color = color;
        vertices[i].Position = glm::vec3(room->Data.Room.Vertices[i].x, 0.01f, room->Data.Room.Vertices[i].y);
        vertices[i].Normal = glm::vec3(0, 1, 0);
        vertices[i].UV.x = *(f32*)&room->Handle;
    }

    u32 drawIndexCount = (room->Data.Room.VerticesCount - 2) * 3;
    VertexIndex* indices = ALLOC(g_GameMemory.FrameArena, VertexIndex, drawIndexCount);
    for (u32 i = 0; i < (room->Data.Room.VerticesCount - 2); i++)
    {
        indices[(i * 3) + 0] = room->Data.Room.Triangles[i].z;
        indices[(i * 3) + 1] = room->Data.Room.Triangles[i].y;
        indices[(i * 3) + 2] = room->Data.Room.Triangles[i].x;
    }

    Debug_Mesh(vertices, drawVertexCount, indices, drawIndexCount);

    if (highlightDoors)
    {
        for (i32 i = 0; i < room->Data.Room.DoorsCount; i++)
        {
            Renderer_EnqueueOutline(room->Data.Room.Doors[i]);
        }
    }
}

void Editor_Update(GameMemory* gameMemory)
{
    Editor* editor = (Editor*)gameMemory->Editor;
    Input* input = (Input*)gameMemory->Input;
    Camera* camera = (Camera*)gameMemory->Camera;
    Assets* assets = (Assets*)gameMemory->Assets;
    World* world = (World*)gameMemory->World;

    editor->PerformanceMonitor.CollectData = true;

    editor->IdPickBufferValue = Renderer_PickBufferValue();

    // Deferred actions
    {
        editor->SelectedEntityPreviousFrame = editor->SelectedEntity;

        if (editor->PickingEntity.Active
            && editor->SelectedEntityDeferred != editor->SelectedEntity)
        {
            Entity* entity = Entity_Get(editor->SelectedEntityDeferred);
            if (Editor_Picking_IsEntitySuitable(entity))
            {
                Assert(editor->PickingEntity.HandleSetReference != nullptr && "Sanity Check");
                *editor->PickingEntity.HandleSetReference = entity->Handle;
                
                editor->PickingEntity = {};
            }

            editor->SelectedEntityDeferred = editor->SelectedEntity;
        }
        else if (!editor->SelectedEntityLocked)
        {
            editor->SelectedEntity = editor->SelectedEntityDeferred;
        }

        editor->SelectedEntityChanged = editor->SelectedEntity != editor->SelectedEntityPreviousFrame;
    }

    Renderer_EnqueueOutline(editor->SelectedEntity);

    if (editor->PickingEntity.Active
        && editor->IdPickBufferValue != 0)
    {
        Entity* entity = Entity_Get(editor->IdPickBufferValue);
        
        bool highlight = entity->Handle != editor->SelectedEntity && Editor_Picking_IsEntitySuitable(entity);
        if (highlight)
        {
            Renderer_EnqueueOutline(entity->Handle, false);
        }
    }

    // Draw Basis Vectors
    if (editor->DrawBasisVectors)
    {
        Entity* current = Entity_Get(editor->SelectedEntity);
        while (current->Parent != ENTITY_NIL_HANDLE)
        {
            Entity* parent = Entity_Get(current->Parent);

            glm::vec3 origin = parent->WorldTRS[3];

            glm::vec3 p = glm::vec3(parent->WorldTRS[0][0], parent->WorldTRS[0][1], parent->WorldTRS[0][2]);
            glm::vec3 q = glm::vec3(parent->WorldTRS[1][0], parent->WorldTRS[1][1], parent->WorldTRS[1][2]);
            glm::vec3 r = glm::vec3(parent->WorldTRS[2][0], parent->WorldTRS[2][1], parent->WorldTRS[2][2]);

            Debug_Arrow(origin, origin + p, glm::vec3(1.0f, 0.0f, 0.0f));
            Debug_Arrow(origin, origin + q, glm::vec3(0.0f, 1.0f, 0.0f));
            Debug_Arrow(origin, origin + r, glm::vec3(0.0f, 0.0f, 1.0f));

            current = parent;
        }
    }

    // Camera controlls
    {
        g_GameMemory.Camera = editor->Mode == EditorMode_Normal
            ? &editor->Normal.Camera
            : &editor->Rooms.Camera;

        camera = (Camera*)g_GameMemory.Camera;

        if (camera->Type == CameraType_Perspectice)
        {
            if (world->ControlCamera && input->Mouse[MOUSE_RIGHT].Down)
            {
                editor->CameraAcceleration = glm::clamp(editor->CameraAcceleration + input->MouseWheelDeltaVertical * 7.5f, editor->CameraSpeedMin, editor->CameraSpeedMax);

                glm::vec3 direction = glm::vec3(0);
                direction += (f32)input->Keys[KEYCODE_D].Down * glm::vec3(1, 0, 0);
                direction += (f32)input->Keys[KEYCODE_A].Down * glm::vec3(-1, 0, 0);
                direction += (f32)input->Keys[KEYCODE_E].Down * glm::vec3(0, 1, 0);
                direction += (f32)input->Keys[KEYCODE_Q].Down * glm::vec3(0, -1, 0);
                direction += (f32)input->Keys[KEYCODE_S].Down * glm::vec3(0, 0, 1);
                direction += (f32)input->Keys[KEYCODE_W].Down * glm::vec3(0, 0, -1);

                editor->CameraVelocity *= expf(-editor->CameraDrag * gameMemory->UnscaledDeltaTimeS);

                if (glm::length(editor->CameraVelocity) < editor->CameraSpeedMax)
                {
                    editor->CameraVelocity += camera->Orientation * (direction * editor->CameraAcceleration * gameMemory->UnscaledDeltaTimeS);
                }

                camera->Orientation = glm::angleAxis(glm::radians(-input->MousePositionDelta.x * editor->CameraSensitivity), glm::vec3(0, 1, 0)) * camera->Orientation;
                camera->Orientation = glm::angleAxis(glm::radians(-input->MousePositionDelta.y * editor->CameraSensitivity), camera->Orientation * glm::vec3(1, 0, 0)) * camera->Orientation;
            }
            else
            {
                editor->CameraVelocity *= expf(2.0f * -editor->CameraDrag * gameMemory->UnscaledDeltaTimeS);
            }

            camera->Position += editor->CameraVelocity * gameMemory->UnscaledDeltaTimeS;
        }
        else if (camera->Type == CameraType_Orthographic)
        {
            if (world->ControlCamera)
            {
                if (ImGui::IsKeyDown(ImGuiKey_MouseMiddle))
                {
                    camera->Position += glm::vec3(input->MousePositionDelta.x, 0, input->MousePositionDelta.y) * 0.03f;
                }
                
                camera->Orthographic.Size -= input->MouseWheelDeltaVertical;
            }
        }
        else
        {
            Assert(false && "Unreachable");
        }

        // NOTE(nashik): Press f to zoom into the selected entity
        Entity* entity = Entity_Get(editor->SelectedEntity);
        if (ImGui::IsKeyPressed(ImGuiKey_F, false) && !ImGui::GetIO().WantTextInput
            && entity->Handle != ENTITY_NIL_HANDLE
            && world->WorldMode == WorldMode_Edit)
        {
            glm::vec3 cameraForward = glm::normalize(camera->Orientation * glm::vec3(0, 0, -1));
            camera->Position = entity->Transform.Position + (-cameraForward * 10.0f);
        }
    }

    // Toggle UI
    if (ImGui::IsKeyPressed(ImGuiKey_F1, false) && !ImGui::GetIO().WantTextInput)
    {
        editor->DrawUI = !editor->DrawUI;

        // NOTE(yarik): Clear keyboard input, if opened editor
        if (editor->DrawUI)
        {
            MemoryZero(input->Keys, sizeof(Key) * KEYCODE_COUNT);
        }
    }
    
    // Colliders' AABBs
    if (editor->DrawColliders)
    {
        World* world = (World*)gameMemory->World;

        EntityIteratorFlags iteratorFlags = EntityIteratorFlags_Hierarchical_SkipDisabled;
        EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, iteratorFlags);
        while (Entity_IteratorNext(&iterator))
        {
            Entity* entity = Entity_Get(iterator.Current);
            
            if (entity->Enabled && HAS_FLAGS(entity->Components, EntityComponentFlags_Rigidbody))
            {
                glm::vec4 color = glm::vec4(1,1,1,1);
                switch (entity->Rigidbody.BodyType)
                {
                    case RigidbodyType_Static:
                        color = glm::vec4(1, 1, 1, 0.8f);
                        break;
                    case RigidbodyType_Kinematic:
                        color = glm::vec4(0, 1, 0, 1.0f);
                        break;
                    case RigidbodyType_Dynamic:
                        color = glm::vec4(0, 0, 1, 1.0f);
                        break;
                }

                switch (world->WorldMode)
                {
                    case WorldMode_Edit:
                    {
                        Transform worldPose = Entity_GetWorldPose(iterator.Current);

                        // Draw Collider center
                        glm::vec3 localCenter = entity->Rigidbody.Collider.Center;
                        glm::vec3 worldCenter = worldPose.Position + worldPose.Rotation * (localCenter * entity->WorldLossyScale);
                        Debug_Cube(worldCenter, worldPose.Rotation, glm::vec3(0.01f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));

                        switch (entity->Rigidbody.Collider.Type)
                        {
                            case ColliderType_Invalid:
                                break;

                            case ColliderType_Box:
                            {
                                glm::vec3 halfExtent = entity->Rigidbody.Collider.Box.HalfSize * entity->WorldLossyScale;

                                Debug_Cube(worldCenter, worldPose.Rotation, halfExtent, color);
                            }
                            break;

                            case ColliderType_Sphere:
                            {
                                f32 radius = entity->Rigidbody.Collider.Sphere.Radius;

                                Debug_Sphere(worldCenter, worldPose.Rotation, radius, color);
                            }
                            break;

                            default:
                                SDL_Log("Draw for ColliderType %u isn't implemented!", entity->Rigidbody.BodyType);
                                break;
                        }
                    }
                    break;

                    case WorldMode_Play:
                    {
                        rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)entity->Rigidbody.Ptr;
                        if (rigidbody != nullptr && rigidbody->isActive())
                        {
                            rp3d::Collider* collider = rigidbody->getCollider(0);

                            rp3d::Transform worldPose = collider->getLocalToWorldTransform();
                            rp3d::Vector3 worldPosition = worldPose.getPosition();
                            glm::vec3 position = glm::vec3(worldPosition.x, worldPosition.y, worldPosition.z);

                            rp3d::Quaternion worldRotation = worldPose.getOrientation();
                            glm::quat rotation = glm::quat(worldRotation.w, worldRotation.x, worldRotation.y, worldRotation.z);

                            // Draw Collider center
                            Debug_Cube(position, rotation, glm::vec3(0.01f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
                            
                            // Draw Collider
                            rp3d::CollisionShape* collisionShape = collider->getCollisionShape();
                            rp3d::CollisionShapeName shapeName = collisionShape->getName();
                            switch (collisionShape->getType())
                            {
                                case rp3d::CollisionShapeType::CONVEX_POLYHEDRON:
                                {
                                    Assert(shapeName == rp3d::CollisionShapeName::BOX);

                                    rp3d::BoxShape* boxShape = (rp3d::BoxShape*)collisionShape;

                                    rp3d::Vector3 halfExtends = boxShape->getHalfExtents();
                                    glm::vec3 extends = glm::vec3(halfExtends.x, halfExtends.y, halfExtends.z);
                            
                                    Debug_Cube(position, rotation, extends, color);
                                }
                                break;

                                case rp3d::CollisionShapeType::SPHERE:
                                {
                                    Assert(shapeName == rp3d::CollisionShapeName::SPHERE);

                                    rp3d::SphereShape* sphereShape = (rp3d::SphereShape*)collisionShape;

                                    rp3d::decimal radius = sphereShape->getRadius();
                                    glm::vec3 extends = glm::vec3(radius);
                            
                                    Debug_Sphere(position, rotation, radius, color);
                                }
                                break;
                            }
                        }
                    }
                    break;

                    default:
                        Assert(false && "Unreachable");
                        break;
                }
            }
        }
    }

    // Light Gizmos
    if (editor->DrawLightGizmos)
    {
        EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
        while (Entity_IteratorNext(&iterator))
        {
            Entity* entity = Entity_Get(iterator.Current);
            if (entity->Type != EntityType_Light) continue;

            switch (entity->Data.Light.Type)
            {
                case LightType_Directional:
                    break;

                case LightType_Point:
                {
                    Debug_Sphere(
                        entity->WorldTRS[3], 
                        glm::identity<glm::quat>(), 
                        entity->Data.Light.Radius, 
                        glm::vec4(glm::vec3(entity->Data.Light.Color), entity->Enabled ? 1.0f : 0.2f));
                } break;

                case LightType_Spot:
                {
                     
                } break; 

                default:
                    break;
            }
        }
    }

    // Draw Off-Mesh Connections
    if (editor->DrawOffMeshConnections && world->NavMesh)
    {
        NavMesh* navMesh = world->NavMesh;

        i32 maxTiles = navMesh->NavMesh->getMaxTiles();
        for (i32 tileIndex = 0; tileIndex < maxTiles; tileIndex++)
        {
            const dtMeshTile* tile = ((const dtNavMesh*)navMesh->NavMesh)->getTile(tileIndex);
            if (!tile || !tile->header)
            {
                continue;
            }

            for (i32 i = 0; i < tile->header->offMeshConCount; i++)
            {
                const dtOffMeshConnection* connection = &tile->offMeshCons[i];
                
                f32 radius = connection->rad;

                glm::vec3 pointA = *(glm::vec3*)&connection->pos[0];
                glm::vec3 pointB = *(glm::vec3*)&connection->pos[3];

                bool bidirectional = HAS_FLAGS(connection->flags, DT_OFFMESH_CON_BIDIR);

                const dtPoly* poly = &tile->polys[connection->poly];
                if (poly->getType() != DT_POLYTYPE_OFFMESH_CONNECTION)
                {
                    SDL_Log("poly->getType() != DT_POLYTYPE_OFFMESH_CONNECTION");
                    continue;
                }

                glm::vec4 pointsColor = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
                glm::vec3 directionColor = glm::vec3(1.0f, 0.0f, 0.0f);

                Debug_Sphere(pointA, glm::identity<glm::quat>(), radius, pointsColor);
                Debug_Sphere(pointB, glm::identity<glm::quat>(), radius, pointsColor);
                Debug_Arrow(pointA, pointB, directionColor, 0.05f, 0.1f, false, bidirectional);
            }
        }
    }

    // Draw UI
    if (editor->DrawUI) 
    {
        //ImGui::ShowStyleEditor();

        // Create a dockspace in main viewport, where central node is transparent.
        ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);

        // Custom Menus
        {
            // Entity Combo Box
            {
                if (ImGui::BeginPopupEx(editor->EntityComboContext.Id, ImGuiWindowFlags_None))
                {
                    editor->EntityComboContext.Requested = false;

                    if (ImGui::Selectable("UNSELECT"))
                    {
                        *editor->EntityComboContext.Current = ENTITY_NIL_HANDLE;
                        ImGui::CloseCurrentPopup();
                    }

                    if (editor->EntityComboContext.ExpectedType == EntityType_Nil)
                    {
                        if (ImGui::Selectable("ANY"))
                        {
                            editor->EntityComboContext.ExpectedType = EntityType_Root;
                            editor->EntityComboContext.Requested = true;
                        }

#define X(name, value) if (ImGui::Selectable(#name)) { editor->EntityComboContext.ExpectedType = value; editor->EntityComboContext.Requested = true; }
                        EntityType_VALUES()
#undef X

                    }
                    else
                    {
                        EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
                        while (Entity_IteratorNext(&iterator))
                        {
                            Entity* entity = Entity_Get(iterator.Current);

                            bool correctType =
                                editor->EntityComboContext.ExpectedType == EntityType_Root
                                || editor->EntityComboContext.ExpectedType == entity->Type;

                            bool hasComponents = HAS_FLAGS(entity->Components, editor->EntityComboContext.RequiredComponents);

                            if (correctType && hasComponents)
                            {
                                Entity* currentEntity = Entity_Get(iterator.Current);

                                ImGui::PushID(currentEntity);

                                bool selected = currentEntity->Handle == *editor->EntityComboContext.Current;

                                String label = Str_Format(gameMemory->FrameArena, "%S [%u]", currentEntity->Name, currentEntity->Handle);
                                if (ImGui::Selectable(Str_ToCStr(label), selected))
                                {
                                    *editor->EntityComboContext.Current = currentEntity->Handle;
                                    ImGui::CloseCurrentPopup();
                                }

                                if (selected)
                                {
                                    ImGui::SetItemDefaultFocus();
                                }

                                if (ImGui::IsItemHovered())
                                {
                                    glm::vec3 worldPosition = currentEntity->WorldTRS[3];
                                    Highlight_Arrow(worldPosition);
                                }

                                ImGui::PopID();
                            }
                        }
                    }

                    ImGui::EndPopup();
                }
            }
        }

        // Main Menu
        {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 5));
            if (ImGui::BeginMainMenuBar())
            {
                f32 menuHeight = ImGui::GetFrameHeight();

                ImGui::PopStyleVar();

                if (ImGui::BeginMenu("Window"))
                {
                    for (u32 i = 1; i < EditorWindowType_Count; i++)
                    {
                        String windowName = EditorWindowType_ToString((EditorWindowType)i);
                        char* label = Str_ToCStr(windowName);
                        ImGui::Checkbox(label, &editor->Windows[i].Open);
                    }
                    ImGui::EndMenu();
                }

                if (ImGui::BeginMenu("World"))
                {                    
                    if (ImGui::BeginPopup("New World"))
                    {
                        const u32 bufferSize = 512;
                        static char buffer[bufferSize + 1] = {};

                        ImGui::InputText("Name", buffer, bufferSize);

                        ImGui::BeginDisabled(Str_FromCStr(buffer).Size < 1);
                        if (ImGui::Button("Create"))
                        {
                            WorldCommand command{};
                            command.Type = WorldCommand_New;
                            command.New.Name = Str_FromCStr(buffer);
                            World_SubmitCommand(command);
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();

                        ImGui::EndPopup();
                    }

                    if (ImGui::BeginPopup("Confirm Discard"))
                    {
                        ImGui::Text("Discard Changes?");

                        if (ImGui::Button("Yes"))
                        {
                            WorldCommand command{};
                            command.Type = WorldCommand_Reload;
                            World_SubmitCommand(command);
                            ImGui::CloseCurrentPopup();
                        }
                        if (ImGui::Button("No"))
                        {
                            ImGui::CloseCurrentPopup();
                        }

                        ImGui::EndPopup();
                    }

                    if (ImGui::Button("New World"))
                    {
                        ImGui::OpenPopup("New World");
                    }
                    
                    if (ImGui::Button("Save"))
                    {
                        WorldCommand command{};
                        command.Type = WorldCommand_Save;
                        World_SubmitCommand(command);
                    }

                    if (ImGui::Button("Discard Changes"))
                    {
                        ImGui::OpenPopup("Confirm Discard");
                    }

                    ImGui::Dummy(ImVec2(1, 25));
                    ImGui::SeparatorText("Load World");

                    u64 worldCount = 0;
                    WorldInfo* worlds = World_ListAllWorlds(g_GameMemory.FrameArena, &worldCount);
                    for (u32 i = 0; i < worldCount; i++)
                    {
                        bool selected = world->Info.Id == worlds[i].Id;
                        char* name = Str_ToCStr(worlds[i].Name, g_GameMemory.FrameArena);
                        if (ImGui::Selectable(name, selected))
                        {
                            WorldCommand command{};
                            command.Type = WorldCommand_Load;
                            command.Load.Target = worlds[i].Id;
                            World_SubmitCommand(command);
                        }
                    }

                    ImGui::EndMenu();
                }

                // Transform Handle Space Toggle
                {
                    AssetHandle icon = editor->TransformHandleWorldSpace
                        ? assets->Engine.Icons.WorldSpace
                        : assets->Engine.Icons.LocalSpace;

                    ImGui::SetCursorPosY(-(ImGui::GetStyle().FramePadding.y));
                    Asset* textureAsset = Assets_Get(icon, AssetType_Texture);
                    if (ImGui::ImageButton("##Transform Space", textureAsset->Texture.ImTextureRef, ImVec2(menuHeight, menuHeight)))
                    {
                        editor->TransformHandleWorldSpace = !editor->TransformHandleWorldSpace;
                    }
                }

                // Draw Colliders Toggle
                {
                    ImGui::SetCursorPosY(-(ImGui::GetStyle().FramePadding.y));
                    Asset* textureAsset = Assets_Get(assets->Engine.Icons.Colliders, AssetType_Texture);
                    ImVec4 bgColor = editor->DrawColliders
                        ? ImVec4(1, 1, 1, 0.3f)
                        : ImVec4(1, 1, 1, 0);
                    if (ImGui::ImageButtonEx(ImGui::GetID("##Draw Colliders"), textureAsset->Texture.ImTextureRef, ImVec2(menuHeight, menuHeight), ImVec2(0,0), ImVec2(1,1), bgColor, ImVec4(1,1,1,1)))
                    {
                        editor->DrawColliders = !editor->DrawColliders;
                    }
                }

                // Light Gizmos Toggle
                {
                    ImGui::SetCursorPosY(-(ImGui::GetStyle().FramePadding.y) + 1);
                    Asset* textureAsset = Assets_Get(assets->Engine.Icons.LightGizmos, AssetType_Texture);
                    ImVec4 bgColor = editor->DrawLightGizmos
                        ? ImVec4(1, 1, 1, 0.3f)
                        : ImVec4(1, 1, 1, 0);
                    if (ImGui::ImageButtonEx(ImGui::GetID("##Draw Light Gizmos"), textureAsset->Texture.ImTextureRef, ImVec2(menuHeight-2, menuHeight-2), ImVec2(0, 0), ImVec2(1, 1), bgColor, ImVec4(1, 1, 1, 1)))
                    {
                        editor->DrawLightGizmos = !editor->DrawLightGizmos;
                    }
                }

                // Draw Basis Vectors Toggle
                {
                    ImGui::SetCursorPosY(-(ImGui::GetStyle().FramePadding.y) + 1);
                    Asset* textureAsset = Assets_Get(assets->Engine.Icons.Basis, AssetType_Texture);
                    ImVec4 bgColor = editor->DrawBasisVectors
                        ? ImVec4(1, 1, 1, 0.3f)
                        : ImVec4(1, 1, 1, 0);
                    if (ImGui::ImageButtonEx(ImGui::GetID("##Draw Basis Vectors"), textureAsset->Texture.ImTextureRef, ImVec2(menuHeight-2, menuHeight-2), ImVec2(0, 0), ImVec2(1, 1), bgColor, ImVec4(1, 1, 1, 1)))
                    {
                        editor->DrawBasisVectors = !editor->DrawBasisVectors;
                    }
                }

                // Room Editor Toggle
                {
                    ImGui::SetCursorPosY(-(ImGui::GetStyle().FramePadding.y) + 1);
                    Asset* textureAsset = Assets_Get(assets->Engine.Icons.RoomEditor, AssetType_Texture);
                    ImVec4 bgColor = editor->Mode == EditorMode_Rooms
                        ? ImVec4(1, 1, 1, 0.3f)
                        : ImVec4(1, 1, 1, 0);
                    if (ImGui::ImageButtonEx(ImGui::GetID("##Room Editor Toggle"), textureAsset->Texture.ImTextureRef, ImVec2(menuHeight - 4, menuHeight - 4), ImVec2(0, 0), ImVec2(1, 1), bgColor, ImVec4(1, 1, 1, 1)))
                    {
                        editor->Mode = !editor->Mode;
                    }
                }

                // Center
                {
                    f32 center = ImGui::GetWindowWidth() * 0.5f;
                    f32 button_width = (menuHeight + ImGui::GetStyle().FramePadding.x * 2.0f) * 2;

                    ImGui::SetCursorPosX(center - button_width * 0.5f);

                    {
                        Asset* icon = world->WorldMode == WorldMode_Play
                            ? Assets_Get(assets->Engine.Icons.Stop, AssetType_Texture)
                            : Assets_Get(assets->Engine.Icons.Start, AssetType_Texture);

                        ImGui::SetCursorPosY(-(ImGui::GetStyle().FramePadding.y));
                        if (ImGui::ImageButton("##Start Button", icon->Texture.ImTextureRef, ImVec2(menuHeight, menuHeight)))
                        {
                            WorldCommand command{};
                            command.Type = WorldCommand_SwitchMode;
                            World_SubmitCommand(command);
                        }
                    }

                    {
                        Asset* icon = Assets_Get(assets->Engine.Icons.Pause, AssetType_Texture);

                        ImGui::BeginDisabled(world->WorldMode == WorldMode_Edit);
                        ImGui::SetCursorPosY(-(ImGui::GetStyle().FramePadding.y));
                        if (ImGui::ImageButton("##Pause Button", icon->Texture.ImTextureRef, ImVec2(menuHeight, menuHeight)))
                        {

                        }
                        ImGui::EndDisabled();
                    }
                }

                ImGui::EndMainMenuBar();
            }
        }

        // World Info
        if (editor->Windows[EditorWindowType_WorldInfo].Open)
        {
            if (ImGui::Begin("World Info", &editor->Windows[EditorWindowType_WorldInfo].Open))
            {
                ImGui::SeparatorText("Entities");

                ImGui::Text("Entities Count (Includes Root): %llu", world->EntitiesCount);
                ImGui::Text("Next Free Index: %llu", world->NextFreeIndex);
                ImGui::Text("Furthermost Entity Index: %llu", world->FurthermostEntityIndex);

                ImGui::NewLine();

                ImGui::SeparatorText("Game Related");

                ImGui::Checkbox("Control Camera", &world->ControlCamera);
                ImGui::Checkbox("Control Player", &world->ControlPlayer);
                ImGui::Checkbox("Control AI", &world->ControlAI);

                ImGui::NewLine();
                
                Entity* player = Entity_Get(world->Player);
                Entity* controlledEntity = Entity_Get(world->ControlledEntity);
                ImGui::Text("Player: %llu (%#010x)", player->Handle, player->Handle);
                ImGui::Text("Controlled Entity: %llu (%#010x)", controlledEntity->Handle, controlledEntity->Handle);

                ImGui::NewLine();

                ImGui::SeparatorText("Time");

                ImGui::SliderFloat("Time Scale", &gameMemory->TimeScale, 0.0f, 5.0f);
                ImGui::SameLine(); if (ImGui::Button("Reset")) gameMemory->TimeScale = 1.0f;

                ImGui::Text("Delta Time: %.6f", gameMemory->DeltaTimeS);
                ImGui::Text("Unscaled Delta Time: %.6f", gameMemory->UnscaledDeltaTimeS);

                ImGui::NewLine();

                ImGuiTreeNodeFlags nodeFlags =
                    ImGuiTreeNodeFlags_None
                    | ImGuiTreeNodeFlags_Framed
                    | ImGuiTreeNodeFlags_SpanAvailWidth
                    | ImGuiTreeNodeFlags_DrawLinesFull;
                if (ImGui::TreeNodeEx("Entities", nodeFlags))
                {
                    Entity* selectedEntity = Entity_Get(editor->SelectedEntity);

                    // NOTE(yarik): Color HEXes should be in Little-Endian form
                    ImU32 selectedCellColor = 0xFF2A9CC9;
                    ImU32 relativeOfSelectedCellColor = 0xFF45A914;
                    ImU32 validCellColor = 0xFF2B5E12;
                    ImU32 invalidCellColor = 0xFF4528B0;
                    ImU32 disabledCellColor = 0xFF142B09;
                    ImU32 uninitializedCellColor = 0xFF252525;

                    ImGuiSelectableFlags selectableFlags =
                        ImGuiSelectableFlags_None
                        | ImGuiSelectableFlags_SelectOnClick
                        | ImGuiSelectableFlags_SelectOnNav;

                    const i32 columns = 16;

                    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

                    if (ImGui::BeginTable("EntityViewTable", columns, ImGuiTableFlags_BordersInner))
                    {
                        bool selectedEntityHasParent = selectedEntity->Parent != ENTITY_NIL_HANDLE;
                        bool selectedEntityHasPrevSibling = selectedEntity->PrevSibling != ENTITY_NIL_HANDLE;
                        bool selectedEntityHasNextSibling = selectedEntity->NextSibling != ENTITY_NIL_HANDLE;
                        bool selectedEntityHasFirstChild = selectedEntity->FirstChild != ENTITY_NIL_HANDLE;

                        i32 rowsMax = MAX_ENTITIES / columns;
                        for (i32 row = 0; row < rowsMax; row++)
                        {
                            ImGui::TableNextRow();

                            i32 baseOffset = row * columns;
                            for (i32 column = 0; column < columns; column++)
                            {
                                i32 index = baseOffset + column;
                                Entity* entity = &world->Entities[index];

                                bool entityValid = entity->Type != EntityType_Nil;
                                bool entityWasInitializedBefore = entity->Handle != ENTITY_NIL_HANDLE;

                                Assert((ENTITY_IDX(entity->Handle) == index) || !entityWasInitializedBefore);

                                ImGui::TableSetColumnIndex(column);

                                bool selected = index == ENTITY_IDX(editor->SelectedEntity) && index != ENTITY_NIL_HANDLE;
                                bool isCurrentRelativeOfSelected =
                                    (selectedEntityHasParent && entity->Handle == selectedEntity->Parent)
                                    || (selectedEntityHasPrevSibling && entity->Handle == selectedEntity->PrevSibling)
                                    || (selectedEntityHasNextSibling && entity->Handle == selectedEntity->NextSibling)
                                    || (selectedEntityHasFirstChild && entity->Handle == selectedEntity->FirstChild);

                                // Setting cell color
                                {
                                    ImU32 cellBackgroundColor;
                                    if (selected)
                                    {
                                        cellBackgroundColor = selectedCellColor;
                                    }
                                    else if (entityWasInitializedBefore)
                                    {
                                        if (isCurrentRelativeOfSelected)
                                        {
                                            cellBackgroundColor = relativeOfSelectedCellColor;
                                        }
                                        else if (entity->Enabled)
                                        {
                                            if (entityValid)
                                            {
                                                cellBackgroundColor = validCellColor;
                                            }
                                            else
                                            {
                                                cellBackgroundColor = invalidCellColor;
                                            }
                                        }
                                        else
                                        {
                                            cellBackgroundColor = disabledCellColor;
                                        }
                                    }
                                    else
                                    {
                                        cellBackgroundColor = uninitializedCellColor;
                                    }

                                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, cellBackgroundColor);
                                }

                                String cellName;
                                if (selectedEntityHasParent && entity->Handle == selectedEntity->Parent)
                                {
                                    cellName = STR("Parent");
                                }
                                else if (selectedEntityHasPrevSibling && entity->Handle == selectedEntity->PrevSibling)
                                {
                                    cellName = STR("Prev");
                                }
                                else if (selectedEntityHasNextSibling && entity->Handle == selectedEntity->NextSibling)
                                {
                                    cellName = STR("Next");
                                }
                                else if (selectedEntityHasFirstChild && entity->Handle == selectedEntity->FirstChild)
                                {
                                    cellName = STR("Child");
                                }
                                else
                                {
                                    cellName = Str_FromU64(index, gameMemory->FrameArena);
                                }

                                ImGui::PushID(index);

                                if (ImGui::Selectable(Str_ToCStr(cellName), &selected, selectableFlags))
                                {
                                    editor->SelectedEntityDeferred = entityValid
                                        ? entity->Handle
                                        : index;
                                }

                                ImGui::PopID();
                            }
                        }
                        
                        ImGui::EndTable();
                    }

                    ImGui::PopStyleColor();

                    ImGui::TreePop();
                }
            }
            ImGui::End();
        }

        // Entities Hierarchy
        if (editor->Windows[EditorWindowType_Hierarchy].Open)
        {
            if (ImGui::Begin("Entities", &editor->Windows[EditorWindowType_Hierarchy].Open, ImGuiWindowFlags_MenuBar))
            {
                if (ImGui::BeginMenuBar())
                {
                    ImGui::Text("World: " STR_FMT, STR_ARG(world->Info.Name));
                    ImGui::EndMenuBar();
                }

                // Clear last focused item ID from window, when it's unfocused
                ImGuiWindow* window = ImGui::GetCurrentWindow();
                window->NavLastIds[ImGuiNavLayer_Main] = 0;
                
                // Draw Hierarchy
                DrawHierarchyNodeRecursive(world->Root, editor);

                // Drag & Drop Empty Bottom Area
                {
                    ImGui::PushStyleColor(ImGuiCol_DragDropTarget, editor->AccentColor);

                    ImVec2 regionAvail = ImGui::GetContentRegionAvail();
                    ImGui::Dummy(regionAvail.y <= 20.0f ? ImVec2(regionAvail.x, 50.0f) : regionAvail);

                    if (ImGui::BeginDragDropTarget())
                    {
                        const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("EntityHandle");
                        if (payload)
                        {
                            Assert(payload->DataSize == sizeof(EntityHandle));
                            EntityHandle dragDropEntity = *(const EntityHandle*)payload->Data;

                            Entity_Hierarchy_InsertAsLastChild(dragDropEntity, world->Root);
                        }

                        ImGui::EndDragDropTarget();
                    }

                    ImGui::PopStyleColor();
                }

                // Select first Entity as SelectedEntity, when Up/Down arrow pressed
                if (ImGui::IsWindowFocused() && editor->SelectedEntity == ENTITY_NIL_HANDLE
                    && (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow)))
                {
                    editor->SelectedEntityDeferred = Entity_Get(world->Root)->FirstChild;
                }

                // Unselect SelectedEntity on click on empty space
                if (ImGui::IsWindowHovered()
                    && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    editor->SelectedEntityDeferred = ENTITY_NIL_HANDLE;
                    ImGui::SetFocusID(window->ID, window);
                }

                // Context menu
                if (ImGui::BeginPopupContextWindow())
                {
                    if (ImGui::Selectable("Add Empty"))
                    {
                        if (editor->SelectedEntity == ENTITY_NIL_HANDLE)
                        {
                            Entity* empty = Entity_Add(EntityType_Geometry, STR("Empty"));

                            editor->SelectedEntityDeferred = empty->Handle;
                        }
                        else
                        {
                            Entity* empty = Entity_CreateDetached(EntityType_Geometry, STR("Empty"));
                            Entity_Hierarchy_InsertAsLastChild(empty->Handle, editor->SelectedEntity);

                            editor->SelectedEntityDeferred = empty->Handle;
                        }


                        ImGui::CloseCurrentPopup();
                    }

                    ImGui::BeginDisabled(editor->SelectedEntity == ENTITY_NIL_HANDLE);

                    if (ImGui::Selectable("Add Parent"))
                    {
                        Entity* parent = Entity_CreateDetached(EntityType_Geometry, STR("Empty"));

                        Entity_Hierarchy_InsertAfter(parent->Handle, editor->SelectedEntity);
                        Entity_Hierarchy_InsertAsFirstChild(editor->SelectedEntity, parent->Handle);

                        editor->SelectedEntityDeferred = parent->Handle;

                        ImGui::CloseCurrentPopup();
                    }

                    if (ImGui::Selectable("Duplicate"))
                    {
                        editor->SelectedEntityDeferred = Entity_Clone(editor->SelectedEntity);
                        ImGui::CloseCurrentPopup();
                    }

                    if (ImGui::Selectable("Remove Entity"))
                    {
                        Entity_Remove(editor->SelectedEntity);
                        editor->SelectedEntityDeferred = ENTITY_NIL_HANDLE;
                        ImGui::CloseCurrentPopup();
                    }

                    ImGui::SeparatorText("Prefabs");

                    Entity* selectedEntity = Entity_Get(editor->SelectedEntity);
                    bool isPrefabInstance = HAS_FLAGS(selectedEntity->Flags, EntityFlags_PrefabInstance);

                    ImGui::BeginDisabled(isPrefabInstance);
                    if (ImGui::Selectable("Pack Prefab"))
                    {
                        Prefab_Pack(editor->SelectedEntity);
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndDisabled();

                    ImGui::BeginDisabled(!isPrefabInstance);
                    {
                        Asset* prefabAsset = Assets_GetById(selectedEntity->PrefabId, AssetType_Prefab);

                        ImGui::BeginDisabled(!prefabAsset->IsMutable);
                        if (ImGui::Selectable("Overwrite Prefab (Apply Changes)\n[Prefab should be mutable]"))
                        {
                            Prefab_Overwrite(editor->SelectedEntity, selectedEntity->PrefabId);
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::EndDisabled();

                        if (ImGui::Selectable("Unpack Prefab"))
                        {
                            Prefab_Unpack(editor->SelectedEntity);
                            ImGui::CloseCurrentPopup();
                        }
                    }
                    ImGui::EndDisabled();

                    ImGui::EndDisabled();

                    ImGui::EndPopup();
                }

                // Handling Keyboard Input
                if (ImGui::IsWindowFocused()
                    && editor->SelectedEntity != ENTITY_NIL_HANDLE
                    && editor->SelectedEntity != world->Root)
                {

                    if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) && ImGui::IsKeyPressed(ImGuiKey_D, false))
                    {
                        editor->SelectedEntityDeferred = Entity_Clone(editor->SelectedEntity);
                    }

                    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
                    {
                        Entity_Remove(editor->SelectedEntity);
                        editor->SelectedEntityDeferred = ENTITY_NIL_HANDLE;
                    }
                }
            }
            ImGui::End();
        }

        {}//Viewport
        {
            ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::SetNextWindowBgAlpha(0.0f);
            ImGui::Begin("Viewport", nullptr, 
                ImGuiWindowFlags_NoScrollbar 
                | ImGuiWindowFlags_NoScrollWithMouse  
            );

            ImGuiIO& io = ImGui::GetIO();
            editor->PassthroughMouseInput = !io.WantCaptureMouse || ImGui::IsWindowHovered(ImGuiHoveredFlags_DockHierarchy);
            editor->PassthroughKeyboardInput = !io.WantCaptureKeyboard || ImGui::IsWindowFocused();

            // NOTE(yarik): We should skip one frame, in order to let other windows focus first.
            if (editor->FocusViewportInNextFrame)
            {
                ImGui::SetWindowFocus();
                
                editor->FocusViewportInNextFrame = false;
            }

            bool isAnyButtonClicked =
                ImGui::IsMouseClicked(ImGuiMouseButton_Left)
                || ImGui::IsMouseClicked(ImGuiMouseButton_Middle)
                || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
            if (editor->PassthroughMouseInput && isAnyButtonClicked)
            {
                editor->FocusViewportInNextFrame = true;
            }

            Renderer* renderer = (Renderer*)g_GameMemory.Renderer;
            camera->RenderToSwapchain = false;

            ImGui::Image(
                renderer->Targets.FrameBufferOutput->Frames[renderer->CurrentFrameIndex].ImGuiDescriptorSet,
                ImGui::GetContentRegionAvail());
            
            ImVec2 imageMin = ImGui::GetItemRectMin();
            ImVec2 imageMax = ImGui::GetItemRectMax();

            camera->Viewport.Min = glm::vec2(imageMin.x, imageMin.y);
            camera->Viewport.Max = glm::vec2(imageMax.x, imageMax.y);

            editor->CameraRay = Camera_MousePixelPositionToWorldRay(camera, input->MousePosition);

            ImGui::End();

            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }

        // Config
        if (editor->Windows[EditorWindowType_Config].Open)
        {
            Config* config = &editor->ConfigEdited;

#define HIGHLIGHT_CHANGED(equal, line) {                                                                        \
                bool changed = !(equal);                                                                        \
                if (changed) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextLink)); \
                line;                                                                                           \
                if (changed) ImGui::PopStyleColor();                                                            \
            }

            if (ImGui::Begin("Config", &editor->Windows[EditorWindowType_Config].Open))
            {
                HIGHLIGHT_CHANGED(config->WindowSize == editor->ConfigApplied.WindowSize, ImGui::DragFloat2("Window Size", (float*)&config->WindowSize));
                
                HIGHLIGHT_CHANGED(Str_Compare(config->DataPath, editor->ConfigApplied.DataPath) == 0,
                {
                    const u32 bufferLength = 512;
                    static char buffer[bufferLength + 1];

                    if (Str_FromCStr(buffer).Size < 1)
                    {
                        memcpy_s(buffer, bufferLength, config->DataPath.Data, config->DataPath.Size);
                    }

                    if (ImGui::InputText("Data Path", buffer, bufferLength))
                    {
                        config->DataPath = Str_Copy(Str_FromCStr(buffer), g_GameMemory.PermanentArena);
                    }
                });
                
                HIGHLIGHT_CHANGED(Str_Compare(config->LLMPath, editor->ConfigApplied.LLMPath) == 0,
                {
                    const u32 bufferLength = 512;
                    static char buffer[bufferLength + 1];

                    if (Str_FromCStr(buffer).Size < 1)
                    {
                        memcpy_s(buffer, bufferLength, config->LLMPath.Data, config->LLMPath.Size);
                    }

                    if (ImGui::InputText("LLM Path", buffer, bufferLength))
                    {
                        config->LLMPath = Str_Copy(Str_FromCStr(buffer), g_GameMemory.PermanentArena);
                    }
                });

                HIGHLIGHT_CHANGED(config->LLMModelType == editor->ConfigApplied.LLMModelType,
                {
                    if (ImGui::BeginCombo("LLM Model Type", Str_ToCStr(LLM_ModelType_ToString(config->LLMModelType)), 0))
                    {
                        for (u32 i = 0; i < LLM_ModelType_COUNT; i++)
                        {
                            ImGui::PushID(i);

                            if (ImGui::Selectable(Str_ToCStr(LLM_ModelType_ToString(i))))
                            {
                                config->LLMModelType = i;
                            }

                            ImGui::PopID();
                        }

                        ImGui::EndCombo();
                    }
                });

                ImGui::Dummy(ImVec2(1, 50));

                static bool reboot = false;
                ImGui::TextDisabled("Config changes are applied on reboot.");
                if (ImGui::Button("Save"))
                {
                    PathStyle dataPathStyle = Path_GetStyle(config->DataPath);
                    config->DataPath = Path_ConvertSlashes(config->DataPath, dataPathStyle, g_GameMemory.PermanentArena);

                    PathStyle llmPathStyle = Path_GetStyle(config->LLMPath);
                    config->LLMPath = Path_ConvertSlashes(config->LLMPath, llmPathStyle, g_GameMemory.PermanentArena);

                    String serialized = SerializeConfig(config, g_GameMemory.FrameArena);
                    String configPath = GetConfigFilePath();
                    File_Write(configPath, serialized);

                    editor->ConfigApplied = editor->ConfigEdited;

                    if (reboot) g_GameMemory.RebootRequested = true;
                }
                ImGui::SameLine();
                ImGui::Checkbox("Reboot", &reboot);
            }
            ImGui::End();

#undef HIGHLIGHT_CHAGED
        }

        // Prefabs
        if (editor->Windows[EditorWindowType_Prefabs].Open)
        {
            if (ImGui::Begin("Prefabs", &editor->Windows[EditorWindowType_Prefabs].Open))
            {
                static EntityHandle contextHandle = PREFAB_NIL_HANDLE;

                for (u32 i = 0; i < world->PrefabEntityCount; i++)
                {
                    Entity* prefab = &world->PrefabEntities[i];
                    prefab = Prefab_Get(prefab->Handle);
                    if (prefab->Handle == PREFAB_NIL_HANDLE
                        || prefab->Parent != PREFAB_NIL_HANDLE
                        // NOTE(yarik): This is very dumb
                        || prefab->Handle == assets->Engine.ModelPrefabs.TrahslationHandle
                        || prefab->Handle == assets->Engine.ModelPrefabs.TrahslationHandleMid
                        || prefab->Handle == assets->Engine.ModelPrefabs.TrahslationHandleFat
                        || prefab->Handle == assets->Engine.ModelPrefabs.RotationHandle
                        || prefab->Handle == assets->Engine.ModelPrefabs.RotationHandleMid
                        || prefab->Handle == assets->Engine.ModelPrefabs.RotationHandleFat)
                    {
                        continue;
                    }

                    Assert(HAS_FLAGS(prefab->Flags, EntityFlags_Prefab) && "Sanity Check");
                    
                    ImGui::PushID(prefab->Handle);

                    Asset* prefabAsset = Assets_GetById(prefab->PrefabId, AssetType_Prefab);
                    char* prefabName = Str_ToCStr(Path_SkipLastSlash(prefabAsset->FilePath), gameMemory->FrameArena);

                    if (ImGui::Selectable(prefabName, false, ImGuiSelectableFlags_SpanAllColumns))
                    {
                        editor->SelectedEntityDeferred = prefab->Handle;
                    }
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    {
                        contextHandle = prefab->Handle;
                        ImGui::OpenPopup("Prefab Context Menu");
                    }

                    ImGui::PopID();
                }

                if (ImGui::BeginPopupContextWindow("Prefab Context Menu"))
                {
                    if (ImGui::Selectable("Instantiate"))
                    {
                        editor->SelectedEntityDeferred = Prefab_Instantiate(contextHandle);
                        contextHandle = PREFAB_NIL_HANDLE;
                        ImGui::CloseCurrentPopup();
                    }

                    if (ImGui::Selectable("Update All Instances"))
                    {
                        Entity* prefabEntity = Prefab_Get(contextHandle);
                        Assert(HAS_FLAGS(prefabEntity->Flags, EntityFlags_Prefab));
                        Prefab_UpdateAllInstances(prefabEntity->PrefabId);
                        ImGui::CloseCurrentPopup();
                    }

                    ImGui::EndPopup();
                }
            }
            ImGui::End();
        }

#pragma region Inspector
        if (editor->Windows[EditorWindowType_Inspector].Open)
        {
            if (ImGui::Begin("Inspector", &editor->Windows[EditorWindowType_Inspector].Open))
            {
                ImGuiTreeNodeFlags inspectorNodeFlags =
                    ImGuiTreeNodeFlags_None
                    | ImGuiTreeNodeFlags_Framed
                    | ImGuiTreeNodeFlags_SpanAvailWidth
                    | ImGuiTreeNodeFlags_DrawLinesFull
                    | ImGuiTreeNodeFlags_DefaultOpen
                    | ImGuiTreeNodeFlags_None;

                ImGuiTreeNodeFlags componentNodeFlags =
                    inspectorNodeFlags
                    | ImGuiTreeNodeFlags_AllowOverlap;

                if (editor->SelectedEntity != ENTITY_NIL_HANDLE)
                {
                    // NOTE(yarik): Does some magic to remove empty space after inputs
                    ImGui::PushItemWidth(-FLT_MIN);

                    // Lock Button
                    {
                        ImVec2 regionAvailable = ImGui::GetContentRegionAvail();

                        f32 buttonWidth = regionAvailable.x * 0.95f;
                        f32 buttonHeight = ImGui::GetFontSize() * 2.0f;
                        f32 dummyWidth = (regionAvailable.x - buttonWidth) * 0.2f;

                        ImGui::Dummy(ImVec2(dummyWidth, buttonHeight)); ImGui::SameLine();

                        ImGui::PushStyleColor(ImGuiCol_Button, editor->AccentColor);

                        if (ImGui::Button(editor->SelectedEntityLocked ? "Unlock" : "Lock", ImVec2(buttonWidth, buttonHeight)))
                        {
                            // NOTE(yarik): Don't change SelectedEntity on Unlock
                            editor->SelectedEntityLocked = !editor->SelectedEntityLocked;
                            editor->SelectedEntityDeferred = editor->SelectedEntity;
                        }

                        ImGui::PopStyleColor();
                    }

                    bool inspectingPrefab = ENTITY_PREFAB(editor->SelectedEntity);

                    // NOTE(yarik): The idea of the Inspector is to INSPECT any entity data.
                    // So, we need to access entity directly, bypassing Entity_Get().
                    u64 indexInArray = ENTITY_IDX(editor->SelectedEntity);
                    Entity* selectedEntity = inspectingPrefab
                        ? &world->PrefabEntities[indexInArray]
                        : &world->Entities[indexInArray];

                    bool inspectingPrefabInstance = HAS_FLAGS(world->Entities[indexInArray].Flags, EntityFlags_PrefabInstance);

                    bool readonlyMode = inspectingPrefab;

                    ImGui::BeginDisabled(readonlyMode);

                    ImGui::NewLine();
                    
                    ImGui::TextDisabled("Index (In Array): %llu (%#010x)", indexInArray, indexInArray);

                    // Entity Id
                    {
                        ImGui::Text("Handle: %llu (%#010x)", selectedEntity->Handle, selectedEntity->Handle);

                        // TODO(yarik): Tweak Generation and Index appearence
                        ImGui::Text("Generation: %llu (%#010x)", ENTITY_GEN(selectedEntity->Handle), ENTITY_GEN(selectedEntity->Handle));
                        ImGui::Text("Index: %llu (%#010x)", ENTITY_IDX(selectedEntity->Handle), ENTITY_IDX(selectedEntity->Handle));

                        if (inspectingPrefabInstance || inspectingPrefab)
                        {
                            ImGui::Text("Prefab Id: %llu (%#010x)", selectedEntity->PrefabId, selectedEntity->PrefabId);
                        }
                    }

                    // Name Field
                    {
                        // NOTE(yarik): It might not work properly if the 'chars' aren't in the same position in Arena
                        u64 size = 1024;
                        char* chars = ALLOC(gameMemory->FrameArena, char, size);
                        memcpy(chars, selectedEntity->Name.Data, selectedEntity->Name.Size);
                        chars[selectedEntity->Name.Size] = 0;

                        ImGui::Text("Name:"); ImGui::SameLine();
                        if (ImGui::InputText("##EntityName", chars, size, ImGuiInputTextFlags_EnterReturnsTrue))
                        {
                            String newName = Str_FromCStr(chars);

                            // If newName has changed
                            if (Str_Compare(selectedEntity->Name, newName) != 0)
                            {
                                selectedEntity->Name = Str_Copy(newName, gameMemory->PermanentArena);
                            }
                        }
                    }

                    // Entity Type
                    {
                        ImGui::Text("Type:"); ImGui::SameLine();
                        if (ImGui::BeginCombo("##EntityType", Str_ToCStr(EntityType_ToString(selectedEntity->Type))))
                        {
                            for (i32 i = EntityType_Root+1; i < EntityType_COUNT; i++)
                            {
                                EntityType type = (EntityType)i;

                                String typeName = EntityType_ToString(type);
                                char* typeNameC = Str_ToCStr(typeName);

                                // NOTE(yarik): Disable ability to select Player type, if one already exists
                                ImGui::BeginDisabled(type == EntityType_Player && world->Player != ENTITY_NIL_HANDLE);

                                if (ImGui::Selectable(typeNameC, type == selectedEntity->Type))
                                {
                                    selectedEntity->Type = type;
                                    
                                    if (selectedEntity->Type == EntityType_Player)
                                    {
                                        Assert(world->Player == ENTITY_NIL_HANDLE);

                                        world->Player = selectedEntity->Handle;
                                        world->ControlledEntity = selectedEntity->Handle;
                                    }
                                }

                                ImGui::EndDisabled();
                            }

                            ImGui::EndCombo();
                        }
                    }

                    ImGui::NewLine();

                    // Enabled
                    {
                        ImGui::Text("Enabled:");
                        ImGui::SameLine();
                        ImGui::Checkbox("##EntityEnabled", &selectedEntity->Enabled);
                    }

                    ImGui::NewLine();

                    // Transform
                    if (ImGui::TreeNodeEx("Transform", inspectorNodeFlags))
                    {
                        // Local Position
                        {
                            ImGui::Text("Position");
                            float* positionPointer = reinterpret_cast<float*>(&selectedEntity->Transform.Position);
                            if (ImGui::DragFloat3("##Position", positionPointer, 0.1f, 0.0f, 0.0f, "%.3f", ImGuiSliderFlags_ColorMarkers))
                            {
                                Entity_UpdateWorldTRSRecursive(selectedEntity->Handle);

                                if (world->WorldMode == WorldMode_Play)
                                {
                                    if (HAS_FLAGS(selectedEntity->Components, EntityComponentFlags_Rigidbody))
                                    {
                                        Transform worldPose = Entity_GetWorldPose(selectedEntity->Handle);
                                        Physics_Teleport(selectedEntity->Rigidbody.Ptr, worldPose.Position, worldPose.Rotation);
                                    }
                                }
                            }
                        }

                        // Local Rotation
                        {
                            ImGui::Text("Rotation (Quaternion)");
                            float* rotationPointer = reinterpret_cast<float*>(&selectedEntity->Transform.Rotation);
                            if (ImGui::DragFloat4("##Rotation", rotationPointer, 0.1f, 0.0f, 0.0f, "%.3f", ImGuiSliderFlags_ColorMarkers))
                            {
                                Entity_UpdateWorldTRSRecursive(selectedEntity->Handle);
                            }
                        }

                        // Local Scale
                        {
                            ImGui::Text("Scale");
                            float* scalePointer = reinterpret_cast<float*>(&selectedEntity->Transform.Scale);
                            if (ImGui::DragFloat3("##Scale", scalePointer, 0.1f, 0, 0, "%.3f", ImGuiSliderFlags_ColorMarkers))
                            {
                                Entity_UpdateWorldTRSRecursive(selectedEntity->Handle);
                            }
                        }

                        ImGui::NewLine();

                        // Local Transform Matrix
                        {
                            ImGui::Text("Transform Matrix (Read Only)");

                            glm::mat4x4 localMatrix = Entity_BuildLocalTRS(editor->SelectedEntity);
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

                            glm::mat4x4 worldMatrix = Entity_Get(editor->SelectedEntity)->WorldTRS;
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

                    ImGui::NewLine();

                    // Data
                    {
                        if (ImGui::TreeNodeEx(Str_ToCStr(EntityType_ToString(selectedEntity->Type)), inspectorNodeFlags))
                        {
                            switch (selectedEntity->Type)
                            {
                                case EntityType_Player:
                                case EntityType_Agent:
                                {
                                    Entity* heldProp = Entity_Get(selectedEntity->HeldProp);
                                    ImGui::Text("Held Item: " STR_FMT " [%u]", STR_ARG(heldProp->Name), heldProp->Handle);
                                }
                                break;

                                case EntityType_Door:
                                {
                                    Editor_EnumComboBox("Door Type", DoorType_ToString, &selectedEntity->Data.Door.Type, DoorType_None + 1, DoorType_COUNT);
                                    
                                    ImGui::NewLine();

                                    ImGui::Text("Points Radius"); ImGui::SameLine();
                                    ImGui::DragFloat("##Points Radius", &selectedEntity->Data.Door.PointsRadius, 0.005f, 0.005f, 100.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);

                                    ImGui::Text("Point A Local Position"); ImGui::SameLine();
                                    ImGui::DragFloat3("##Point A Local Position", (f32*)&selectedEntity->Data.Door.OffMeshLinkA, 0.05f);

                                    ImGui::Text("Point B Local Position"); ImGui::SameLine();
                                    ImGui::DragFloat3("##Point B Local Position", (f32*)&selectedEntity->Data.Door.OffMeshLinkB, 0.05f);

                                    ImGui::NewLine();

                                    bool bidirectional = selectedEntity->Data.Door.ConnectionDirection == OffMeshConnectionDirection_Bidirectional;
                                    ImGui::Text("(From A To B)[-] | (Bidirectional)[+]"); ImGui::SameLine();
                                    if (ImGui::Checkbox("##(From A To B)[-] | (Bidirectional)[+]", &bidirectional))
                                    {
                                        selectedEntity->Data.Door.ConnectionDirection = bidirectional
                                            ? OffMeshConnectionDirection_Bidirectional
                                            : OffMeshConnectionDirection_Unidirectional;
                                    }

                                    Entity* roomA = Entity_Get(selectedEntity->Data.Door.RoomA);
                                    Entity* roomB = Entity_Get(selectedEntity->Data.Door.RoomB);
                                    ImGui::Text("Room A: " STR_FMT " [%u]", STR_ARG(roomA->Name), roomA->Handle);
                                    ImGui::Text("Room B: " STR_FMT " [%u]", STR_ARG(roomB->Name), roomB->Handle);

                                    ImGui::NewLine();

                                    ImGui::Text("Invert Door Opening Direction"); ImGui::SameLine();
                                    ImGui::Checkbox("##InvertDoorOpeningDirection", &selectedEntity->Data.Door.InvertDoorOpeningDirection);

                                    ImGui::NewLine();

                                    ImGui::BeginDisabled();
                                    ImGui::Text("Is Open"); ImGui::SameLine();
                                    ImGui::Checkbox("##IsDoorOpen", &selectedEntity->Data.Door.IsOpen);
                                    ImGui::EndDisabled();

                                    ImGui::Text("Is Locked"); ImGui::SameLine();
                                    ImGui::Checkbox("##IsDoorLocked", &selectedEntity->Data.Door.IsLocked);

                                    ImGui::Text("Lock Entity");
                                    Editor_EntityComboBox(&selectedEntity->Data.Door.LockHandle, EntityType_Geometry);
                                }
                                break;

                                case EntityType_Room:
                                {
                                    ImGui::Text("Doors: %u", selectedEntity->Data.Room.DoorsCount);
                                    for (i32 i = 0; i < selectedEntity->Data.Room.DoorsCount; i++)
                                    {
                                        Entity* door = Entity_Get(selectedEntity->Data.Room.Doors[i]);
                                        ImGui::Text(STR_FMT " [%u]", STR_ARG(door->Name), door->Handle);
                                    }

                                    if (ImGui::Button("Clear All Doors"))
                                    {
                                        selectedEntity->Data.Room.DoorsCount = 0;
                                        MemoryZero(selectedEntity->Data.Room.Doors, ROOM_MAX_DOORS_COUNT);
                                    }
                                }
                                break;

                                case EntityType_Interact:
                                {
                                    Editor_EnumComboBox("Interact Type", InteractType_ToString, &selectedEntity->Data.Interact.Type, InteractType_Invalid + 1, InteractType_COUNT);

                                    ImGui::NewLine();

                                    switch (selectedEntity->Data.Interact.Type)
                                    {
                                        case InteractType_Door:
                                        {
                                            ImGui::Text("Door");
                                            Editor_EntityComboBox(&selectedEntity->Data.Interact.ParamsStatic[0].Entity, EntityType_Door);
                                        }
                                        break;

                                        case InteractType_LightSwitch:
                                        {
                                            ImGui::Text("Lights");
                                            for (i32 i = 0; i < INTERACT_PARAM_COUNT; i++)
                                            {
                                                ImGui::PushID(&selectedEntity->Data.Interact.ParamsStatic[i]);
                                                
                                                Editor_EntityComboBox(&selectedEntity->Data.Interact.ParamsStatic[i].Entity, EntityType_Light);
                                                
                                                ImGui::PopID();
                                            }
                                        }
                                        break;
                                    }
                                }
                                break;

                                case EntityType_Prop:
                                {
                                    Editor_EnumComboBox("Prop Type", PropType_ToString, &selectedEntity->Data.Prop.Type, PropType_Invalid + 1, PropType_COUNT);
                                    
                                    ImGui::NewLine();

                                    switch (selectedEntity->Data.Prop.Type)
                                    {
                                        case PropType_Key:
                                        {
                                            ImGui::Text("Target Door");
                                            Editor_EntityComboBox(&selectedEntity->Data.Prop.Key.TargetDoor, EntityType_Door);
                                            ImGui::TextDisabled("'None' means Key unlocks any door.");
                                        }
                                        break;

                                        case PropType_CardboardBox:
                                        {
                                            ImGui::Text("Contained Prop");
                                            Editor_EntityComboBox(&selectedEntity->Data.Prop.CardboardBox.ContainedProp, EntityType_Prop);
                                        }
                                        break;
                                    }
                                }
                                break;

                                case EntityType_Light:
                                {
                                    if (Editor_EnumComboBox("Light Type", LightType_ToString, &selectedEntity->Data.Light.Type, LightType_Directional, LightType_COUNT))
                                    {
                                        if (selectedEntity->Data.Light.Type == LightType_Spot)
                                        {
                                            selectedEntity->Data.Light.InnerAngle = 0.5f;
                                            selectedEntity->Data.Light.OuterAngle = 0.5f;
                                        }
                                    }
                                     
                                    ImGui::NewLine();

                                    Editor_LightLayerField("Light Layers", &selectedEntity->Data.Light.Layers);

                                    ImGui::NewLine();

                                    ImGui::Text("Color");
                                    ImGui::ColorEdit3("##LightColor", (f32*)&selectedEntity->Data.Light.Color);

                                    ImGui::Text("Intensity");
                                    ImGui::DragFloat("##LightIntensity", (f32*)&selectedEntity->Data.Light.Color.a, 0.05f);

                                    switch (selectedEntity->Data.Light.Type)
                                    {
                                        case LightType_Point:
                                        {
                                            ImGui::Text("Radius");
                                            ImGui::DragFloat("##LightRadius", (f32*)&selectedEntity->Data.Light.Radius, 0.1f);
                                        }break;

                                        case LightType_Spot: 
                                        {
                                            ImGui::Text("Radius");
                                            ImGui::DragFloat("##LightRadius", (f32*)&selectedEntity->Data.Light.Radius, 0.1f);
                                            
                                            f32 inner = glm::degrees(glm::acos(selectedEntity->Data.Light.InnerAngle));
                                            ImGui::Text("Inner Angle");
                                            if (ImGui::DragFloat("##LightAngleInner", &inner, 1.0f, 0.01f, 90.0f, "%.1f"))
                                            {
                                                selectedEntity->Data.Light.InnerAngle = glm::cos(glm::radians(inner));
                                                if (selectedEntity->Data.Light.InnerAngle < selectedEntity->Data.Light.OuterAngle)
                                                {
                                                    selectedEntity->Data.Light.OuterAngle = selectedEntity->Data.Light.InnerAngle;
                                                }
                                            } 
                                             
                                            f32 outer = glm::degrees(glm::acos(selectedEntity->Data.Light.OuterAngle));
                                            ImGui::Text("Outer Angle");
                                            if (ImGui::DragFloat("##LightAngleOuter", &outer, 1.0f, 0.01f, 90.0f, "%.1f"))
                                            {
                                                selectedEntity->Data.Light.OuterAngle = glm::cos(glm::radians(outer));
                                                if (selectedEntity->Data.Light.InnerAngle < selectedEntity->Data.Light.OuterAngle)
                                                {
                                                    selectedEntity->Data.Light.InnerAngle = selectedEntity->Data.Light.OuterAngle;
                                                }
                                            }
                                        }
                                        break; 

                                        default:
                                            break;
                                    }
                                }
                                break;
                            }

                            ImGui::TreePop();
                        }

                        // Draw Door Points
                        if (selectedEntity->Type == EntityType_Door)
                        {
                            DrawDoorGizmos(selectedEntity);
                        }
                    }

                    ImGui::NewLine();

                    // Rendering
                    {
                        bool opened = ImGui::TreeNodeEx("Rendering", componentNodeFlags);

                        // NOTE(yarik): Continue on the same line with offset to the end
                        ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetTextLineHeight());

                        ImGui::PushStyleColor(ImGuiCol_FrameBg, editor->AccentColor);
                        bool rendererComponent = HAS_FLAGS(selectedEntity->Components, EntityComponentFlags_Renderer);
                        if (ImGui::Checkbox("##EntityRendererComponent", &rendererComponent))
                        {
                            FLAGS_TOGGLE(selectedEntity->Components, EntityComponentFlags_Renderer);
                        }
                        ImGui::PopStyleColor();

                        ImGui::BeginDisabled(!HAS_FLAGS(selectedEntity->Components, EntityComponentFlags_Renderer));
                        
                        if (opened)
                        {
                            // Model
                            {
                                ImGui::Text("Model");
                                Editor_AssetComboBox("##ModelComboBox", AssetType_Model, &selectedEntity->Graphics.Model);
                            }

                            ImGui::NewLine();

                            // Materials
                            {
                                ImGui::Text("Material Count");
                                ImGui::DragInt("##EntityMaterialCount", (i32*)&selectedEntity->Graphics.MaterialsCount, 1, 0, MAX_MESHES_PER_MODEL, "%d", ImGuiSliderFlags_AlwaysClamp);

                                for (i32 i = 0; i < selectedEntity->Graphics.MaterialsCount; i++)
                                {
                                    String titleString = Str_Format(gameMemory->FrameArena, "Material [%i]", i);
                                    String comboBoxString = Str_Format(gameMemory->FrameArena, "##%SComboBox", titleString);

                                    ImGui::PushID(&selectedEntity->Graphics.Materials[i]);

                                    ImGui::Text(STR_FMT, STR_ARG(titleString));
                                    ImGui::SameLine();
                                    if (ImGui::Button("Edit"))
                                    {
                                        editor->MaterialEditor.SelectedMaterial = selectedEntity->Graphics.Materials[i];

                                        editor->Windows[EditorWindowType_MaterialEditor].Open = true;
                                        ImGui::SetWindowCollapsed("Material Editor", false);
                                        ImGui::SetWindowFocus("Material Editor");
                                    }

                                    Editor_AssetComboBox(Str_ToCStr(comboBoxString), AssetType_Material, &selectedEntity->Graphics.Materials[i]);
                                    
                                    ImGui::PopID();
                                }
                            }

                            ImGui::NewLine();

                            Editor_LightLayerField("Light Layers", &selectedEntity->Graphics.LightLayers);

                            ImGui::NewLine();

                            if (selectedEntity->Graphics.Model != ASSET_NIL_HANDLE)
                            {
                                Model* model = &Assets_Get(selectedEntity->Graphics.Model, AssetType_Model)->Model;

                                // BB Min
                                {
                                    ImGui::Text("BB Min");
                                    float* ptr = (float*)&model->bbMin;
                                    ImGui::InputFloat3("##BB Min", ptr, "%.3f", ImGuiInputTextFlags_ReadOnly);
                                }

                                ImGui::NewLine();

                                // BB Max
                                {
                                    ImGui::Text("BB Max");
                                    float* ptr = (float*)&model->bbMax;
                                    ImGui::InputFloat3("##BB Max", ptr, "%.3f", ImGuiInputTextFlags_ReadOnly);
                                }
                            }

                            ImGui::TreePop();
                        }
                        
                        ImGui::EndDisabled();
                    }

                    ImGui::NewLine();

                    // Physics
                    {
                        bool opened = ImGui::TreeNodeEx("Physics", componentNodeFlags);

                        // NOTE(yarik): Continue on the same line with offset to the end
                        ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetTextLineHeight());


                        ImGui::PushStyleColor(ImGuiCol_FrameBg, editor->AccentColor);
                        bool physicsComponent = HAS_FLAGS(selectedEntity->Components, EntityComponentFlags_Rigidbody);
                        if (ImGui::Checkbox("##EntityRigidbodyComponent", &physicsComponent))
                        {
                            if (physicsComponent)
                            {
                                if (world->WorldMode == WorldMode_Play)
                                {
                                    selectedEntity->Rigidbody.Ptr = Physics_AddRigidbody(selectedEntity->Handle);
                                }

                                FLAGS_SET(selectedEntity->Components, EntityComponentFlags_Rigidbody);
                            }
                            else
                            {
                                FLAGS_CLEAR(selectedEntity->Components, EntityComponentFlags_Rigidbody);
                                
                                if (world->WorldMode == WorldMode_Play)
                                {
                                    Physics_RemoveRigidbody(selectedEntity->Rigidbody.Ptr);
                                    selectedEntity->Rigidbody.Ptr = nullptr;
                                }
                            }
                        }
                        ImGui::PopStyleColor();

                        ImGui::BeginDisabled(!HAS_FLAGS(selectedEntity->Components, EntityComponentFlags_Rigidbody));

                        if (opened)
                        {
                            // RigidBody Type
                            {
                                char* bodyTypes[3] = { "Static", "Kinematic", "Dynamic" };
                                ImGui::Text("Rigidbody Type");
                                if (ImGui::Combo("##RigidbodyType", (i32*)&selectedEntity->Rigidbody.BodyType, bodyTypes, 3))
                                {
                                    // NOTE(yarik): Handle runtime Rigidbody
                                    if (world->WorldMode == WorldMode_Play)
                                    {
                                        Physics_ChangeRigidBodyType(selectedEntity->Rigidbody.Ptr, &selectedEntity->Rigidbody.BodyType, selectedEntity->Rigidbody.BodyType);
                                    }
                                }
                            }

                            ImGui::NewLine();

                            // Collider Type
                            {
                                char* colliderTypes[3] = { "Invalid", "Box", "Sphere" };
                                ImGui::Text("Collider Type");
                                if (ImGui::Combo("##ColliderType", (i32*)&selectedEntity->Rigidbody.Collider.Type, colliderTypes, 3))
                                {
                                    // NOTE(yarik): Make sure that collider HalfSize/Radius >= 1.0f
                                    selectedEntity->Rigidbody.Collider.Box.HalfSize.x = Max(0.1f, selectedEntity->Rigidbody.Collider.Box.HalfSize.x);
                                    selectedEntity->Rigidbody.Collider.Box.HalfSize.y = Max(0.1f, selectedEntity->Rigidbody.Collider.Box.HalfSize.y);
                                    selectedEntity->Rigidbody.Collider.Box.HalfSize.z = Max(0.1f, selectedEntity->Rigidbody.Collider.Box.HalfSize.z);

                                    // NOTE(yarik): Handle runtime Rigidbody
                                    if (world->WorldMode == WorldMode_Play)
                                    {
                                        Physics_RemoveCollider(selectedEntity->Rigidbody.Ptr);
                                        Physics_AddCollider(selectedEntity->Rigidbody.Ptr, &selectedEntity->Rigidbody.Collider, selectedEntity->WorldLossyScale);
                                    }
                                }
                            }

                            // Collider Center
                            {
                                float* centerPtr = (float*)&selectedEntity->Rigidbody.Collider.Center;

                                ImGui::Text("Collider Center");
                                if (ImGui::DragFloat3("##Collider Center", centerPtr, 1.0f, 0.0f, 0.0f, "%.3f"))
                                {
                                    // NOTE(yarik): Handle runtime Rigidbody
                                    if (world->WorldMode == WorldMode_Play)
                                    {
                                        Physics_RemoveCollider(selectedEntity->Rigidbody.Ptr);
                                        Physics_AddCollider(selectedEntity->Rigidbody.Ptr, &selectedEntity->Rigidbody.Collider, selectedEntity->WorldLossyScale);
                                    }
                                }
                            }

                            ImGui::NewLine();

                            // Collider Data
                            {
                                switch (selectedEntity->Rigidbody.Collider.Type)
                                {
                                    case ColliderType_Invalid:
                                        break;

                                    case ColliderType_Box:
                                    {
                                        // Box Half Size
                                        {
                                            float* boxHalfSizePtr = (float*)&selectedEntity->Rigidbody.Collider.Box.HalfSize;

                                            ImGui::Text("Box Half Size");
                                            if (ImGui::DragFloat3("##ColliderType_Box Half Size", boxHalfSizePtr, 0.05f, 0.005f, 100.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp))
                                            {
                                                // NOTE(yarik): Handle runtime Rigidbody
                                                if (world->WorldMode == WorldMode_Play)
                                                {
                                                    Physics_RemoveCollider(selectedEntity->Rigidbody.Ptr);
                                                    Physics_AddCollider(selectedEntity->Rigidbody.Ptr, &selectedEntity->Rigidbody.Collider, selectedEntity->WorldLossyScale);
                                                }
                                            }
                                        }
                                    }
                                    break;

                                    case ColliderType_Sphere:
                                    {
                                        // Sphere Radius
                                        {
                                            float* sphereRadiusPtr = (float*)&selectedEntity->Rigidbody.Collider.Sphere.Radius;

                                            ImGui::Text("Sphere Radius");
                                            if (ImGui::DragFloat("##ColliderType_Sphere Radius", sphereRadiusPtr, 0.05f, 0.005f, 100.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp))
                                            {
                                                // NOTE(yarik): Handle runtime Rigidbody
                                                if (world->WorldMode == WorldMode_Play)
                                                {
                                                    Physics_RemoveCollider(selectedEntity->Rigidbody.Ptr);
                                                    Physics_AddCollider(selectedEntity->Rigidbody.Ptr, &selectedEntity->Rigidbody.Collider, selectedEntity->WorldLossyScale);
                                                }
                                            }
                                        }
                                    }
                                    break;

                                    default:
                                    {
                                        SDL_Log("Case for ColliderType %u isn't implemented", selectedEntity->Rigidbody.Collider.Type);
                                    }
                                    break;
                                }
                            }

                            ImGui::NewLine();

                            if (ImGui::Button("Set to Model Bounds"))
                            {
                                Asset* model = Assets_Get(selectedEntity->Graphics.Model, AssetType_Model);
                                glm::vec3 diagonal = model->Model.bbMax - model->Model.bbMin;
                                glm::vec3 halfSize = diagonal / 2.0f;

                                selectedEntity->Rigidbody.Collider.Box.HalfSize = halfSize;
                                selectedEntity->Rigidbody.Collider.Center = model->Model.bbMax - halfSize;

                                // NOTE(yarik): Handle runtime Rigidbody
                                if (world->WorldMode == WorldMode_Play)
                                {
                                    Physics_RemoveCollider(selectedEntity->Rigidbody.Ptr);
                                    Physics_AddCollider(selectedEntity->Rigidbody.Ptr, &selectedEntity->Rigidbody.Collider, selectedEntity->WorldLossyScale);
                                }
                            }

                            ImGui::NewLine();

                            // Runtime RigidBody
                            if (world->WorldMode == WorldMode_Play && !HAS_FLAGS(selectedEntity->Flags, EntityFlags_Prefab))
                            {
                                ImGui::SeparatorText("Runtime RigidBody (Read Only)");

                                ImGui::NewLine();

                                rp3d::RigidBody* rigidBody = (rp3d::RigidBody*)selectedEntity->Rigidbody.Ptr;
                                if (rigidBody)
                                {
                                    rp3d::Collider* collider = rigidBody->getCollider(0);
                                    rp3d::CollisionShape* shape = collider->getCollisionShape();
                                    rp3d::CollisionShapeType shapeType = shape->getType();
                                    rp3d::CollisionShapeName shapeName = shape->getName();

                                    // RigidBody Position
                                    {
                                        rp3d::Vector3 rigidBodyPosition = rigidBody->getTransform().getPosition();

                                        ImGui::Text("RigidBody Position");
                                        float* ptr = (float*)&rigidBodyPosition;
                                        ImGui::InputFloat3("##RigidBody Position", ptr, "%.3f", ImGuiInputTextFlags_ReadOnly);
                                    }

                                    ImGui::NewLine();

                                    // RigidBody Orientation
                                    {
                                        rp3d::Quaternion rigidBodyOrientation = rigidBody->getTransform().getOrientation();

                                        ImGui::Text("RigidBody Orientation");
                                        float* ptr = (float*)&rigidBodyOrientation;
                                        ImGui::InputFloat4("##RigidBody Orientation", ptr, "%.3f", ImGuiInputTextFlags_ReadOnly);
                                    }
                                }
                            }

                            ImGui::TreePop();
                        }

                        ImGui::EndDisabled();
                    }

                    ImGui::NewLine();

                    // AI
                    {
                        bool opened = ImGui::TreeNodeEx("AI", componentNodeFlags);

                        // NOTE(yarik): Continue on the same line with offset to the end
                        ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetTextLineHeight());

                        ImGui::PushStyleColor(ImGuiCol_FrameBg, editor->AccentColor);
                        bool aiComponent = HAS_FLAGS(selectedEntity->Components, EntityComponentFlags_AI);
                        if (ImGui::Checkbox("##EntityAIComponent", &aiComponent))
                        {
                            if (aiComponent)
                            {
                                FLAGS_SET(selectedEntity->Components, EntityComponentFlags_AI);
                            }
                            else
                            {
                                FLAGS_CLEAR(selectedEntity->Components, EntityComponentFlags_AI);
                            }
                        }
                        ImGui::PopStyleColor();

                        ImGui::BeginDisabled(!HAS_FLAGS(selectedEntity->Components, EntityComponentFlags_AI));

                        if (opened)
                        {
                            ImGui::Checkbox("Active", &selectedEntity->AI.IsActive);

                            ImGui::NewLine();

                            ImGui::Text("Current Goal:");
                            
                            if (ImGui::BeginChild("Entity AI Current Goal Box", ImVec2(0, 75), ImGuiChildFlags_Borders))
                            {
                                ImGui::TextWrapped(STR_FMT, STR_ARG(selectedEntity->AI.Goal));
                            }
                            ImGui::EndChild();

                            ImGui::Text("Is Goal Achieved: %s", selectedEntity->AI.IsGoalAchieved ? "Yes" : "No");

                            ImGui::TreePop();
                        }
                        
                        ImGui::EndDisabled();
                    }

                    ImGui::NewLine();
                    
                    // Common
                    if (ImGui::TreeNodeEx("Common", inspectorNodeFlags))
                    {
                        ImGui::Checkbox("Alive", &selectedEntity->Alive);

                        ImGui::TreePop();
                    }

                    ImGui::NewLine();

                    // Entity References
                    if (ImGui::TreeNodeEx("Entity References", inspectorNodeFlags))
                    {
                        ImGui::Text("Parent Id: %llu", selectedEntity->Parent);
                        ImGui::Text("First Child Id: %llu", selectedEntity->FirstChild);
                        ImGui::Text("Prev Sibling Id: %llu", selectedEntity->PrevSibling);
                        ImGui::Text("Next Sibling Id: %llu", selectedEntity->NextSibling);

                        ImGui::TreePop();
                    }

                    // NOTE(yarik): Need to pop after doing magic
                    ImGui::PopItemWidth();

                    ImGui::EndDisabled(); // NOTE(nashik): inspector readonly mode
                }
            }
            ImGui::End();
        }        
#pragma endregion

#pragma region Navigation
        if (editor->Windows[EditorWindowType_Navigation].Open)
        {
            if (ImGui::Begin("Navigation", &editor->Windows[EditorWindowType_Navigation].Open))
            {
                NavigationSettings* settings = (NavigationSettings*)gameMemory->NavigationSettings;
                {
                    ImGui::Text("Rasterization");
                    ImGui::SliderFloat("Cell Size", &settings->CellSize, 0.05f, 3.0f, "%.2f");
                    ImGui::SliderFloat("Cell Height", &settings->CellHeight, 0.05f, 3.0f, "%.2f");

                    i32 sizeX = 0;
                    i32 sizeZ = 0;
                    i32 bakedSizeX = 0;
                    i32 bakedSizeZ = 0;
                    if (world->NavMesh)
                    {
                        NavMesh* navMesh = (NavMesh*)world->NavMesh;
                        bakedSizeX = (i32)((navMesh->HeightField->bmax[0] - navMesh->HeightField->bmin[0]) / navMesh->HeightField->cs + 0.5f);
                        bakedSizeZ = (i32)((navMesh->HeightField->bmax[2] - navMesh->HeightField->bmin[2]) / navMesh->HeightField->cs + 0.5f);
                        sizeX = (i32)((navMesh->HeightField->bmax[0] - navMesh->HeightField->bmin[0]) / settings->CellSize + 0.5f);
                        sizeZ = (i32)((navMesh->HeightField->bmax[2] - navMesh->HeightField->bmin[2]) / settings->CellSize + 0.5f);
                    }
                    ImGui::Text("Grid Size: %d x %d", sizeX, sizeZ);
                    ImGui::Text("Baked Grid Size: %d x %d", bakedSizeX, bakedSizeZ);

                    ImGui::Text("Agent");
                    ImGui::SliderFloat("Height", &settings->AgentHeight, 0.05f, 5.0f, "%.2f");
                    ImGui::SliderFloat("Radius", &settings->AgentRadius, 0.05f, 5.0f, "%.2f");
                    ImGui::SliderFloat("Max Climb", &settings->AgentMaxClimb, 0.05f, 5.0f, "%.2f");
                    ImGui::SliderFloat("Max Slope", &settings->AgentMaxSlope, 0.0f, 90.0f, "%.0f");

                    ImGui::Text("Region");
                    ImGui::SliderFloat("Min Region Size", &settings->RegionMinSize, 0.0f, 150.0f, "%.0f");
                    ImGui::SliderFloat("Merged Region Size", &settings->RegionMergeSize, 0.0f, 150.0f, "%.0f");

                    ImGui::Text("Partitioning");
                    ImGui::RadioButton("Watershed", (int*)&settings->PartitionType, NavigationPartitionType_Watershed);
                    ImGui::RadioButton("Monotone", (int*)&settings->PartitionType, NavigationPartitionType_Monotone);
                    ImGui::RadioButton("Layers", (int*)&settings->PartitionType, NavigationPartitionType_Layers);

                    ImGui::Text("Filtering");
                    ImGui::Checkbox("Low Hanging Obstacles", &settings->FilterLowHangingObstacles);
                    ImGui::Checkbox("Ledge Spans", &settings->FilterLedgeSpans);
                    ImGui::Checkbox("Walkable Low Height Spans", &settings->FilterWalkableLowHeightSpans);

                    ImGui::Text("Polygonization");
                    ImGui::SliderFloat("Max Edge Length", &settings->EdgeMaxLen, 0.0f, 50.0f, "%.0f");
                    ImGui::SliderFloat("Max Edge Error", &settings->EdgeMaxError, 0.1f, 3.0f, "%.1f");
                    ImGui::SliderFloat("Vertices Per Polygon", &settings->VertsPerPoly, 3.0f, 6.0f, "%.0f");

                    ImGui::Text("Detail Mesh");
                    ImGui::SliderFloat("Sample Distance", &settings->DetailSampleDist, 0.0f, 16.0f, "%.0f");
                    ImGui::SliderFloat("Max Sample Error", &settings->DetailSampleMaxError, 0.0f, 16.0f, "%.0f");
                }

                ImGui::NewLine();

                if (ImGui::Button("Build Nav Mesh"))
                {
                    world->NavMesh = Navigation_BuildNavMesh(settings, world->Root);
                    world->PolyMeshDetailMesh = Navigation_UploadPolyMeshDetailToGpu(world->NavMesh);
                }

                ImGui::NewLine();

                if (world->NavMesh)
                {
                    NavMesh* navMesh = (NavMesh*)world->NavMesh;

                    ImGui::Text("Generated Nav Mesh");
                    {
                        ImGui::Checkbox("Draw PolyMeshDetail", &world->DrawPolyMeshDetail);
                        ImGui::Checkbox("Draw Off-Mesh Connections", &editor->DrawOffMeshConnections);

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

            }
            ImGui::End();
        }
#pragma endregion

        // Material Editor
        if (editor->Windows[EditorWindowType_MaterialEditor].Open)
        {
            if (ImGui::Begin("Material Editor", &editor->Windows[EditorWindowType_MaterialEditor].Open))
            {
                MaterialEditor* materialEditor = &editor->MaterialEditor;
                
                Asset* selectedMaterialAsset = Assets_Get(materialEditor->SelectedMaterial, AssetType_Material);
                Material* selectedMaterial = &selectedMaterialAsset->Material;

                // Header
                ImGuiChildFlags headerFlags = ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY;
                if (ImGui::BeginChild("Material Editor Header", ImVec2(ImGui::GetContentRegionAvail().x, 0), headerFlags))
                {
                    // Material Combo Box
                    {
                        AssetHandle beforeCombo = materialEditor->SelectedMaterial;

                        ImGui::Text("Material:"); ImGui::SameLine();
                        Editor_AssetComboBox("##MaterialEditorMaterial", AssetType_Material, &materialEditor->SelectedMaterial);

                        AssetHandle afterCombo = materialEditor->SelectedMaterial;

                        if (afterCombo != beforeCombo)
                        {
                            materialEditor->SelectedMaterialCopy = Assets_Get(afterCombo, AssetType_Material)->Material;
                        }
                    }

                    ImVec2 regionAvailable = ImGui::GetContentRegionAvail();

                    if (ImGui::Button("New", ImVec2(regionAvailable.x * 0.49f, 0)))
                    {
                        ImGui::OpenPopup("Material Creation Popup");
                    }

                    ImGui::SameLine();
                    
                    ImGui::BeginDisabled(materialEditor->SelectedMaterial == ASSET_NIL_HANDLE || !selectedMaterialAsset->IsMutable);
                    {
                        bool selectedMaterialDirty = memcmp(&materialEditor->SelectedMaterialCopy, selectedMaterial, sizeof(Material)) != 0;

                        if (selectedMaterialDirty) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 0.6f, 0.2f, 0.9f));
                        if (ImGui::Button("Save", ImVec2(regionAvailable.x * 0.49f, 0)))
                        {
                            String filePath = Path_DataRelativeToDataStyle(selectedMaterialAsset->FilePath, g_GameMemory.FrameArena);
                            SerializeToFile(filePath, selectedMaterialAsset, g_GameMemory.PermanentArena);
                            materialEditor->SelectedMaterialCopy = *selectedMaterial;
                        }
                        if (selectedMaterialDirty) ImGui::PopStyleColor();
                    }
                    ImGui::EndDisabled();

                    ImGui::BeginDisabled(materialEditor->SelectedMaterial == ASSET_NIL_HANDLE);
                    {
                        ImGui::PushStyleColor(ImGuiCol_Button, editor->AccentColor);

                        char* title = materialEditor->HighlightAllEntities
                            ? "DO NOT Highlight All Entities With Material"
                            : "Highlight All Entities With Material";
                        if (ImGui::Button(title, ImVec2(regionAvailable.x, 0)))
                        {
                            materialEditor->HighlightAllEntities = !materialEditor->HighlightAllEntities;
                        }
                        
                        ImGui::PopStyleColor();
                    }
                    ImGui::EndDisabled();

                    if (ImGui::BeginPopupModal("Material Creation Popup"))
                    {
                        // File Path Field
                        {
                            if (materialEditor->RefillFilePathBufferWithConfigDataPath)
                            {
                                Config* config = &g_GameMemory.Config;
                                PathStyle dataPathStyle = Path_GetStyle(config->DataPath);
                                String filePath = Path_Format(g_GameMemory.FrameArena, dataPathStyle,
                                    "%S/" ASSETS_DIR_NAME "/Material_%I64u.mat",
                                    config->DataPath, Random_U64());

                                memset(materialEditor->FilePathBuffer, 0, MATERIAL_EDITOR_FILE_PATH_MAX_COUNT);
                                memcpy(materialEditor->FilePathBuffer, filePath.Data, filePath.Size);
                                materialEditor->FilePathBuffer[filePath.Size] = 0;

                                materialEditor->RefillFilePathBufferWithConfigDataPath = Path_Exists(filePath);
                            }

                            ImGui::Text("File Path:"); ImGui::SameLine();
                            
                            bool pathExists = materialEditor->FilePathAlreadyExists;
                            if (pathExists) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                            if (ImGui::InputText("##FilePath", materialEditor->FilePathBuffer, MATERIAL_EDITOR_FILE_PATH_MAX_COUNT))
                            {
                                String filePath = Str_FromCStr(materialEditor->FilePathBuffer);
                                PathStyle filePathStyle = Path_GetStyle(filePath);
                                filePath = Path_ConvertSlashes(filePath, filePathStyle, g_GameMemory.FrameArena);

                                materialEditor->FilePathAlreadyExists = Path_Exists(filePath);
                            }
                            if (pathExists) ImGui::PopStyleColor();
                        }

                        ImGui::BeginDisabled(materialEditor->SelectedMaterial == ASSET_NIL_HANDLE);
                        {
                            ImGui::Text("Duplicate Selected Material"); ImGui::SameLine();
                            ImGui::Checkbox("##Duplicate Selected Material", &materialEditor->DuplicateSelectedMaterial);
                        }
                        ImGui::EndDisabled();

                        ImGui::BeginDisabled(materialEditor->FilePathAlreadyExists);
                        if (ImGui::Button("Confirm"))
                        {
                            String newFilePath = Str_FromCStr(materialEditor->FilePathBuffer);
                            Assert(newFilePath.Size > 0);
                            PathStyle newFilePathStyle = Path_GetStyle(newFilePath);
                            newFilePath = Path_ConvertSlashes(newFilePath, newFilePathStyle, g_GameMemory.FrameArena);

                            String relativeFilePath = Path_ConvertToDataRelative(newFilePath, g_GameMemory.PermanentArena);
                            AssetId id = AssetId_Random();
                            String name = Str_Copy(Path_GetFileName(relativeFilePath), gameMemory->PermanentArena);
                            Asset* newAsset = Assets_Add(AssetType_Material, id, name, relativeFilePath, true);

                            if (materialEditor->DuplicateSelectedMaterial)
                            {
                                newAsset->Material = selectedMaterialAsset->Material;
                            }
                            else
                            {
                                Material* newMaterial = &newAsset->Material;
                                newMaterial->ShaderType = ShaderType_Lit;
                                newMaterial->IsOpaque = true;
                            }

                            SerializeToFile(newFilePath, newAsset, gameMemory->PermanentArena);

                            materialEditor->SelectedMaterial = newAsset->Handle;
                            materialEditor->DuplicateSelectedMaterial = false;

                            // NOTE(yarik): Set to true for a next Material
                            materialEditor->RefillFilePathBufferWithConfigDataPath = true;

                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::EndDisabled();

                        ImGui::SameLine();

                        if (ImGui::Button("Cancel"))
                        {
                            // NOTE(yarik): Set to true for a next Material
                            materialEditor->RefillFilePathBufferWithConfigDataPath = true;

                            ImGui::CloseCurrentPopup();
                        }

                        ImGui::EndPopup();
                    }
                }
                ImGui::EndChild();

                ImGui::NewLine();

                // Selected Material Properties
                if (materialEditor->SelectedMaterial != ASSET_NIL_HANDLE)
                {
                    ImGui::BeginDisabled(!selectedMaterialAsset->IsMutable);

                    ImGui::Text("Albedo:"); ImGui::SameLine();
                    Editor_AssetComboBox("##MaterialEditorMaterialAlbedo", AssetType_Texture, &selectedMaterial->Albedo);

                    ImGui::Text("Normal Map:"); ImGui::SameLine();
                    Editor_AssetComboBox("##MaterialEditorMaterialNormalMap", AssetType_Texture, &selectedMaterial->NormalMap);

                    ImGui::Text("Detail Map:"); ImGui::SameLine();
                    Editor_AssetComboBox("##MaterialEditorMaterialDetailMap", AssetType_Texture, &selectedMaterial->DetailMap);

                    ImGui::NewLine();
                    
                    ImVec2 regionAvailable = ImGui::GetContentRegionAvail();
                    ImVec2 childSize = ImVec2(regionAvailable.x * 0.3333f, regionAvailable.x * 0.3333f + ImGui::GetFontSize());

                    ImVec2 textureViewSize = ImVec2(regionAvailable.x * 0.32f, regionAvailable.x * 0.32f);

                    ImGuiChildFlags childFlags = ImGuiChildFlags_None;

                    if (ImGui::BeginChild("MaterialAlbedoView", childSize, childFlags))
                    {
                        ImGui::Text("Albedo");

                        Texture* albedo = &Assets_Get(selectedMaterial->Albedo, AssetType_Texture)->Texture;
                        if (albedo->ImTextureRef._TexID != 0)
                        {
                            ImGui::Image(albedo->ImTextureRef, textureViewSize);
                        }
                    }
                    ImGui::EndChild();

                    ImGui::SameLine(0, 0);

                    if (ImGui::BeginChild("MaterialNormalMapView", childSize, childFlags))
                    {
                        ImGui::Text("Normal Map");

                        Texture* normalMap = &Assets_Get(selectedMaterial->NormalMap, AssetType_Texture)->Texture;
                        if (normalMap->ImTextureRef._TexID != 0)
                        {
                            ImGui::Image(normalMap->ImTextureRef, textureViewSize);
                        }
                    }
                    ImGui::EndChild();

                    ImGui::SameLine(0, 0);

                    if (ImGui::BeginChild("MaterialDetailMapView", childSize, childFlags))
                    {
                        ImGui::Text("Detail Map");

                        Texture* detailMap = &Assets_Get(selectedMaterial->DetailMap, AssetType_Texture)->Texture;
                        if (detailMap->ImTextureRef._TexID != 0)
                        {
                            ImGui::Image(detailMap->ImTextureRef, textureViewSize);
                        }
                    }
                    ImGui::EndChild();

                    ImGui::NewLine();

                    ImGui::Text("Color");
                    ImGui::ColorEdit4("##ColorEdit", (f32*)&selectedMaterial->Colour, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoSidePreview);

                    ImGui::NewLine();

                    ImGui::Text("Shader Type:"); ImGui::SameLine();
                    if (ImGui::BeginCombo("##MaterialShaderTypeCombo", Str_ToCStr(ShaderType_ToString(selectedMaterial->ShaderType))))
                    {
                        for (ShaderType shaderType = 0; shaderType < ShaderType_COUNT; shaderType++)
                        {
                            bool isSelected = selectedMaterial->ShaderType == shaderType;

                            ImGui::PushID(shaderType);

                            if (ImGui::Selectable(Str_ToCStr(ShaderType_ToString(shaderType)), isSelected))
                            {
                                selectedMaterial->ShaderType = shaderType;
                            }

                            if (isSelected)
                            {
                                ImGui::SetItemDefaultFocus();
                            }
                            
                            ImGui::PopID();
                        }

                        ImGui::EndCombo();
                    }

                    ImGui::NewLine();

                    ImGui::Text("Is Opaque"); ImGui::SameLine();
                    ImGui::Checkbox("##MaterialIsOpaqueCheckbox", &selectedMaterial->IsOpaque);

                    ImGui::EndDisabled();
                    
                    if (materialEditor->HighlightAllEntities)
                    {
                        EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
                        while (Entity_IteratorNext(&iterator))
                        {
                            Entity* entity = Entity_Get(iterator.Current);
                            if (entity->Handle == ENTITY_NIL_HANDLE
                                || !entity->Enabled
                                || !HAS_FLAGS(entity->Components, EntityComponentFlags_Renderer)
                                || entity->Graphics.Model == ASSET_NIL_HANDLE)
                            {
                                continue;
                            }

                            bool highlight = false;
                            for (i32 i = 0; i < entity->Graphics.MaterialsCount; i++)
                            {
                                if (entity->Graphics.Materials[i] == materialEditor->SelectedMaterial)
                                {
                                    highlight = true;
                                }
                            }

                            if (highlight)
                            {
                                Renderer_EnqueueOutline(entity->Handle);
                            }
                        }
                    }
                }
            }
            ImGui::End();
        }

        // Asset Viewer
        if (editor->Windows[EditorWindowType_AssetViewer].Open)
        {
            if (ImGui::Begin("Asset Viewer", &editor->Windows[EditorWindowType_AssetViewer].Open))
            {
                AssetViewer* assetViewer = &editor->AssetViewer;

                ImGuiTreeNodeFlags nodeFlags =
                    ImGuiTreeNodeFlags_None
                    | ImGuiTreeNodeFlags_Framed
                    | ImGuiTreeNodeFlags_SpanAvailWidth
                    | ImGuiTreeNodeFlags_DrawLinesFull;
                if (ImGui::TreeNodeEx("Assets", nodeFlags))
                {
                    Asset* selectedAsset = Assets_Get(assetViewer->SelectedAsset, AssetType_None);

                    // NOTE(yarik): Color HEXes should be in Little-Endian form
                    ImU32 selectedCellColor = 0xFF2A9CC9; //ImGui::ColorConvertFloat4ToU32(editor->AccentColor);
                    ImU32 validCellColor = 0xFF505050;
                    ImU32 uninitializedCellColor = 0xFF252525;

                    ImU32 filterButtonColors[AssetType_COUNT];
                    filterButtonColors[AssetType_None]      = ImGui::ColorConvertFloat4ToU32(ImGui::GetStyle().Colors[ImGuiCol_Button]); //0xFF252525;
                    filterButtonColors[AssetType_Shader]    = 0xA02488BF;
                    filterButtonColors[AssetType_Texture]   = 0xA03FBD70;
                    filterButtonColors[AssetType_Material]  = 0xA04D2ABE;
                    filterButtonColors[AssetType_Mesh]      = 0xA094BD37;
                    filterButtonColors[AssetType_Model]     = 0xA0B52F6F;
                    filterButtonColors[AssetType_Prefab]    = 0xB5A06F2F;

                    // Filter Buttons
                    {
                        ImGui::PushStyleColor(ImGuiCol_Button, filterButtonColors[AssetType_None]);
                        if (ImGui::Button("Clear"))
                        {
                            assetViewer->SelectedAssetTypesFlags = 0;
                        }

                        ImGui::SameLine();

                        ImGui::PushStyleColor(ImGuiCol_Button, filterButtonColors[AssetType_Shader]);
                        if (ImGui::Button("Shader"))
                        {
                            FLAGS_TOGGLE(assetViewer->SelectedAssetTypesFlags, BIT(AssetType_Shader));
                        }

                        ImGui::SameLine();

                        ImGui::PushStyleColor(ImGuiCol_Button, filterButtonColors[AssetType_Texture]);
                        if (ImGui::Button("Texture"))
                        {
                            FLAGS_TOGGLE(assetViewer->SelectedAssetTypesFlags, BIT(AssetType_Texture));
                        }

                        ImGui::SameLine();

                        ImGui::PushStyleColor(ImGuiCol_Button, filterButtonColors[AssetType_Material]);
                        if (ImGui::Button("Material"))
                        {
                            FLAGS_TOGGLE(assetViewer->SelectedAssetTypesFlags, BIT(AssetType_Material));
                        }

                        ImGui::SameLine();

                        ImGui::PushStyleColor(ImGuiCol_Button, filterButtonColors[AssetType_Mesh]);
                        if (ImGui::Button("Mesh"))
                        {
                            FLAGS_TOGGLE(assetViewer->SelectedAssetTypesFlags, BIT(AssetType_Mesh));
                        }

                        ImGui::SameLine();

                        ImGui::PushStyleColor(ImGuiCol_Button, filterButtonColors[AssetType_Model]);
                        if (ImGui::Button("Model"))
                        {
                            FLAGS_TOGGLE(assetViewer->SelectedAssetTypesFlags, BIT(AssetType_Model));
                        }

                        ImGui::SameLine();

                        ImGui::PushStyleColor(ImGuiCol_Button, filterButtonColors[AssetType_Prefab]);
                        if (ImGui::Button("Prefab"))
                        {
                            FLAGS_TOGGLE(assetViewer->SelectedAssetTypesFlags, BIT(AssetType_Prefab));
                        }

                        ImGui::PopStyleColor(AssetType_COUNT);
                        
                        ImGui::SameLine();

                        if (ImGui::Button("All"))
                        {
                            FLAGS_SET(assetViewer->SelectedAssetTypesFlags, 
                                BIT(AssetType_Shader)
                                | BIT(AssetType_Texture)
                                | BIT(AssetType_Material)
                                | BIT(AssetType_Mesh)
                                | BIT(AssetType_Model)
                                | BIT(AssetType_Prefab)
                            );
                        }
                    }

                    ImGui::NewLine();

                    ImGuiSelectableFlags selectableFlags =
                        ImGuiSelectableFlags_None
                        | ImGuiSelectableFlags_SelectOnClick
                        | ImGuiSelectableFlags_SelectOnNav;

                    const i32 columns = 16;

                    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

                    if (ImGui::BeginTable("AssetViewTable", columns, ImGuiTableFlags_BordersInner))
                    {
                        i32 rowsMax = MAX_ASSETS / columns;
                        for (i32 row = 0; row < rowsMax; row++)
                        {
                            ImGui::TableNextRow();

                            i32 baseOffset = row * columns;

                            if (baseOffset > assets->AssetsCount)
                            {
                                break;
                            }

                            for (i32 column = 0; column < columns; column++)
                            {
                                i32 index = baseOffset + column;
                                Asset* asset = &assets->Data[index];

                                bool assetValid = asset->Type != AssetType_None;

                                Assert(asset->Handle == index || !assetValid);

                                ImGui::BeginDisabled(assetValid
                                    && assetViewer->SelectedAssetTypesFlags != 0
                                    && !HAS_FLAGS(assetViewer->SelectedAssetTypesFlags, BIT(asset->Type)));

                                ImGui::TableSetColumnIndex(column);

                                bool selected = index == assetViewer->SelectedAsset && index != ASSET_NIL_HANDLE;

                                // Setting cell color
                                {
                                    ImU32 cellBackgroundColor;
                                    if (selected)
                                    {
                                        cellBackgroundColor = selectedCellColor;
                                    }
                                    else
                                    {
                                        // TODO(yarik): Sanity check this shit
                                        if (!HAS_FLAGS(assetViewer->SelectedAssetTypesFlags, BIT(AssetType_None))
                                            && HAS_FLAGS(assetViewer->SelectedAssetTypesFlags, BIT(asset->Type)))
                                        {
                                            cellBackgroundColor = filterButtonColors[asset->Type];
                                        }
                                        else if (assetValid)
                                        {
                                            cellBackgroundColor = validCellColor;
                                        }
                                        else
                                        {
                                            cellBackgroundColor = uninitializedCellColor;
                                        }
                                    }

                                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, cellBackgroundColor);
                                }


                                String cellName = Str_FromU64(index, gameMemory->FrameArena);

                                ImGui::PushID(index);

                                if (ImGui::Selectable(Str_ToCStr(cellName), &selected, selectableFlags))
                                {
                                    assetViewer->SelectedAsset = assetValid
                                        ? asset->Handle
                                        : index;
                                }

                                ImGui::PopID();

                                ImGui::EndDisabled();
                            }
                        }

                        ImGui::EndTable();
                    }

                    ImGui::PopStyleColor();

                    ImGui::TreePop();
                }

                ImGui::NewLine();

                // Selected Asset Properties
                if (assetViewer->SelectedAsset != ASSET_NIL_HANDLE)
                {
                    Asset* asset = Assets_Get(assetViewer->SelectedAsset, AssetType_None);

                    ImGui::Text("Asset Type: " STR_FMT, STR_ARG(AssetType_ToString(asset->Type)));
                    ImGui::Text("Asset Handle: %u", asset->Handle);
                    ImGui::Text("Asset Id: %llu", asset->Id);

                    ImGui::Text("Asset Name: " STR_FMT, STR_ARG(asset->Name));

                    ImGui::Text("Asset File Path: " STR_FMT, STR_ARG(asset->FilePath));

                    ImGui::Text("Is Mutable: %s", asset->IsMutable ? "Yes" : "No");
                    ImGui::Text("Is Engine Asset: %s", asset->IsEngineAsset ? "Yes" : "No");

                    ImGui::SeparatorText(Str_ToCStr(AssetType_ToString(asset->Type)));

                    switch (asset->Type)
                    {
                        case AssetType_Prefab:
                        {
                            ImGui::Text("Root Handle: %u (Index: %u)", asset->Prefab.RootHandle, asset->Prefab.RootHandle & ~PREFAB_MASK);
                        }break;

                        default:
                            break;
                    }
                }
            }
            ImGui::End();
        }

        // Performance Monitor
        if (editor->Windows[EditorWindowType_PerformanceMonitor].Open)
        {
            if (ImGui::Begin("Performance Monitor", &editor->Windows[EditorWindowType_PerformanceMonitor].Open))
            {
                PerformanceMonitor* performanceMonitor = &editor->PerformanceMonitor;

                if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) || ImGui::IsKeyDown(ImGuiKey_RightCtrl))
                {
                    performanceMonitor->CollectData = false;
                }

                if (ImGui::CollapsingHeader("Frame Time", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    f32 max = performanceMonitor->DeltaTime.Samples[0];
                    f32 runningAverage = 0;
                    for (u32 i = 0; i < performanceMonitor->DeltaTime.SampleCount; i++)
                    {
                        u32 idx = (i + performanceMonitor->DeltaTime.LastSampleIndex) % performanceMonitor->DeltaTime.SampleCount;
                        f32 sample = performanceMonitor->DeltaTime.Samples[idx];
                        max = Max(max, sample);
                        runningAverage += sample;
                    }
                    runningAverage /= performanceMonitor->DeltaTime.SampleCount;

                    ImGui::Text("Delta Time");
                    ImGui::PlotHistogram(
                        "##Delta Time Plot",
                        [](void* data, i32 idx) -> f32 {
                            Editor* editor = (Editor*)g_GameMemory.Editor;
                            idx = (idx + editor->PerformanceMonitor.DeltaTime.LastSampleIndex) % editor->PerformanceMonitor.DeltaTime.SampleCount;
                            return ((f32*)data)[idx];
                        },
                        performanceMonitor->DeltaTime.Samples,
                        performanceMonitor->DeltaTime.SampleCount,
                        0,
                        0,
                        0, Max(max, runningAverage * 1.2f),
                        ImVec2(400, 200));

                    ImGui::Text("Average: %.3f ms | %.1f FPS", runningAverage,                              1000.0f / runningAverage);
                    ImGui::Text("Current: %.3f ms | %.1f FPS", g_GameMemory.UnscaledDeltaTimeS * 1000.0f,   1.0f / g_GameMemory.UnscaledDeltaTimeS);
                    ImGui::Text("Worst:   %.3f ms | %.1f FPS", max,                                         1000.0f / max);
                }

                ImGui::NewLine();

                if (ImGui::CollapsingHeader("Memory", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    f32 max = performanceMonitor->FrameArena.Samples[0];
                    f32 runningAverage = 0;
                    for (u32 i = 0; i < performanceMonitor->FrameArena.SampleCount; i++)
                    {
                        u32 idx = (i + performanceMonitor->FrameArena.LastSampleIndex) % performanceMonitor->FrameArena.SampleCount;
                        f32 sample = performanceMonitor->FrameArena.Samples[idx];
                        max = Max(max, sample);
                        runningAverage += sample;
                    }
                    runningAverage /= performanceMonitor->FrameArena.SampleCount;

                    ImGui::Text("Frame Arena");
                    ImGui::PlotLines(
                        "##Frame Arena Plot",
                        [](void* data, i32 idx) -> f32 {
                            Editor* editor = (Editor*)g_GameMemory.Editor;
                            idx = (idx + editor->PerformanceMonitor.FrameArena.LastSampleIndex) % editor->PerformanceMonitor.FrameArena.SampleCount;
                            return ((f32*)data)[idx];
                        },
                        performanceMonitor->FrameArena.Samples,
                        performanceMonitor->FrameArena.SampleCount,
                        0,
                        0,
                        0, Min(Max(max, runningAverage * 1.5f), g_GameMemory.FrameArena->Size),
                        ImVec2(400, 200));

                    ImGui::Text("Average: " STR_FMT, STR_ARG(Str_FormatMemorySize(runningAverage)));
                    ImGui::Text("Current: " STR_FMT, STR_ARG(Str_FormatMemorySize(g_GameMemory.FrameArena->Allocated)));
                    ImGui::Text("Max:     " STR_FMT, STR_ARG(Str_FormatMemorySize(max)));
                }
            }
            ImGui::End();
        }

        // Find & Replace
        if (editor->Windows[EditorWindowType_FindAndReplace].Open)
        {
            if (ImGui::Begin("Find & Replace", &editor->Windows[EditorWindowType_FindAndReplace].Open))
            {
                FindAndReplace* findAndReplace = &editor->FindAndReplace;

                String modeNames[2] =
                {
                    STR("Materials"),
                    STR("Prefabs"),
                };

                AssetType assetTypes[2] =
                {
                    AssetType_Material,
                    AssetType_Prefab,
                };

                ImGui::Text("Mode");
                if (ImGui::BeginCombo("##Find&ReplaceModeCombo", (char*)modeNames[findAndReplace->SelectedMode].Data))
                {
                    for (FindAndReplaceMode mode = 0; mode < FindAndReplaceMode_COUNT; mode++)
                    {
                        bool isSelected = mode == findAndReplace->SelectedMode;

                        ImGui::PushID(mode);

                        if (ImGui::Selectable((char*)modeNames[mode].Data, isSelected))
                        {
                            findAndReplace->SelectedMode = mode;
                            findAndReplace->ToFindHandle = ASSET_NIL_HANDLE;
                            findAndReplace->ToReplaceHandle = ASSET_NIL_HANDLE;
                        }

                        ImGui::PopID();

                        if (isSelected)
                        {
                            ImGui::SetItemDefaultFocus();
                        }
                    }

                    ImGui::EndCombo();
                }

                ImGui::NewLine();

                // NOTE(yarik): Currently, Prefabs mode isn't implemented
                ImGui::BeginDisabled(findAndReplace->SelectedMode == FindAndReplaceMode_Prefab);
                {
                    ImGui::Text("To Find");
                    Editor_AssetComboBox("##ToFind", assetTypes[findAndReplace->SelectedMode], &findAndReplace->ToFindHandle);

                    ImGui::NewLine();

                    ImGui::Text("To Replace");
                    Editor_AssetComboBox("##ToReplace", assetTypes[findAndReplace->SelectedMode], &findAndReplace->ToReplaceHandle);

                    ImGui::NewLine();

                    ImGui::BeginDisabled(
                        findAndReplace->ToFindHandle == ASSET_NIL_HANDLE
                        || findAndReplace->ToReplaceHandle == ASSET_NIL_HANDLE
                        || findAndReplace->ToFindHandle == findAndReplace->ToReplaceHandle);
                    {
                        if (ImGui::Button("Replace"))
                        {
                            Asset* toFindAsset = Assets_Get(findAndReplace->ToFindHandle, assetTypes[findAndReplace->SelectedMode]);
                            Asset* toReplaceAsset = Assets_Get(findAndReplace->ToReplaceHandle, assetTypes[findAndReplace->SelectedMode]);

                            // Set Up Counter for Replaced Assets
                            u32 replacedCount = 0;

                            // Get Timestamp on Button Click
                            SDL_DateTime timestamp;
                            {
                                SDL_Time timeSinceEpoch;
                                SDL_GetCurrentTime(&timeSinceEpoch);
                                SDL_TimeToDateTime(timeSinceEpoch, &timestamp, true);
                            }

                            // Replace
                            switch (findAndReplace->SelectedMode)
                            {
                                case FindAndReplaceMode_Material:
                                {
                                    EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
                                    while (Entity_IteratorNext(&iterator))
                                    {
                                        Entity* entity = Entity_Get(iterator.Current);

                                        for (i32 i = 0; i < entity->Graphics.MaterialsCount; i++)
                                        {
                                            if (entity->Graphics.Materials[i] == toFindAsset->Handle)
                                            {
                                                entity->Graphics.Materials[i] = toReplaceAsset->Handle;
                                                replacedCount++;
                                                break;
                                            }
                                        }
                                    }
                                }
                                break;

                                // TODO(yarik): Implement
                                case FindAndReplaceMode_Prefab:
                                {
                                    EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
                                    while (Entity_IteratorNext(&iterator))
                                    {
                                        Entity* entity = Entity_Get(iterator.Current);

                                        if (HAS_FLAGS(entity->Flags, EntityFlags_PrefabInstance)
                                            && entity->PrefabId == toFindAsset->Id)
                                        {
                                            // TODO(yarik): Dispose and Instantiate prefab;
                                            // entity->PrefabId = toReplaceAsset->Id;
                                            replacedCount++;
                                        }
                                    }
                                }
                                break;
                            }

                            // Create Log Entry
                            {
                                FindAndReplaceLogEntry* logEntry = &findAndReplace->Log[findAndReplace->LogCount++ % FIND_AND_REPLACE_LOG_MAX_COUNT];

                                logEntry->ReplacedCount = replacedCount;

                                logEntry->ModeName = modeNames[findAndReplace->SelectedMode];

                                logEntry->WorldName = world->Info.Name;

                                logEntry->ToFindHandle = findAndReplace->ToFindHandle;
                                logEntry->ToReplaceHandle = findAndReplace->ToReplaceHandle;

                                logEntry->ToFindName = toFindAsset->Name;
                                logEntry->ToReplaceName = toReplaceAsset->Name;

                                logEntry->Timestamp = timestamp;
                            }
                        }
                    }
                    ImGui::EndDisabled();
                }
                ImGui::EndDisabled();

                ImGui::NewLine();

                // Log
                ImVec2 regionAvail = ImGui::GetContentRegionAvail();
                ImVec2 childSize = ImVec2(regionAvail.x, Max(0, regionAvail.y - 5.0f));
                if (ImGui::BeginChild("FindAndReplaceLog", childSize, ImGuiChildFlags_Borders))
                {
                    i32 entryCount = Min(findAndReplace->LogCount, FIND_AND_REPLACE_LOG_MAX_COUNT);
                    for (i32 i = 0; i < entryCount; i++)
                    {
                        FindAndReplaceLogEntry* logEntry = &findAndReplace->Log[i];

                        ImGui::PushID(i);

                        ImGuiTreeNodeFlags flags =
                            ImGuiTreeNodeFlags_None
                            | ImGuiTreeNodeFlags_DrawLinesFull;
                        if (ImGui::TreeNodeEx(
                            "FindAndReplaceLogEntry", flags,
                            "[%02i:%02i:%02i] " STR_FMT ": Replaced %u " STR_FMT,
                            logEntry->Timestamp.hour, logEntry->Timestamp.minute, logEntry->Timestamp.second,
                            STR_ARG(logEntry->WorldName), logEntry->ReplacedCount, STR_ARG(logEntry->ModeName)))
                        {
                            ImGui::Spacing(); ImGui::SameLine();
                            ImGui::Text("World: " STR_FMT, STR_ARG(logEntry->WorldName));

                            ImGui::Spacing(); ImGui::SameLine();
                            ImGui::Text("To Find: " STR_FMT " [%u]",
                                STR_ARG(logEntry->ToFindName), logEntry->ToFindHandle);

                            ImGui::Spacing(); ImGui::SameLine();
                            ImGui::Text("To Replace: " STR_FMT " [%u]",
                                STR_ARG(logEntry->ToReplaceName), logEntry->ToReplaceHandle);

                            // NOTE(yarik): Add some spacing for better looking TreeNode Line
                            ImGui::Dummy(ImVec2(0, 5));

                            ImGui::TreePop();
                        }

                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
            }
            ImGui::End();
        }

#pragma region AI Debugger
        if (editor->Windows[EditorWindowType_AIDebugger].Open)
        {
            AIDebugger* aiDebugger = &editor->AIDebugger;
            if (ImGui::Begin("AI Debugger", &editor->Windows[EditorWindowType_AIDebugger].Open))
            {
#pragma region Header
                {
                    ImVec2 cursor = ImGui::GetCursorPos();
                    ImVec2 available = ImGui::GetContentRegionAvail();
                    ImVec2 columnSize = ImVec2(available.x * 0.5f, 60.0f);

                    // Entity Selection
                    if (ImGui::BeginChild("Agent Selection Window", columnSize, ImGuiChildFlags_Borders))
                    {
                        Editor_EntityComboBox(&aiDebugger->AgentHandle, EntityType_Nil, EntityComponentFlags_AI);
                        Entity* agent = Entity_Get(aiDebugger->AgentHandle);

                        if (agent->Handle != ENTITY_NIL_HANDLE)
                        {
                            ImGui::BeginDisabled();
                            if (ImGui::Button("Replan"))
                            {
                                LLMPlanner_StartDevisingPlanFor(agent->Handle);
                            }
                            ImGui::EndDisabled();

                            AI* ai = (AI*)gameMemory->AI;
                            ImGui::Text("Goal Assessment Threshold"); ImGui::SameLine();
                            ImGui::DragFloat("##GoalAssessmentThresholdSlider", &ai->GoalAssessmentThreshold, 0.01f, 0.0f, 1.0f, "%.2f");
                        }
                    }
                    ImGui::EndChild();

                    ImGui::SetCursorPos(ImVec2(cursor.x + columnSize.x, cursor.y));

                    // Settings Selection
                    if (ImGui::BeginChild("Settings Window", columnSize, ImGuiChildFlags_Borders))
                    {
                        ImVec2 regionAvail = ImGui::GetContentRegionAvail();

                        if (ImGui::BeginChild("Settings Window Left Section", ImVec2(regionAvail.x * 0.49f, 0)))
                        {
                            if (ImGui::Checkbox("Highlight Room", &aiDebugger->HighlightRoom))
                            {
                                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                            }
                            if (ImGui::Checkbox("Highlight Entity", &aiDebugger->HighlightEntity))
                            {
                                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                            }
                        }
                        ImGui::EndChild();

                        ImGui::SameLine();

                        if (ImGui::BeginChild("Settings Window Right Section", ImVec2(regionAvail.x * 0.49f, 0)))
                        {
                            ImGui::Checkbox("Save Conversations To Disk", &aiDebugger->SaveConversationsToDisk);
                            ImGui::Checkbox("Beautify JSON (Prompts)", &aiDebugger->BeautifyJSON);
                        }
                        ImGui::EndChild();
                    }
                    ImGui::EndChild();

                    ImGui::SetCursorPos(ImVec2(cursor.x, cursor.y + columnSize.y));
                }
#pragma endregion

                Entity* agent = Entity_Get(aiDebugger->AgentHandle);
                WorldModel* worldModel = &agent->AI.WorldModel;

                if (ImGui::BeginTabBar("##Tabs"))
                {
                    if (ImGui::BeginTabItem("World Model"))
                    {
                        if (agent->Handle != ENTITY_NIL_HANDLE)
                        {
                            ImVec2 cursor = ImGui::GetCursorPos();
                            ImVec2 available = ImGui::GetContentRegionAvail();
                            ImVec2 columnSize = ImVec2(Min(available.x * 0.5f, 180), available.y);

#pragma region Room Column
                            if (ImGui::BeginChild("Room List Window", columnSize, ImGuiChildFlags_Borders))
                            {
                                const ImVec2 cardSize = ImVec2(columnSize.x, 50.0f);

                                if (agent->Components & EntityComponentFlags_AI)
                                {
                                    ModelNode* roomNode = worldModel->RoomList;
                                    while (roomNode != nullptr)
                                    {
                                        Entity* room = Entity_Get(roomNode->Room.Handle);
                                        ImGui::PushID(roomNode->Room.Handle);

                                        const ImVec2 cardStartPos = ImGui::GetCursorScreenPos();

                                        bool clicked = ImGui::Selectable("##CardBg", roomNode->Room.Handle == aiDebugger->SelectedRoomHandle, ImGuiSelectableFlags_AllowOverlap, cardSize);
                                        if (ImGui::IsItemHovered())
                                        {
                                            DrawRoomGizmos(room->Handle, glm::mix(glm::vec3(green), glm::vec3(0.5f), 0.75f));
                                        }

                                        ImGui::SetCursorScreenPos(ImVec2(cardStartPos.x + ImGui::GetStyle().WindowPadding.x, cardStartPos.y + ImGui::GetStyle().WindowPadding.y));
                                        ImGui::BeginGroup();

                                        ImGui::Text("Name: " STR_FMT, STR_ARG(room->Name));
                                        ImGui::Text("Entities: %llu", roomNode->Room.Entities.Count);

                                        if (roomNode == worldModel->CurrentRoom)
                                        {
                                            ImGui::Text("Current");
                                        }

                                        ImGui::EndGroup();
                                        ImGui::SetCursorScreenPos(ImVec2(cardStartPos.x, cardStartPos.y + cardSize.y));

                                        if (clicked)
                                        {
                                            aiDebugger->SelectedRoomHandle = room->Handle;
                                        }

                                        ImGui::PopID();
                                        roomNode = roomNode->Room.Next;
                                    }
                                }
                            }
                            ImGui::EndChild();
#pragma endregion
                            ImGui::SetCursorPos(ImVec2(cursor.x + columnSize.x, cursor.y));

                            // find selected room in the room list
                            ModelNode* selectedRoomNode = worldModel->RoomList;
                            Entity* selectedRoom = nullptr;
                            while (selectedRoomNode != nullptr)
                            {
                                if (selectedRoomNode->Room.Handle == aiDebugger->SelectedRoomHandle)
                                {
                                    selectedRoom = Entity_Get(selectedRoomNode->Room.Handle);
                                    break;
                                }

                                selectedRoomNode = selectedRoomNode->Room.Next;
                            }

                            if (selectedRoom != nullptr && aiDebugger->HighlightRoom)
                            {
                                DrawRoomGizmos(selectedRoom->Handle, green);
                            }

#pragma region Entity Column
                            if (ImGui::BeginChild("Room Inspector Window", columnSize, ImGuiChildFlags_Borders))
                            {
                                if ((agent->Components & EntityComponentFlags_AI) && selectedRoomNode != nullptr && selectedRoomNode->Room.Entities.Count > 0)
                                {
                                    ModelNode* entityNode = selectedRoomNode->Room.Entities.First;
                                    if (ImGui::CollapsingHeader("Props", ImGuiTreeNodeFlags_DefaultOpen))
                                    {
                                        while (entityNode != nullptr)
                                        {
                                            Entity* entity = Entity_Get(entityNode->Entity.Handle);
                                            if (entity->Type == EntityType_Prop)
                                            {
                                                ImGui::PushID(entity->Handle);

                                                String label = Str_Format(g_GameMemory.FrameArena, "%S (0x%x)", entity->Name, entity->Handle);
                                                if (ImGui::Selectable(Str_ToCStr(label), entity->Handle == aiDebugger->SelectedEntityHandle))
                                                {
                                                    aiDebugger->SelectedEntityHandle = entity->Handle;
                                                }
                                                if (ImGui::IsItemHovered())
                                                {
                                                    Highlight_Arrow(entity->Handle);
                                                }

                                                ImGui::PopID();
                                            }

                                            entityNode = entityNode->Entity.Next;
                                        }
                                    }

                                    entityNode = selectedRoomNode->Room.Entities.First;
                                    if (ImGui::CollapsingHeader("Agents", ImGuiTreeNodeFlags_DefaultOpen))
                                    {
                                        while (entityNode != nullptr)
                                        {
                                            Entity* entity = Entity_Get(entityNode->Entity.Handle);

                                            if (entity->Components & EntityComponentFlags_AI)
                                            {
                                                ImGui::PushID(entity->Handle);

                                                String label = Str_Format(g_GameMemory.FrameArena, "%S (0x%x)", entity->Name, entity->Handle);
                                                if (ImGui::Selectable(Str_ToCStr(label), entity->Handle == aiDebugger->SelectedEntityHandle))
                                                {
                                                    aiDebugger->SelectedEntityHandle = entity->Handle;
                                                }

                                                ImGui::PopID();
                                            }

                                            entityNode = entityNode->Entity.Next;
                                        }
                                    }

                                    entityNode = selectedRoomNode->Room.Entities.First;
                                    if (ImGui::CollapsingHeader("Interacts", ImGuiTreeNodeFlags_DefaultOpen))
                                    {
                                        while (entityNode != nullptr)
                                        {
                                            Entity* entity = Entity_Get(entityNode->Entity.Handle);

                                            if (entity->Type == EntityType_Interact)
                                            {
                                                ImGui::PushID(entity->Handle);

                                                String label = Str_Format(g_GameMemory.FrameArena, "%S (0x%x)", entity->Name, entity->Handle);
                                                if (ImGui::Selectable(Str_ToCStr(label), entity->Handle == aiDebugger->SelectedEntityHandle))
                                                {
                                                    aiDebugger->SelectedEntityHandle = entity->Handle;
                                                }

                                                ImGui::PopID();
                                            }

                                            entityNode = entityNode->Entity.Next;
                                        }
                                    }
                                }
                            }
                            ImGui::EndChild();
#pragma endregion{}
                            ImGui::SetCursorPos(ImVec2(cursor.x + 2 * columnSize.x, cursor.y));

#pragma region Entity Model Inspector
                            {
                                Entity* selectedEntity = nullptr;
                                EntityModelData* entityModel = nullptr;
                                if (selectedRoom != nullptr && selectedRoomNode->Room.Entities.Count > 0)
                                {
                                    ModelNode* selectedEntityNode = selectedRoomNode->Room.Entities.First;
                                    while (selectedEntityNode != nullptr)
                                    {
                                        if (selectedEntityNode->Entity.Handle == aiDebugger->SelectedEntityHandle)
                                        {
                                            selectedEntity = Entity_Get(selectedEntityNode->Entity.Handle);
                                            entityModel = &selectedEntityNode->Entity.Data;
                                            break;
                                        }
                                        selectedEntityNode = selectedEntityNode->Entity.Next;
                                    }
                                }

                                if (selectedEntity != nullptr && aiDebugger->HighlightEntity)
                                {
                                    Highlight_Arrow(selectedEntity->Handle);
                                }

                                if (ImGui::BeginChild("Entity Inspector Window", ImVec2(0, 0), ImGuiChildFlags_Borders) && entityModel != nullptr)
                                {
                                    ImGui::DragFloat3("Position", (f32*)&entityModel->Position, 1, 0, 0, "%.3f", ImGuiSliderFlags_ReadOnly);
                                    switch (selectedEntity->Type)
                                    {
                                        default:
                                        {
                                            ImGui::Text("Inspection UI undefined for this entity type.");
                                        }
                                        break;
                                    }
                                }
                                ImGui::EndChild();
                            }
#pragma endregion
                        }

                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Execution"))
                    {
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Thinking Log"))
                    {
                        ImVec2 cursor = ImGui::GetCursorPos();
                        ImVec2 available = ImGui::GetContentRegionAvail();
                        ImVec2 columnSize = ImVec2(Min(available.x * 0.5f, 230), available.y);

#pragma region Conversation Column
                        if (ImGui::BeginChild("Conversation List Window", columnSize, ImGuiChildFlags_Borders))
                        {
                            ImGui::SeparatorText("Conversations");

                            const ImVec2 cardSize = ImVec2(columnSize.x, 80.0f);

                            if (agent->Components & EntityComponentFlags_AI)
                            {
                                LLMConversation* conversation = (LLMConversation*)agent->AI.History;

                                while (conversation != nullptr)
                                {
                                    ImGui::PushID(conversation);

                                    const ImVec2 cardStartPos = ImGui::GetCursorScreenPos();

                                    bool clicked = ImGui::Selectable("##CardBg", conversation->ID == aiDebugger->SelectedConversationId, ImGuiSelectableFlags_AllowOverlap, cardSize);

                                    ImGui::SetCursorScreenPos(ImVec2(cardStartPos.x + ImGui::GetStyle().WindowPadding.x, cardStartPos.y + ImGui::GetStyle().WindowPadding.y));
                                    ImGui::BeginGroup();

                                    String idString = Str_Format(g_GameMemory.FrameArena, "%I64u", conversation->ID);
                                    ImGui::Text("Id: " STR_FMT, STR_ARG(idString));

                                    ImGui::SameLine();
                                    if (ImGui::SmallButton("Copy"))
                                    {
                                        SDL_SetClipboardText((const char*)idString.Data);
                                    }
                                    
                                    ImGui::Text("Thinking:"); ImGui::SameLine();
                                    ImVec4 thinkingColor = conversation->EnableThinking
                                        ? ImGui::GetStyle().Colors[ImGuiCol_HeaderHovered]
                                        : ImVec4(0.69f, 0.074f, 0.19f, 1.0f);
                                    ImGui::TextColored(thinkingColor, "%s", conversation->EnableThinking ? "Enabled" : "Disabled");

                                    u32 totalTokens = 0;
                                    f32 totalDuration = 0.0f;
                                    SDL_LockSpinlock(&conversation->Lock);
                                    {
                                        LLMStage* stage = conversation->Stages.First;
                                        while (stage != nullptr)
                                        {
                                            totalTokens += SDL_GetAtomicInt(&stage->GeneratedTokenCount);
                                            totalDuration += stage->Duration;
                                            stage = stage->Next;
                                        }
                                    }
                                    SDL_UnlockSpinlock(&conversation->Lock);

                                    ImGui::Text("Total Duration: %.3f", totalDuration);
                                    ImGui::Text("Total Tokens: %u", totalTokens);
                                    ImGui::Text("Total Stages: %u", conversation->Stages.Count);

                                    ImGui::EndGroup();
                                    ImGui::SetCursorScreenPos(ImVec2(cardStartPos.x, cardStartPos.y + cardSize.y));

                                    if (clicked)
                                    {
                                        aiDebugger->SelectedConversationId = conversation->ID;
                                    }

                                    ImGui::PopID();

                                    conversation = conversation->Next;
                                }
                            }
                        }
                        ImGui::EndChild();
#pragma endregion
                        ImGui::SetCursorPos(ImVec2(cursor.x + columnSize.x, cursor.y));

                        columnSize.x = 290;
#pragma region Stage Column
                        if (ImGui::BeginChild("Stage List Window", columnSize, ImGuiChildFlags_Borders))
                        {
                            ImGui::SeparatorText("Stages");

                            const ImVec2 cardSize = ImVec2(columnSize.x, 95.0f);

                            if (agent->Components & EntityComponentFlags_AI)
                            {
                                LLMConversation* conversation = (LLMConversation*)SDL_GetAtomicPointer(&agent->AI.History);
                                while (conversation != nullptr && conversation->ID != aiDebugger->SelectedConversationId)
                                {
                                    conversation = conversation->Next;
                                }

                                if (conversation != nullptr && conversation->ID == aiDebugger->SelectedConversationId)
                                {
                                    SDL_LockSpinlock(&conversation->Lock);
                                    LLMStage* stage = conversation->Stages.First;

                                    while (stage != nullptr)
                                    {
                                        ImGui::PushID(stage);

                                        const ImVec2 cardStartPos = ImGui::GetCursorScreenPos();

                                        bool clicked = ImGui::Selectable("##CardBg", stage->ID == aiDebugger->SelectedStageId, ImGuiSelectableFlags_AllowOverlap, cardSize);

                                        ImGui::SetCursorScreenPos(ImVec2(cardStartPos.x + ImGui::GetStyle().WindowPadding.x, cardStartPos.y + ImGui::GetStyle().WindowPadding.y));
                                        ImGui::BeginGroup();

                                        ImGui::TextColored(ImGui::GetStyle().Colors[ImGuiCol_HeaderHovered], STR_FMT, STR_ARG(stage->Name));

                                        ImGui::Text("Status: " STR_FMT, STR_ARG(LLMStageState_ToString(stage->State)));
                                        
                                        // Show Stage Flags
                                        {
                                            StringList flagsList = StringList{};
                                            if (HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly)) Str_List_Push(&flagsList, STR("DecodeOnly"), gameMemory->FrameArena);
                                            if (HAS_FLAGS(stage->Flags, LLMStageFlags_DisableThinkingPF)) Str_List_Push(&flagsList, STR("DisableThinkingPF"), gameMemory->FrameArena);
                                            if (HAS_FLAGS(stage->Flags, LLMStageFlags_Grammar)) Str_List_Push(&flagsList, STR("Grammar"), gameMemory->FrameArena);

                                            StringJoin join = StringJoin{ String{}, STR(", "), String{} };
                                            String text = flagsList.NodeCount > 0
                                                ? Str_List_Join(&flagsList, &join, gameMemory->FrameArena)
                                                : STR("None");
                                            ImGuiStyle style = ImGui::GetStyle();
                                            ImVec4 color = flagsList.NodeCount > 0
                                                ? style.Colors[ImGuiCol_HeaderHovered]
                                                : style.Colors[ImGuiCol_Text];
                                            color = style.Colors[ImGuiCol_Text];

                                            ImGui::Text("Flags: "); ImGui::SameLine(); ImGui::TextColored(color, STR_FMT, STR_ARG(text));
                                        }

                                        if (stage->State >= LLMStageState_Generating)
                                        {
                                            f32 timeSeconds = 0.0f;
                                            if (stage->State == LLMStageState_Generating)
                                            {
                                                f32 timeNow = (f32)SDL_GetTicksNS() / 1000000000.0f;
                                                timeSeconds = timeNow - stage->StartTime;
                                            }
                                            else if (stage->State & LLMStageState_CompletedBit)
                                            {
                                                timeSeconds = stage->Duration;
                                            }
                                            ImGui::Text("Time: %.3f", timeSeconds);

                                            u32 tokenCount = SDL_GetAtomicInt(&stage->GeneratedTokenCount);
                                            ImGui::SameLine();
                                            ImGui::Text("Tokens: %d", tokenCount);

                                            ImGui::SameLine();
                                            ImGui::Text("T/S: %.3f", (f32)tokenCount / timeSeconds);

                                            if (conversation->DecisionMode)
                                            {
                                                ImGuiStyle style = ImGui::GetStyle();

                                                ImVec4 goldColor = ImVec4(1.0f, 0.6f, 0.2f, 0.9f);

                                                DecisionOptionList* options = &stage->DecisionOptions;

                                                if (stage->DecisionOptions.DecisionType == DecisionType_Choice)
                                                {
                                                    DecisionOption* bestOption = options->First;
                                                    for (DecisionOption* option = options->First;
                                                        option != nullptr;
                                                        option = option->Next)
                                                    {
                                                        if (option->Probability > bestOption->Probability)
                                                        {
                                                            bestOption = option;
                                                        }
                                                    }

                                                    ImGui::Text("Choice (Best):");
                                                    ImGui::SameLine();
                                                    ImGui::TextColored(goldColor, STR_FMT, STR_ARG(bestOption->Key));
                                                }
                                                else if (stage->DecisionOptions.DecisionType == DecisionType_Noul)
                                                {
                                                    DecisionOption* trueOption = stage->DecisionOptions.Last;

                                                    ImVec4 color = trueOption->Probability >= 0.5f ? goldColor : style.Colors[ImGuiCol_Text];

                                                    ImGui::Text("Noul (True):");
                                                    ImGui::SameLine();
                                                    ImGui::TextColored(color, "%.3f%%", trueOption->Probability * 100.0f);
                                                }

                                                ImGui::Text("Confidence: %.3f%%", options->Confidence * 100.0f);
                                            }
                                        }

                                        ImGui::EndGroup();
                                        ImGui::SetCursorScreenPos(ImVec2(cardStartPos.x, cardStartPos.y + cardSize.y));

                                        if (clicked)
                                        {
                                            aiDebugger->SelectedStageId = stage->ID;
                                        }

                                        ImGui::PopID();

                                        stage = stage->Next;
                                    }

                                    SDL_UnlockSpinlock(&conversation->Lock);
                                }
                            }
                        }
                        ImGui::EndChild();
#pragma endregion
                        ImGui::SetCursorPos(ImVec2(cursor.x + columnSize.x + columnSize.x - 60, cursor.y));

                        if (ImGui::BeginChild("Stage Inspector", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
                        {   
                            ImGui::SeparatorText("Stage Inspector");
                            
                            LLMConversation* conversation = (LLMConversation*)SDL_GetAtomicPointer(&agent->AI.History);
                            while (conversation != nullptr && conversation->ID != aiDebugger->SelectedConversationId)
                            {
                                conversation = conversation->Next;
                            }

                            LLMStage* stage = nullptr;
                            if (conversation != nullptr && conversation->ID == aiDebugger->SelectedConversationId)
                            {
                                SDL_LockSpinlock(&conversation->Lock);
                                stage = conversation->Stages.First;
                                while (stage != nullptr && stage->ID != aiDebugger->SelectedStageId)
                                {
                                    stage = stage->Next;
                                }
                                SDL_UnlockSpinlock(&conversation->Lock);
                            }

                            if (stage != nullptr && stage->ID == aiDebugger->SelectedStageId)
                            {
                                ImGui::PushID(stage);

                                ImGuiTreeNodeFlags promptHeaderFlags = ImGuiTreeNodeFlags_None;
                                if (conversation->DecisionMode || HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly)) promptHeaderFlags |= ImGuiTreeNodeFlags_DefaultOpen;
                                if (ImGui::CollapsingHeader("Prompt", promptHeaderFlags))
                                {
                                    ImGui::PushID(&stage->Prompt);

                                    if (ImGui::Button("Copy Unformatted"))
                                    {
                                        char* promptC = Str_ToCStr(stage->Prompt, gameMemory->FrameArena);
                                        SDL_SetClipboardText(promptC);
                                    }

                                    ImGui::PopID();

                                    ImGui::NewLine();

                                    if (!conversation->DecisionMode)
                                    {
                                        ImGui::Text(STR_FMT, STR_ARG(stage->Prompt));
                                    }
                                    else
                                    {
                                        i32 jsonStartIdx = Str_FindFirst(stage->Prompt, '{');
                                        i32 jsonEndIdx = Str_FindLast(stage->Prompt, '}');

                                        String preJSON = Str_Prefix(stage->Prompt, jsonStartIdx);
                                        String postJSON = Str_Skip(stage->Prompt, jsonEndIdx + 1);
                                        
                                        String jsonFull = Str_Range(stage->Prompt.Data + jsonStartIdx, stage->Prompt.Data + jsonEndIdx + 1);

                                        // Beautify JSON
                                        String json = jsonFull;
                                        if (aiDebugger->BeautifyJSON)
                                        {
                                            json = String{};
                                            json.Data = ALLOC(g_GameMemory.FrameArena, u8, jsonFull.Size * 8);

                                            const i32 tab = 2;
                                            i32 currentTab = 0;

                                            bool insertTab = false;
                                            bool insertNewLine = false;

                                            u8* start = jsonFull.Data;
                                            u8* end = jsonFull.Data + jsonFull.Size;
                                            u8* current = start;
                                            while (current != end)
                                            {
                                                u8 character = *current;
                                                u8 prevCharacter = current > start
                                                    ? *(current - 1)
                                                    : 0;
                                                u8 nextCharacter = current < end
                                                    ? *(current + 1)
                                                    : 0;

                                                if (character == ' '
                                                    && (prevCharacter == ',' || prevCharacter == '{' || prevCharacter == '}'))
                                                {
                                                    current++;
                                                    continue;
                                                }

                                                if (insertTab)
                                                {
                                                    for (i32 i = 0; i < currentTab; i++)
                                                    {
                                                        json.Data[json.Size++] = ' ';
                                                    }
                                                }

                                                if (character == '{')
                                                {
                                                    json.Data[json.Size++] = character;
                                                        
                                                    currentTab += tab;
                                                    insertTab = true;
                                                    insertNewLine = true;
                                                }
                                                else if (character == '[' && !Char_IsDigit(nextCharacter, 10))
                                                {
                                                    json.Data[json.Size++] = character;
                                                        
                                                    currentTab += tab;
                                                    insertTab = true;
                                                    insertNewLine = true;
                                                }
                                                else if (character == ',')
                                                {
                                                    json.Data[json.Size++] = character;
                                                        
                                                    insertTab = true;
                                                    insertNewLine = true;
                                                }
                                                else if (character == ']' && nextCharacter != '\"')
                                                {
                                                    currentTab -= tab;
                                                    json.Data[json.Size++] = '\n';

                                                    for (i32 i = 0; i < currentTab; i++)
                                                    {
                                                        json.Data[json.Size++] = ' ';
                                                    }

                                                    json.Data[json.Size++] = character;
                                                        
                                                    insertTab = nextCharacter != ',';
                                                    insertNewLine = nextCharacter != ',';
                                                }
                                                else if (character == '}')
                                                {
                                                    currentTab -= tab;

                                                    json.Data[json.Size++] = '\n';

                                                    for (i32 i = 0; i < currentTab; i++)
                                                    {
                                                        json.Data[json.Size++] = ' ';
                                                    }

                                                    json.Data[json.Size++] = character;

                                                    insertTab = nextCharacter != ',';
                                                    insertNewLine = nextCharacter != ',';
                                                }
                                                else
                                                {
                                                    json.Data[json.Size++] = character;
                                                    insertTab = false;
                                                    insertNewLine = false;
                                                }

                                                if (insertNewLine)
                                                {
                                                    json.Data[json.Size++] = '\n';
                                                }

                                                current++;
                                            }
                                        }

                                        ImGui::Text(STR_FMT STR_FMT STR_FMT, STR_ARG(preJSON), STR_ARG(json), STR_ARG(postJSON));
                                    }
                                }

                                if (stage->State & LLMStageState_CompletedBit && !HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly))
                                {
                                    if (conversation->DecisionMode)
                                    {
                                        DecisionOptionList* options = &stage->DecisionOptions;

                                        DecisionOption* bestOption = options->First;
                                        for (DecisionOption* option = options->First;
                                            option != nullptr;
                                            option = option->Next)
                                        {
                                            if (option->Probability > bestOption->Probability)
                                            {
                                                bestOption = option;
                                            }
                                        }

                                        ImGuiStyle style = ImGui::GetStyle();

                                        ImVec4 goldColor = ImVec4(1.0f, 0.6f, 0.2f, 0.9f);

                                        if (ImGui::CollapsingHeader("Decision Results", ImGuiTreeNodeFlags_DefaultOpen))
                                        {
                                            ImGui::NewLine();

                                            for (DecisionOption* option = options->First;
                                                option != nullptr;
                                                option = option->Next)
                                            {
                                                ImVec4 color = option == bestOption ? goldColor : style.Colors[ImGuiCol_Text];

                                                ImGui::TextColored(color, STR_FMT " (%2.3f%%):", STR_ARG(option->Label), option->Probability * 100.0f);
                                                ImGui::SameLine();
                                                ImGui::Text(STR_FMT, STR_ARG(option->Key));
                                            }

                                            ImGui::NewLine();
                                        }
                                    }
                                    else
                                    {
                                        bool showCleanResponse = !HAS_FLAGS(stage->Flags, LLMStageFlags_Grammar);

                                        if (ImGui::CollapsingHeader("Response", showCleanResponse ? ImGuiTreeNodeFlags_None : ImGuiTreeNodeFlags_DefaultOpen))
                                        {
                                            ImGui::PushID(&stage->Response);

                                            if (ImGui::Button("Copy"))
                                            {
                                                char* responseC = Str_ToCStr(stage->Response, gameMemory->FrameArena);
                                                SDL_SetClipboardText(responseC);
                                            }

                                            ImGui::PopID();

                                            ImGui::NewLine();

                                            ImGui::Text("" STR_FMT, STR_ARG(stage->Response));
                                        }            

                                        if (showCleanResponse)
                                        {
                                            if (ImGui::CollapsingHeader("Clean Response", ImGuiTreeNodeFlags_DefaultOpen))
                                            {
                                                ImGui::PushID(&stage->CleanResponse);
                                        
                                                if (ImGui::Button("Copy"))
                                                {
                                                    char* responseC = Str_ToCStr(stage->CleanResponse, gameMemory->FrameArena);
                                                    SDL_SetClipboardText(responseC);
                                                }

                                                ImGui::PopID();

                                                ImGui::NewLine();

                                                ImGui::Text("" STR_FMT, STR_ARG(stage->CleanResponse));
                                            }
                                        }
                                    }
                                }

                                ImGui::PopID();
                            }
                        }
                        ImGui::EndChild();

                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            }
            ImGui::End();
        }
#pragma endregion

        // Agent Interaction
        if (editor->Windows[EditorWindowType_AgentInteraction].Open)
        {
            if (ImGui::Begin("Agent Interaction", &editor->Windows[EditorWindowType_AgentInteraction].Open))
            {
                AgentInteraction* agentInteraction = &editor->AgentInteraction;

                Entity* agent = Entity_Get(agentInteraction->Agent);

                ImGui::Text("Selected Agent: " STR_FMT " (%u)", STR_ARG(agent->Name), agent->Handle);

                ImGui::SameLine();

                if (ImGui::Button("Assign Task"))
                {
                    // Set Rules
                    if (agent->AI.AddRulesToPrompt)
                    {
                        String rules = Str_Copy(Str_FromCStr((char*)agentInteraction->RulesBuffer), g_GameMemory.PermanentArena);
                        agent->AI.Rules = rules;
                    }
                    
                    // Set Goal
                    {
                        String goal = Str_Copy(Str_FromCStr((char*)agentInteraction->GoalBuffer), g_GameMemory.PermanentArena);
                        agent->AI.Goal = goal;
                        agent->AI.IsGoalAchieved = false;
                    }
                    
                    agent->AI.IsActive = true;

                    agentInteraction->Agent = ENTITY_NIL_HANDLE;

                    editor->Windows[EditorWindowType_AgentInteraction].Open = false;
                }

                ImGui::NewLine();

                if (HAS_FLAGS(agent->Components, EntityComponentFlags_AI))
                {
                    ImGui::Text("Agent Goal:");
                    ImGui::InputTextMultiline("##GoalInputText",
                        (char*)agentInteraction->GoalBuffer, AGENT_INTERACTION_BUFFER_MAX_COUNT,
                        ImVec2(0, 0), ImGuiInputTextFlags_WordWrap);

                    ImGui::NewLine();

                    if (ImGui::CollapsingHeader("Example Goals", ImGuiTreeNodeFlags_DefaultOpen))
                    {
                        if (ImGui::BeginChild("Example Goals Section", ImVec2(0, 0), ImGuiChildFlags_Borders))
                        {
                            String exampleGoals[] =
                            {
                                STR("Explore all rooms. Once you've found a banana, bring it to the Bedroom and drop it there."),
                                STR("Explore all rooms. Then bring all found cardboard boxes into the Office room and drop them there."),
                                STR("Explore all rooms. Then bring all found cardboard boxes into the Office room and drop them there. Pack any fruit you might find along the way.")
                            };

                            u32 exampleGoalCount = sizeof(exampleGoals) / sizeof(String);

                            for (i32 i = 0; i < exampleGoalCount; i++)
                            {
                                String exampleGoal = exampleGoals[i];
                                
                                ImGui::PushID(exampleGoal.Data);

                                if (ImGui::BeginChild("Buttons", ImVec2(50, 50)))
                                {
                                    ImVec2 regionAvail = ImGui::GetContentRegionAvail();

                                    if (ImGui::Button("Copy", ImVec2(regionAvail.x, regionAvail.y * 0.49f)))
                                    {
                                        ImGui::SetClipboardText((char*)exampleGoal.Data);
                                    }
                                    if (ImGui::Button("Use", ImVec2(regionAvail.x, regionAvail.y * 0.49f)))
                                    {
                                        MemoryZero(agentInteraction->GoalBuffer, AGENT_INTERACTION_BUFFER_MAX_COUNT);
                                        MemoryCopy(agentInteraction->GoalBuffer, exampleGoal.Data, Max(exampleGoal.Size, AGENT_INTERACTION_BUFFER_MAX_COUNT));
                                    }
                                }
                                ImGui::EndChild();

                                ImGui::SameLine();

                                if (ImGui::BeginChild("Goal Text", ImVec2(0, 50), ImGuiChildFlags_Borders))
                                {
                                    ImGui::TextWrapped(STR_FMT, STR_ARG(exampleGoal));
                                }
                                ImGui::EndChild();

                                ImGui::PopID();
                            }

                        }
                        ImGui::EndChild();
                    }

                    ImGui::NewLine();

                    ImGui::Text("Add Rules"); ImGui::SameLine();
                    ImGui::Checkbox("##AddRulesCheckbox", &agent->AI.AddRulesToPrompt);

                    ImGui::BeginDisabled(!agent->AI.AddRulesToPrompt);
                    {
                        ImGui::Text("Rules:");
                        ImGui::InputTextMultiline("##RulesInputText",
                            (char*)agentInteraction->RulesBuffer, AGENT_INTERACTION_BUFFER_MAX_COUNT,
                            ImVec2(0, 0), ImGuiInputTextFlags_WordWrap);

                        if (ImGui::CollapsingHeader("Rules Examples"))
                        {
                            if (ImGui::BeginChild("Rules Examples Section", ImVec2(0, 0), ImGuiChildFlags_Borders))
                            {
                                String rulesExamples[] =
                                {
                                    STR("The lights should be ON for you to do anything in a room."),
                                };

                                u32 rulesExamplesCount = sizeof(rulesExamples) / sizeof(String);

                                for (i32 i = 0; i < rulesExamplesCount; i++)
                                {
                                    String rules = rulesExamples[i];

                                    ImGui::PushID(rules.Data);

                                    if (ImGui::BeginChild("Buttons", ImVec2(50, 50)))
                                    {
                                        ImVec2 regionAvail = ImGui::GetContentRegionAvail();

                                        if (ImGui::Button("Copy", ImVec2(regionAvail.x, regionAvail.y * 0.49f)))
                                        {
                                            ImGui::SetClipboardText((char*)rules.Data);
                                        }
                                        if (ImGui::Button("Use", ImVec2(regionAvail.x, regionAvail.y * 0.49f)))
                                        {
                                            MemoryZero(agentInteraction->RulesBuffer, AGENT_INTERACTION_BUFFER_MAX_COUNT);
                                            MemoryCopy(agentInteraction->RulesBuffer, rules.Data, Max(rules.Size, AGENT_INTERACTION_BUFFER_MAX_COUNT));
                                        }
                                    }
                                    ImGui::EndChild();

                                    ImGui::SameLine();

                                    if (ImGui::BeginChild("Rules Text", ImVec2(0, 50), ImGuiChildFlags_Borders))
                                    {
                                        ImGui::TextWrapped(STR_FMT, STR_ARG(rules));
                                    }
                                    ImGui::EndChild();

                                    ImGui::PopID();
                                }

                            }
                            ImGui::EndChild();
                        }
                    }
                    ImGui::EndDisabled();
                }
                else if (agent->Handle != ENTITY_NIL_HANDLE)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                    ImGui::Text("Agent doesn't have AI Component!");
                    ImGui::PopStyleColor();

                    if (ImGui::Button("Enable AI Component"))
                    {
                        String goal = Str_Copy(Str_FromCStr((char*)agentInteraction->GoalBuffer), g_GameMemory.PermanentArena);

                        FLAGS_SET(agent->Components, EntityComponentFlags_AI);
                    }
                }
            }
            ImGui::End();
        }

        // Countdown Window
        if (editor->Windows[EditorWindowType_CountdownWindow].Open)
        {
            if (ImGui::Begin("Countdown", &editor->Windows[EditorWindowType_CountdownWindow].Open))
            {
                CountdownWindow* countdownWindow = &editor->CountdownWindow;
                
                f32 normalFontSize = ImGui::GetFontSize();
                ImGui::UpdateCurrentFontSize(normalFontSize * 2.0f);

                ImGui::NewLine();

                ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "COUNTDOWN TO EXTINCTION");

                ImGui::NewLine();

                SDL_Time now = 0;
                SDL_GetCurrentTime(&now);

                // Target 1
                {
                    SDL_DateTime* target = &countdownWindow->TargetDate1;

                    SDL_Time targetTicks = now;
                    SDL_DateTimeToTime(target, &targetTicks);

                    SDL_Time delta = targetTicks - now;
                    SDL_Time deltaSeconds = SDL_NS_TO_SECONDS(delta);

                    bool negative = delta < 0;
                    if (negative)
                    {
                        deltaSeconds = -deltaSeconds;
                    }

                    i32 seconds = deltaSeconds % 60;
                    i32 minutes = ((deltaSeconds - seconds) / 60) % 60;
                    i32 hours = (deltaSeconds - (minutes / 60) - seconds) / 3600;
                    ImGui::Text("[%02u/%02u/%u]: %i:%02i:%02i", target->day, target->month, target->year, negative ? -hours : hours, minutes, seconds);

                    ImGui::NewLine();
                }

                // Target 2
                {
                    SDL_DateTime* target = &countdownWindow->TargetDate2;

                    SDL_Time targetTicks = now;
                    SDL_DateTimeToTime(target, &targetTicks);

                    SDL_Time delta = targetTicks - now;
                    SDL_Time deltaSeconds = SDL_NS_TO_SECONDS(delta);

                    bool negative = delta < 0;
                    if (negative)
                    {
                        deltaSeconds = -deltaSeconds;
                    }

                    i32 seconds = deltaSeconds % 60;
                    i32 minutes = ((deltaSeconds - seconds) / 60) % 60;
                    i32 hours = (deltaSeconds - (minutes / 60) - seconds) / 3600;
                    ImGui::Text("[%02u/%02u/%u]: %i:%02i:%02i", target->day, target->month, target->year, negative ? -hours : hours, minutes, seconds);

                    ImGui::NewLine();
                }

                // Target 3
                {
                    SDL_DateTime* target = &countdownWindow->TargetDate3;

                    SDL_Time targetTicks = now;
                    SDL_DateTimeToTime(target, &targetTicks);

                    SDL_Time delta = targetTicks - now;
                    SDL_Time deltaSeconds = SDL_NS_TO_SECONDS(delta);

                    i32 seconds = deltaSeconds % 60;
                    i32 minutes = ((deltaSeconds - seconds) / 60) % 60;
                    i32 hours = (deltaSeconds - (minutes / 60) - seconds) / 3600;
                    ImGui::Text("%02u/%02u/%u: % 4i:%02i:%02i", target->day, target->month, target->year, hours, minutes, seconds);

                    ImGui::NewLine();
                }

                // Target 4
                {
                    SDL_DateTime* target = &countdownWindow->TargetDate4;

                    SDL_Time targetTicks = now;
                    SDL_DateTimeToTime(target, &targetTicks);

                    SDL_Time delta = targetTicks - now;
                    SDL_Time deltaSeconds = SDL_NS_TO_SECONDS(delta);

                    i32 seconds = deltaSeconds % 60;
                    i32 minutes = ((deltaSeconds - seconds) / 60) % 60;
                    i32 hours = (deltaSeconds - (minutes / 60) - seconds) / 3600;
                    ImGui::Text("%02u/%02u/%u: % 4i:%02i:%02i", target->day, target->month, target->year, hours, minutes, seconds);

                    ImGui::NewLine();
                }

                ImGui::UpdateCurrentFontSize(normalFontSize);
            }
            ImGui::End();
        }
    }

    {}// Handle Input
    {
        ImGuiIO io = ImGui::GetIO();

        Entity* entity = Entity_Get(editor->SelectedEntity);

        f32 seconds = SDL_GetTicks() / 1000.0f;
        if (ImGui::IsKeyPressed(ImGuiKey_F5)
            && seconds - editor->WorldModeChangeTimestampSeconds > 1.0f)
        {
            editor->WorldModeChangeTimestampSeconds = seconds;

            WorldCommand command = WorldCommand{};
            command.Type = WorldCommand_SwitchMode;
            World_SubmitCommand(command);
        }

        // NOTE(yarik): Allow all cases except when RMB is Down and Mouse is over the Viewport (i.e. our input->Mouse[MOUSE_RIGHT] is true)
        //              and/or when ImGui wants Text Input (e.g. when user enters something into ImGui::TextInput())
        if (!input->Mouse[MOUSE_RIGHT].Down && !io.WantTextInput)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Q, false))
            {
                editor->ActiveHandleType = (GizmoType)0;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_W, false))
            {
                editor->ActiveHandleType = GizmoType_TranslationHandle;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_E, false))
            {
                editor->ActiveHandleType = GizmoType_RotationHandle;
            }
        }

        if (entity->Handle != ENTITY_NIL_HANDLE && entity->Handle != world->Root)
        {
            // NOTE(yarik): Unfortunately, almost the same code for Duplicating Selected Entity is duplicated
            //              withing the Entity Hierarchy's window code, because it should know whether that window active or not.
            if (!io.WantCaptureKeyboard || editor->PassthroughKeyboardInput)
            {
                if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) && ImGui::IsKeyPressed(ImGuiKey_D, false))
                {
                    editor->SelectedEntityDeferred = Entity_Clone(editor->SelectedEntity);
                }

                if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
                {
                    Entity_Remove(editor->SelectedEntity);
                    editor->SelectedEntityDeferred = ENTITY_NIL_HANDLE;
                }
            }
        }

#pragma region Handle Gizmos

        if (entity->Handle != ENTITY_NIL_HANDLE && entity->Handle != world->Root)
        {
            if (!(editor->Mode == EditorMode_Rooms && entity->Type == EntityType_Room))
            {
                switch (editor->ActiveHandleType)
                {
                    case GizmoType_TranslationHandle:
                    {
                        Transform worldPose = Entity_GetWorldPose(entity->Handle);
                        if (Editor_TranslationHandle(editor->SelectedEntity, &worldPose.Position, worldPose.Rotation))
                        {
                            Entity_SetWorldPose(entity->Handle, worldPose);

                            if (HAS_FLAGS(entity->Components, EntityComponentFlags_Rigidbody))
                            {
                                Transform worldPose = Entity_GetWorldPose(entity->Handle);
                                Physics_Teleport(entity->Rigidbody.Ptr, worldPose.Position, worldPose.Rotation);
                            }
                        }
                    }
                    break;

                    case GizmoType_RotationHandle:
                    {
                        Transform worldPose = Entity_GetWorldPose(entity->Handle);
                        if (Editor_RotationHandle(editor->SelectedEntity, worldPose.Position, &worldPose.Rotation))
                        {
                            Entity_SetWorldPose(entity->Handle, worldPose);

                            if (HAS_FLAGS(entity->Components, EntityComponentFlags_Rigidbody))
                            {
                                Transform worldPose = Entity_GetWorldPose(entity->Handle);
                                Physics_Teleport(entity->Rigidbody.Ptr, worldPose.Position, worldPose.Rotation);
                            }
                        }
                    }
                    break;
                }
            }
        }
#pragma endregion
    }

#pragma region RoomEditor
    if (editor->Mode == EditorMode_Rooms)
    {
        EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
        while (Entity_IteratorNext(&iterator))
        {
            Entity* room = Entity_Get(iterator.Current);
            if (room->Handle == ENTITY_NIL_HANDLE) continue;

            if (room->Type == EntityType_Door)
            {
                DrawDoorGizmos(room);
                continue;
            }

            if (room->Type != EntityType_Room) continue;

            glm::vec3 color = room->Handle == editor->SelectedEntity
                ? green
                : glm::mix(glm::vec3(green), glm::vec3(0.5f), 0.75f);

            DrawRoomGizmos(room->Handle, color, true);
        }

        if (Entity_Get(editor->SelectedEntity)->Type == EntityType_Room)
        {
            Entity* room = Entity_Get(editor->SelectedEntity);
            Renderer* renderer = (Renderer*)g_GameMemory.Renderer;

            RenderPacket* packets = ALLOC(g_GameMemory.FrameArena, RenderPacket, room->Data.Room.VerticesCount);

            struct
            {
                bool CreateVertex;
                glm::vec3 NewVertexPosition;
                u32 NewVertexIndex;

                bool RemoveVertex;
                u32 RemoveVertexIndex;

            } deferred{};

            static u32 contextIndex = 0;
            static glm::vec3 contextPosition;

            if (ImGui::BeginPopupContextWindow("##EdgeContextMenu"))
            {
                if (ImGui::Button("New Vertex"))
                {
                    deferred.CreateVertex = true;
                    deferred.NewVertexIndex = contextIndex + 1;
                    deferred.NewVertexPosition = contextPosition;
                    ImGui::CloseCurrentPopup();
                }

                ImGui::EndPopup();
            }

            if (ImGui::BeginPopupContextWindow("##VertexContextMenu"))
            {
                if (ImGui::Button("Remove"))
                {
                    deferred.RemoveVertex = true;
                    deferred.RemoveVertexIndex = contextIndex;
                    ImGui::CloseCurrentPopup();
                }

                ImGui::EndPopup();
            }

            // Vertices
            Material* vertexMaterial = &Assets_Get(assets->Engine.Materials.EditorY, AssetType_Material)->Material;
            for (u32 i = 0; i < room->Data.Room.VerticesCount; i++)
            {
                GizmoId gizmoId = ((ENTITY_IDX(room->Handle) >> 8) ^ (ENTITY_IDX(room->Handle) & 0xFF)) | (i << 15);

                if (Editor_2DVertexHandle(gizmoId, &room->Data.Room.Vertices[i]))
                {
                    room->Data.Room.Triangulated = false;
                }

                bool hovered = (ENTITY_IDX(editor->IdPickBufferValue) == gizmoId);

                if (hovered && input->Mouse[MOUSE_RIGHT].Pressed)
                {
                    contextIndex = i;
                    contextPosition = glm::vec3(room->Data.Room.Vertices[i].x, 0, room->Data.Room.Vertices[i].y);
                    ImGui::OpenPopup("##VertexContextMenu");
                }
            }

            glm::vec4 edgeColor = glm::vec4(0, 1, 0, 1);

            // Edges
            for (u32 i = 0; i < room->Data.Room.VerticesCount; i++)
            {
                u32 handleId = ENTITY_IDX(room->Handle) + room->Data.Room.VerticesCount + i;
                handleId = BIT(31) | ((GizmoType_RoomEdgeHandle & 0x7) << 24) | handleId;

                bool hovered = (editor->IdPickBufferValue & BIT(31)) && ((editor->IdPickBufferValue << 5) == (handleId << 5));

                glm::vec3 lineA = glm::vec3(room->Data.Room.Vertices[i].x, 0, room->Data.Room.Vertices[i].y);
                glm::vec3 lineB = glm::vec3(room->Data.Room.Vertices[(i + 1) % room->Data.Room.VerticesCount].x, 0, room->Data.Room.Vertices[(i + 1) % room->Data.Room.VerticesCount].y);

                Debug_Line(
                    lineA,
                    lineB,
                    edgeColor, edgeColor,
                    handleId,
                    hovered);

                Debug_Line(
                    lineA,
                    lineB,
                    glm::vec4(0, 0, 0, 0), glm::vec4(0, 0, 0, 0),
                    handleId,
                    true);

                if (hovered && input->Mouse[MOUSE_LEFT].Pressed)
                {
                    f32 timeNow = SDL_GetTicks() / 1000.0f;

                    if (timeNow - editor->RoomEditor.LastEdgeClickTime < 0.5f)
                    {
                        deferred.CreateVertex = true;
                        Plane plane{};
                        plane.Normal = glm::vec3(0, 1, 0);
                        deferred.NewVertexPosition = IntersectPlaneRay(&plane, &editor->CameraRay);
                        deferred.NewVertexIndex = i + 1;
                    }
                    else
                    {
                        editor->RoomEditor.LastEdgeClickTime = timeNow;
                    }
                }

                if (hovered && input->Mouse[MOUSE_RIGHT].Pressed)
                {
                    contextIndex = i;

                    Plane plane{};
                    plane.Normal = glm::vec3(0, 1, 0);
                    contextPosition = IntersectPlaneRay(&plane, &editor->CameraRay);

                    ImGui::OpenPopup("##EdgeContextMenu");
                }
            }

            if (deferred.CreateVertex && room->Data.Room.VerticesCount < ROOM_MAX_VERTICES_COUNT)
            {
                memmove(room->Data.Room.Vertices + deferred.NewVertexIndex + 1,
                    room->Data.Room.Vertices + deferred.NewVertexIndex,
                    sizeof(room->Data.Room.Vertices[0]) * (room->Data.Room.VerticesCount - deferred.NewVertexIndex));

                room->Data.Room.Vertices[deferred.NewVertexIndex] = glm::vec2(deferred.NewVertexPosition.x, deferred.NewVertexPosition.z);
                room->Data.Room.VerticesCount++;
            }

            if (deferred.RemoveVertex && room->Data.Room.VerticesCount > 3)
            {
                memmove(room->Data.Room.Vertices + deferred.RemoveVertexIndex,
                    room->Data.Room.Vertices + deferred.RemoveVertexIndex + 1,
                    sizeof(room->Data.Room.Vertices[0]) * (room->Data.Room.VerticesCount - deferred.RemoveVertexIndex));

                room->Data.Room.VerticesCount--;
            }
        }
    }
    
#pragma endregion

    {}// Entity Selection
    {
        // NOTE(yarik): Entity Selection SHOULD BE located after drawing all of the UI,
        //              because some UI (e.g. Hierarchy) changes SelectedEntityDeferred and in doing so,
        //              overwrites SelectedEntityDeferred from Entity Selection.

        if (input->Mouse[MOUSE_LEFT].Pressed)
        {
            // NOTE(yarik): The valueUnderCursor MAY NOT be an EntityHandle (for example, it could be Gizmo)
            u32 valueUnderCursor = Renderer_PickBufferValue();
            Entity* entity = Entity_Get(valueUnderCursor);

            if (valueUnderCursor == 0) // NOTE(yarik): 0 here DOES NOT mean ENTITY_NIL_VALUE, it means there is NOTHING under cursor
            {
                editor->SelectedEntityDeferred = ENTITY_NIL_HANDLE;
            }
            else if (entity->Handle != ENTITY_NIL_HANDLE)
            {
                editor->SelectedEntityDeferred = entity->Handle;
            }
        }
    }

    // Trigger Popups
    {
        if (editor->EntityComboContext.Requested)
        {
            ImGui::OpenPopup(editor->EntityComboContext.Id);
        }
    }
}

#pragma region Handles
bool Editor_2DVertexHandle(GizmoId gizmoId, glm::vec2* position, Material* material, bool fireOnRelease)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;
    Camera* camera = (Camera*)g_GameMemory.Camera;
    Input* input = (Input*)g_GameMemory.Input;
    Editor* editor = (Editor*)g_GameMemory.Editor;

    // ====== Rendering ======

    RenderPacket* packet = ALLOC(g_GameMemory.FrameArena, RenderPacket, 1);

    if (material == nullptr) material = &Assets_Get(assets->Engine.Materials.EditorY, AssetType_Material)->Material;
    Material* materialNeutral = &Assets_Get(assets->Engine.Materials.EditorNeutral, AssetType_Material)->Material;
    Material* materialTransparent = &Assets_Get(assets->Engine.Materials.Transparent, AssetType_Material)->Material;

    packet->Mesh = &Assets_Get(assets->Engine.Meshes.RoughSphere, AssetType_Mesh)->Mesh;
    packet->Material = material;

    packet->ID = BIT(31) | ((GizmoType_RoomVertexHandle & 0x7) << 24) | gizmoId;

    Transform transform{};
    transform.Position = glm::vec3(position->x, 0, position->y);
    transform.Rotation = glm::identity<glm::quat>();
    glm::vec3 toObject = transform.Position - camera->Position;
    glm::vec3 forward = camera->Orientation * glm::vec3(0, 0, -1); // RH, -Z forward
    f32 depth = glm::dot(toObject, forward);
    f32 worldHeightAtDistance = 2.0f * depth * tanf(glm::radians(camera->Perspective.FovDegrees) * 0.5f);
    transform.Scale = glm::vec3(worldHeightAtDistance * TRANSFORM_HANDLE_VERTICAL_SCREEN_FRACTION * 0.15f);
    packet->Transform = Transform_ToTRSMatrix(&transform);
    
    bool hovered = (editor->IdPickBufferValue & BIT(31)) && ((editor->IdPickBufferValue << 5) == (packet->ID << 5));

    if (editor->VertexHandle2D.Dragging)
    {
        if (editor->VertexHandle2D.ActiveHandleId == (packet->ID & 0xFFFFFF))
        {
            transform.Scale = glm::vec3(worldHeightAtDistance * TRANSFORM_HANDLE_VERTICAL_SCREEN_FRACTION * 0.13f);
            packet->Transform = Transform_ToTRSMatrix(&transform);
        }
        else
        {
            packet->Material = materialNeutral;
        }
    }
    else if (hovered)
    {
        transform.Scale = glm::vec3(worldHeightAtDistance * TRANSFORM_HANDLE_VERTICAL_SCREEN_FRACTION * 0.17f);
        packet->Transform = Transform_ToTRSMatrix(&transform);
    }

    Renderer_EnqueueDraw(packet, 1, RenderListIndex_Gizmos);

    // ====== Interactions ======

    if (input->Mouse[MOUSE_LEFT].Pressed && !editor->VertexHandle2D.Dragging && hovered) // On start dragging
    {
        editor->VertexHandle2D.Dragging = true;
        editor->VertexHandle2D.ActiveHandleId = packet->ID & 0xFFFFFF;

        Plane dragPlane = Plane{};
        dragPlane.Point = glm::vec3(position->x, 0, position->y);
        dragPlane.Normal = glm::vec3(0, 1, 0);

        editor->VertexHandle2D.DragStartIntersect = IntersectPlaneRay(&dragPlane, &editor->CameraRay);
        editor->VertexHandle2D.DragStartPosition = glm::vec3(position->x, 0, position->y);
    }

    bool result = false;

    if (editor->VertexHandle2D.Dragging && editor->VertexHandle2D.ActiveHandleId == (packet->ID & 0xFFFFFF))
    {
        Plane dragPlane = Plane{};
        dragPlane.Point = glm::vec3(position->x, 0, position->y);
        dragPlane.Normal = glm::vec3(0, 1, 0);

        glm::vec3 intersect = IntersectPlaneRay(&dragPlane, &editor->CameraRay);
        glm::vec3 delta = intersect - editor->VertexHandle2D.DragStartIntersect;

        glm::vec2 oldPosition = *position;
        glm::vec3 newPosition = glm::round((editor->VertexHandle2D.DragStartPosition + delta) * 10.0f) / 10.0f;
        *position = glm::vec2(newPosition.x, newPosition.z);

        if (input->Mouse[MOUSE_LEFT].Released) // On dropped
        {
            editor->VertexHandle2D.Dragging = false;
            editor->VertexHandle2D.ActiveHandleId = 0;
            
            result = fireOnRelease;
        }

        if (glm::length(oldPosition - glm::vec2(newPosition.x, newPosition.z)) > 0.01f)
        {
            result = true;
        }
    }

    return result;
}

bool Editor_TranslationHandle(GizmoId gizmoId, glm::vec3* position, glm::quat orientation)
{
    Editor* editor = (Editor*)g_GameMemory.Editor;
    Camera* camera = (Camera*)g_GameMemory.Camera;
    Input* input = (Input*)g_GameMemory.Input;
    Assets* assets = (Assets*)g_GameMemory.Assets;

    if (editor->TransformHandleWorldSpace)
    {
        orientation = glm::identity<glm::quat>();
    }

    // ------ Rendering ------

    Transform transform = Transform{};
    transform.Position = *position;
    transform.Rotation = orientation;
    
    glm::vec3 toObject = transform.Position - camera->Position;
    glm::vec3 forward = camera->Orientation * glm::vec3(0, 0, -1); // RH, -Z forward
    f32 depth = glm::dot(toObject, forward);
    f32 worldHeightAtDistance = 2.0f * depth * tanf(glm::radians(camera->Perspective.FovDegrees) * 0.5f);
    transform.Scale = glm::vec3(worldHeightAtDistance * TRANSFORM_HANDLE_VERTICAL_SCREEN_FRACTION);

    glm::mat4x4 worldTRS = Transform_ToTRSMatrix(&transform);
    
    Material* xMaterial = &Assets_Get(assets->Engine.Materials.EditorX, AssetType_Material)->Material;
    Material* yMaterial = &Assets_Get(assets->Engine.Materials.EditorY, AssetType_Material)->Material;
    Material* zMaterial = &Assets_Get(assets->Engine.Materials.EditorZ, AssetType_Material)->Material;
    Material* fullMaterial = &Assets_Get(assets->Engine.Materials.EditorFull, AssetType_Material)->Material;
    Material* neutralMaterial = &Assets_Get(assets->Engine.Materials.EditorNeutral, AssetType_Material)->Material;
    Material* activeMaterial = &Assets_Get(assets->Engine.Materials.EditorActive, AssetType_Material)->Material;
    Material* invisibleMaterial = &Assets_Get(assets->Engine.Materials.Transparent, AssetType_Material)->Material;

    u32 packetCount = 0;
    RenderPacket* packets = Renderer_PackPrefabRenderPackets(
        assets->Engine.ModelPrefabs.TrahslationHandle,
        &worldTRS,
        g_GameMemory.FrameArena,
        &packetCount);

    Assert(packetCount == 7 && "Didn't match expected model structure!");

    u32 midPacketCount = 0;
    RenderPacket* midPackets = Renderer_PackPrefabRenderPackets(
        assets->Engine.ModelPrefabs.TrahslationHandleMid,
        &worldTRS,
        g_GameMemory.FrameArena,
        &midPacketCount);

    Assert(midPacketCount == 7 && "Didn't match expected model structure!");

    u32 fatPacketCount = 0;
    RenderPacket* fatPackets = Renderer_PackPrefabRenderPackets(
        assets->Engine.ModelPrefabs.TrahslationHandleFat,
        &worldTRS,
        g_GameMemory.FrameArena,
        &fatPacketCount);

    Assert(fatPacketCount == 7 && "Didn't match expected model structure!");

    RenderPacket* center  = packets;
    RenderPacket* xArrow  = packets + 1;
    RenderPacket* zArrow  = packets + 2;
    RenderPacket* yArrow  = packets + 3;
    RenderPacket* zxPlane = packets + 4;
    RenderPacket* xyPlane = packets + 5;
    RenderPacket* yzPlane = packets + 6;

    for (u32 i = 0; i < packetCount; i++)
    {
        packets[i].ID = BIT(31) | ((GizmoType_TranslationHandle & 0x7) << 24) | (gizmoId & 0xFFFFFF);
    }
     
    center->ID  |= GizmoAxis_XYZ;
    xArrow->ID  |= GizmoAxis_X;
    yArrow->ID  |= GizmoAxis_Y;
    zArrow->ID  |= GizmoAxis_Z;
    xyPlane->ID |= GizmoAxis_XY;
    yzPlane->ID |= GizmoAxis_YZ;
    zxPlane->ID |= GizmoAxis_ZX;
    
    glm::vec3 view = editor->TranslationHandle.Dragging 
        ? editor->TranslationHandle.DragStartView
        : glm::normalize(toObject);

    if (glm::dot(view, glm::normalize(transform.Rotation * glm::vec3(1, 1, 0))) > 0)
    {
        xyPlane->Transform = glm::scale(xyPlane->Transform, glm::vec3(-1, -1, 1));
    }
    if (glm::dot(view, glm::normalize(transform.Rotation * glm::vec3(0, 1, 1))) > 0)
    {
        yzPlane->Transform = glm::scale(yzPlane->Transform, glm::vec3(1, -1, -1));
    }
    if (glm::dot(view, glm::normalize(transform.Rotation * glm::vec3(1, 0, 1))) > 0)
    {
        zxPlane->Transform = glm::scale(zxPlane->Transform, glm::vec3(-1, 1, -1));
    }
      
    center->Material = fullMaterial;
    xArrow->Material = xMaterial;
    yArrow->Material = yMaterial;
    zArrow->Material = zMaterial;
    xyPlane->Material = zMaterial;
    yzPlane->Material = xMaterial;
    zxPlane->Material = yMaterial;
     
    u32 pickBufferValue = Renderer_PickBufferValue();
    GizmoAxes pickedAxisFlags = (GizmoAxes)(pickBufferValue & GizmoAxis_XYZ);
    bool hovered = (pickBufferValue & BIT(31)) && ((pickBufferValue << 5) == (center->ID << 5));

    for (u32 i = 0; i < packetCount; i++)
    {
        bool dragged = editor->TranslationHandle.Dragging;
        bool directlyHovered = (packets[i].ID & GizmoAxis_XYZ) == pickedAxisFlags;
        bool indirectlyHovered = (packets[i].ID & pickedAxisFlags) != 0 && (packets[i].ID & GizmoAxis_XYZ & ~pickedAxisFlags) == 0;
        bool draggedPart = ((editor->TranslationHandle.ActiveHandleId & 0xFFFFFF) == (center->ID & 0xFFFFFF))
            && (((packets[i].ID & GizmoAxis_XYZ)& ~editor->TranslationHandle.AxisMask) == 0);

        if (directlyHovered || draggedPart)
        {
            packets[i].Mesh = midPackets[i].Mesh;
        }

        if (dragged && !draggedPart)
        {
            packets[i].Material = activeMaterial;
        }
        else if (!dragged && hovered && !indirectlyHovered)
        {
            packets[i].Material = neutralMaterial;
        }
    }

    for (u32 i = 0; i < fatPacketCount; i++)
    {
        fatPackets[i].ID = packets[i].ID;
        fatPackets[i].Transform = packets[i].Transform;
        fatPackets[i].Material = invisibleMaterial;
    }

    Renderer_EnqueueDraw(packets, packetCount, RenderListIndex_Gizmos);
    Renderer_EnqueueDraw(fatPackets, fatPacketCount, RenderListIndex_Gizmos);

    // ------ Interaction ------

    Ray cameraRay = Camera_MousePixelPositionToWorldRay(camera, input->MousePosition);

    if (input->Mouse[MOUSE_LEFT].Pressed && !editor->TranslationHandle.Dragging && hovered) // On start dragging
    {
        editor->TranslationHandle.AxisMask = pickedAxisFlags;
        editor->TranslationHandle.Dragging = true;
        editor->TranslationHandle.ActiveHandleId = (gizmoId & 0xFFFFFF);

        glm::vec3 axis{};
        switch (pickedAxisFlags)
        {
        case GizmoAxis_X:
            axis = orientation * glm::vec3(1, 0, 0);
            break;
        case GizmoAxis_Y:
            axis = orientation * glm::vec3(0, 1, 0);
            break;
        case GizmoAxis_Z:
            axis = orientation * glm::vec3(0, 0, 1);
            break;
        }
        axis = glm::normalize(axis);

        Plane dragPlane = Plane{};
        dragPlane.Point = *position;
        switch (pickedAxisFlags)
        {
        case GizmoAxis_X:            
        case GizmoAxis_Y:            
        case GizmoAxis_Z:
            glm::vec3 viewDir = glm::normalize(dragPlane.Point - camera->Position);
            glm::vec3 normal = glm::cross(axis, glm::cross(viewDir, axis));

            if (glm::length(normal) < 1e-6f) // picking a stable normal for extreme view angles
            {
                normal = glm::cross(axis, glm::vec3(0, 1, 0));
                if (glm::length(normal) < 1e-6f)
                    normal = glm::cross(axis, glm::vec3(1, 0, 0));
            }

            dragPlane.Normal = glm::normalize(normal);
            break;
        case GizmoAxis_XY:
            dragPlane.Normal = orientation * glm::vec3(0, 0, 1);
            break;
        case GizmoAxis_YZ:
            dragPlane.Normal = orientation * glm::vec3(1, 0, 0);
            break;
        case GizmoAxis_ZX:
            dragPlane.Normal = orientation * glm::vec3(0, 1, 0);
            break;
        case GizmoAxis_XYZ:
            dragPlane.Normal = camera->Position - dragPlane.Point;
            break;
        default:
            Assert(false);
            break;
        }
        dragPlane.Normal = glm::normalize(dragPlane.Normal);

        editor->TranslationHandle.DragStartIntersect = IntersectPlaneRay(&dragPlane, &cameraRay);
        editor->TranslationHandle.DragPlane = dragPlane;
        editor->TranslationHandle.DragStartView = glm::normalize(toObject);
    }

    if (input->Mouse[MOUSE_LEFT].Released && editor->TranslationHandle.Dragging) // On dropped
    {
        editor->TranslationHandle.Dragging = false;
        editor->TranslationHandle.ActiveHandleId = 0;
        editor->TranslationHandle.AxisMask = 0;
    }

    if (editor->TranslationHandle.Dragging)
    {
        bool singleAxis = false;
        glm::vec3 axis{};
        switch (editor->TranslationHandle.AxisMask)
        {
        case GizmoAxis_X:
            axis = orientation * glm::vec3(1, 0, 0);
            singleAxis = true;
            break;
        case GizmoAxis_Y:
            axis = orientation * glm::vec3(0, 1, 0);
            singleAxis = true;
            break;
        case GizmoAxis_Z:
            axis = orientation * glm::vec3(0, 0, 1);
            singleAxis = true;
            break;
        }
        axis = glm::normalize(axis);

        glm::vec3 intersect = IntersectPlaneRay(&editor->TranslationHandle.DragPlane, &cameraRay);
        glm::vec3 delta = intersect - editor->TranslationHandle.DragStartIntersect;

        if (singleAxis)
        {
            f32 t = glm::dot(delta, axis);
            *position = editor->TranslationHandle.DragPlane.Point + axis * t;
        }
        else
        {
            *position = editor->TranslationHandle.DragPlane.Point + delta;
        }

        return true;
    }

    return false;
}

bool Editor_RotationHandle(GizmoId gizmoId, glm::vec3 position, glm::quat* rotation)
{
    Editor* editor = (Editor*)g_GameMemory.Editor;
    Camera* camera = (Camera*)g_GameMemory.Camera;
    Input* input = (Input*)g_GameMemory.Input;
    Assets* assets = (Assets*)g_GameMemory.Assets;

    // ------ Rendering ------

    glm::mat4x4 worldTRS;
    // World TRS
    {
        Transform transform = Transform{};
        transform.Position = position;
        transform.Rotation = editor->TransformHandleWorldSpace
            ? glm::identity<glm::quat>()
            : *rotation;

        glm::vec3 toObject = transform.Position - camera->Position;
        glm::vec3 forward = camera->Orientation * glm::vec3(0, 0, -1); // RH, -Z forward
        f32 depth = glm::dot(toObject, forward);
        f32 worldHeightAtDistance = 2.0f * depth * tanf(glm::radians(camera->Perspective.FovDegrees) * 0.5f);
        transform.Scale = glm::vec3(worldHeightAtDistance * TRANSFORM_HANDLE_VERTICAL_SCREEN_FRACTION);

        worldTRS = Transform_ToTRSMatrix(&transform);
    }

    Material* xMaterial = &Assets_Get(assets->Engine.Materials.EditorX, AssetType_Material)->Material;
    Material* yMaterial = &Assets_Get(assets->Engine.Materials.EditorY, AssetType_Material)->Material;
    Material* zMaterial = &Assets_Get(assets->Engine.Materials.EditorZ, AssetType_Material)->Material;
    Material* neutralMaterial = &Assets_Get(assets->Engine.Materials.EditorNeutral, AssetType_Material)->Material;
    Material* activeMaterial = &Assets_Get(assets->Engine.Materials.EditorActive, AssetType_Material)->Material;
    Material* invisibleMaterial = &Assets_Get(assets->Engine.Materials.Transparent, AssetType_Material)->Material;

    u32 packetCount = 0;
    RenderPacket* packets = Renderer_PackPrefabRenderPackets(
        assets->Engine.ModelPrefabs.RotationHandle,
        &worldTRS,
        g_GameMemory.FrameArena,
        &packetCount);

    Assert(packetCount == 3 && "Didn't match expected model structure!");

    u32 midPacketCount = 0;
    RenderPacket* midPackets = Renderer_PackPrefabRenderPackets(
        assets->Engine.ModelPrefabs.RotationHandleMid,
        &worldTRS,
        g_GameMemory.FrameArena,
        &midPacketCount);

    Assert(midPacketCount == 3 && "Didn't match expected model structure!");

    u32 fatPacketCount = 0;
    RenderPacket* fatPackets = Renderer_PackPrefabRenderPackets(
        assets->Engine.ModelPrefabs.RotationHandleFat,
        &worldTRS,
        g_GameMemory.FrameArena,
        &fatPacketCount);

    Assert(fatPacketCount == 3 && "Didn't match expected model structure!");

    RenderPacket* yCircle = packets;
    RenderPacket* zCircle = packets + 1;
    RenderPacket* xCircle = packets + 2;

    for (u32 i = 0; i < packetCount; i++)
    {
        packets[i].ID = BIT(31) | ((GizmoType_RotationHandle & 0x7) << 24) | (gizmoId & 0xFFFFFF);
    }

    yCircle->ID |= GizmoAxis_Y;
    xCircle->ID |= GizmoAxis_X;
    zCircle->ID |= GizmoAxis_Z;

    yCircle->Material = yMaterial;
    xCircle->Material = xMaterial;
    zCircle->Material = zMaterial;

    u32 pickBufferValue = Renderer_PickBufferValue();
    GizmoAxes pickedAxisFlags = (GizmoAxes)(pickBufferValue & GizmoAxis_XYZ);
    bool hovered = (pickBufferValue & BIT(31)) && ((pickBufferValue << 5) == (yCircle->ID << 5));

    for (u32 i = 0; i < packetCount; i++)
    {
        bool dragged = editor->RotationHandle.Dragging;
        bool directlyHovered = (packets[i].ID & GizmoAxis_XYZ) == pickedAxisFlags;
        bool draggedPart = ((editor->RotationHandle.ActiveHandleId & 0xFFFFFF) == (yCircle->ID & 0xFFFFFF))
            && (((packets[i].ID & GizmoAxis_XYZ) & ~editor->RotationHandle.AxisMask) == 0);

        if (directlyHovered || draggedPart)
        {
            packets[i].Mesh = midPackets[i].Mesh;
        }

        if (dragged && !draggedPart)
        {
            packets[i].Material = activeMaterial;
        }
        else if (!dragged && hovered && !directlyHovered)
        {
            packets[i].Material = neutralMaterial;
        }
    }

    for (u32 i = 0; i < fatPacketCount; i++)
    {
        fatPackets[i].ID = packets[i].ID;
        fatPackets[i].Transform = packets[i].Transform;
        fatPackets[i].Material = invisibleMaterial;
    }

    Renderer_EnqueueDraw(packets, packetCount, RenderListIndex_Gizmos);
    Renderer_EnqueueDraw(fatPackets, packetCount, RenderListIndex_Gizmos);

    // ------ Interaction ------

    Ray cameraRay = Camera_MousePixelPositionToWorldRay(camera, input->MousePosition);

    if (input->Mouse[MOUSE_LEFT].Pressed && !editor->RotationHandle.Dragging && hovered)
    {
        editor->RotationHandle.AxisMask = pickedAxisFlags;
        editor->RotationHandle.Dragging = true;
        editor->RotationHandle.ActiveHandleId = (gizmoId & 0xFFFFFF);

        glm::vec3 axis{};
        glm::quat dragRotation = editor->TransformHandleWorldSpace
            ? glm::identity<glm::quat>()
            : *rotation;
        switch (pickedAxisFlags)
        {
            case GizmoAxis_X: axis = dragRotation * glm::vec3(1, 0, 0); break;
            case GizmoAxis_Y: axis = dragRotation * glm::vec3(0, 1, 0); break;
            case GizmoAxis_Z: axis = dragRotation * glm::vec3(0, 0, 1); break;
            default: axis = glm::vec3(0); break;
        }
        axis = glm::normalize(axis);

        Plane dragPlane{};
        dragPlane.Point = position;
        dragPlane.Normal = axis;

        editor->RotationHandle.DragPlane = dragPlane;
        editor->RotationHandle.StartRotation = *rotation;

        editor->RotationHandle.DragStartIntersect = IntersectPlaneRay(&dragPlane, &cameraRay);
    }

    if (input->Mouse[MOUSE_LEFT].Released && editor->RotationHandle.Dragging)
    {
        editor->RotationHandle.Dragging = false;
        editor->RotationHandle.ActiveHandleId = 0;
        editor->RotationHandle.AxisMask = 0;
    }

    if (editor->RotationHandle.Dragging)
    {
        glm::vec3 axis{};
        glm::quat dragRotation = editor->TransformHandleWorldSpace
            ? glm::identity<glm::quat>()
            : editor->RotationHandle.StartRotation;
        switch (editor->RotationHandle.AxisMask)
        {
            case GizmoAxis_X: axis = dragRotation * glm::vec3(1, 0, 0); break;
            case GizmoAxis_Y: axis = dragRotation * glm::vec3(0, 1, 0); break;
            case GizmoAxis_Z: axis = dragRotation * glm::vec3(0, 0, 1); break;
            default: axis = glm::vec3(0); break;
        }
        axis = glm::normalize(axis);

        f32 denom = glm::dot(cameraRay.Direction, axis);
        if (fabs(denom) < 1e-5f) return false;

        glm::vec3 current = IntersectPlaneRay(&editor->RotationHandle.DragPlane, &cameraRay);

        glm::vec3 v0 = editor->RotationHandle.DragStartIntersect - position;
        glm::vec3 v1 = current - position;

        f32 len0 = glm::length(v0);
        f32 len1 = glm::length(v1);

        if (len0 < 1e-6f || len1 < 1e-6f) return false;

        v0 /= len0;
        v1 /= len1;

        f32 d = glm::dot(v0, v1);
        if (d < -0.9999f) return false;

        f32 angle = atan2(glm::dot(axis, glm::cross(v0, v1)), d);

        const constexpr f32 step = glm::pi<f32>()/12; // 15 deg

        if (input->Keys[KEYCODE_LEFT_CTRL].Down) angle -= glm::mod(angle, step);

        *rotation = glm::angleAxis(angle, axis) * editor->RotationHandle.StartRotation;

        return true;
    }

    return false;
}
#pragma endregion

bool Editor_Picking_IsEntitySuitable(Entity* entity)
{
    if (entity)
    {
        Editor* editor = (Editor*)g_GameMemory.Editor;

        bool entityOk = entity->Handle != ENTITY_NIL_HANDLE;
        
        bool typeOk = 
            editor->PickingEntity.ExpectedType == EntityType_Nil
            || entity->Type == editor->PickingEntity.ExpectedType;
        
        bool componentsOk =
            editor->PickingEntity.RequiredComponents == EntityComponentFlags_None
            || HAS_FLAGS(entity->Components, editor->PickingEntity.RequiredComponents);

        return entityOk && typeOk && componentsOk;
    }

    return false;
}

String GetConfigFilePath(Arena* arena)
{
    if (arena == nullptr)
    {
        arena = g_GameMemory.FrameArena;
    }

    char* prefDirPath = SDL_GetPrefPath("Circus", "Krisa");
    String configPath = Path_Format(arena, PathStyle_SystemAbsolute, "%sConfig.txt", (const char*)prefDirPath);
    SDL_free(prefDirPath);
    return configPath;
}