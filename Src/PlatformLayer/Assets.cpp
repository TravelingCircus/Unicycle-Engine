#include "Assets.h"
#include "Entity.h"
#include "Rendering.h"
#include "Serialization.h"
#include <SDL3/SDL.h>
#include <stb_image.h>
#include <cgltf.h>
#include <gtc/quaternion.hpp>

extern GameMemory g_GameMemory;

static struct GltfToAsset
{
    AssetHandle* MeshIndexToModelHandle;
    AssetHandle* ImageIndexToTextureHandle;
    AssetHandle* MaterialIndexToMaterialHandle;
};

AssetId AssetId_Random()
{
    AssetId id = Random_U64();

#if 1
    Assets* assets = (Assets*)g_GameMemory.Assets;
    for (i32 i = 1; i < assets->AssetsCount; i++)
    {
        if (assets->Data[i].Id == id)
        {
            SDL_Log("AssetId_Random(): **Collision**" "\n"
                "\t" "Id: %llu",
                id);
        }
    }
#endif

    return id;
}

AssetId AssetId_FromString(String string)
{
    Assert(string.Size > 0);

    AssetId id = Hash(string);

#if 0
    Assets* assets = (Assets*)g_GameMemory.Assets;
    for (i32 i = 1; i < assets->AssetsCount; i++)
    {
        if (assets->Data[i].Id == id)
        {
            SDL_Log("AssetId_FromString(): **Collision**" "\n"
                "\t" "Id: %llu" "\n"
                "\t" "String: " STR_FMT,
                STR_ARG(string), id);
        }
    }
#endif

    return id;
}

void Assets_Init(GameMemory* gameMemory)
{
    Assets* assets = ALLOC(gameMemory->PermanentArena, Assets, 1);
    MemoryZero(assets, sizeof(Assets));
    assets->AssetsCount = 0;
    assets->NextFreeSlot = 1;

    gameMemory->Assets = assets;
}

Asset* Assets_Add(AssetType type, AssetId id, String name, String filePath, bool isMutable)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;

    Asset* asset = &assets->Data[assets->NextFreeSlot];
    *asset = {};
    asset->Type = type;
    asset->Handle = assets->NextFreeSlot;
    asset->Id = id;

    asset->Name = (name.Size > 0 && name.Data != nullptr) ? name : AssetType_ToString(asset->Type);

    asset->FilePath = filePath;
    
    asset->IsMutable = isMutable;
    
    assets->NextFreeSlot++;
    assets->AssetsCount++;

    return asset;
}

static Asset* Assets_Insert(Asset* readyAsset)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;

    Asset* asset = &assets->Data[assets->NextFreeSlot];
    *asset = *readyAsset;
    asset->Handle = assets->NextFreeSlot;

    assets->NextFreeSlot++;
    assets->AssetsCount++;

    return asset;
}

Asset* Assets_Get(AssetHandle handle, AssetType expectedType)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;

    if (handle >= ASSET_NIL_HANDLE && handle < MAX_ASSETS)
    {
        return &assets->Data[handle];
    }
    else
    {
        switch (expectedType)
        {
            case AssetType_None:
            {
                return &assets->Data[0];
            } break;
            case AssetType_Shader:
            {
                // TODO(yarik): Return default shader
                return &assets->Data[0];
            } break;
            case AssetType_Texture:
            {
                return &assets->Data[assets->Engine.Textures.DefaultAlbedo];
            } break;
            case AssetType_Material:
            {
                return &assets->Data[assets->Engine.Materials.Default];
            } break;
            case AssetType_Mesh:
            {
                // TODO(yarik): Return default mesh
                return &assets->Data[0];
            } break;
            case AssetType_Model:
            {
                // TODO(yarik): Return default model
                return &assets->Data[0];
            } break;
            default:
            {
                Assert(false && "Asset_Get isn't implemented for this AssetType");
            };
        }
    }
}

Asset* Assets_GetById(AssetId id, AssetType expectedType)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;
    
    if (id == ASSET_NIL_ID) return &assets->Data[0];

    for (u32 i = 1; i < assets->AssetsCount+1; i++)
    {
        Asset* asset = &assets->Data[i];
        if (asset->Id == id)
        {
            return asset;
        }
    }

    return &assets->Data[0];
}

void Assets_LoadAssets()
{
    Assets* assets = (Assets*)g_GameMemory.Assets;

#pragma region Engine Assets

    // Textures
    {
        String defaultTexturePath = Path_EngineAsset("kojima.png", g_GameMemory.PermanentArena);
        String whiteTexturePath = Path_EngineAsset("white.png", g_GameMemory.PermanentArena);
        String blackTexturePath = Path_EngineAsset("black.png", g_GameMemory.PermanentArena);
        String neutralNormalTexturePath = Path_EngineAsset("neutral_normal.png", g_GameMemory.PermanentArena);

        String editorIconLocalSpacePath = Path_EngineAsset("Editor/EditorIconLocalSpace.png", g_GameMemory.PermanentArena);
        String editorIconWorldSpacePath = Path_EngineAsset("Editor/EditorIconWorldSpace.png", g_GameMemory.PermanentArena);
        String editorIconStartPath = Path_EngineAsset("Editor/EditorIconStart.png", g_GameMemory.PermanentArena);
        String editorIconStopPath = Path_EngineAsset("Editor/EditorIconStop.png", g_GameMemory.PermanentArena);
        String editorIconPausePath = Path_EngineAsset("Editor/EditorIconPause.png", g_GameMemory.PermanentArena);
        String editorIconCollidersPath = Path_EngineAsset("Editor/EditorIconColliders.png", g_GameMemory.PermanentArena);
        String editorIconLightGizmosPath = Path_EngineAsset("Editor/EditorIconLightGizmos.png", g_GameMemory.PermanentArena);
        String editorIconBasisPath = Path_EngineAsset("Editor/EditorIconBasis.png", g_GameMemory.PermanentArena);
        String editorIconRoomEditorPath = Path_EngineAsset("Editor/EditorIconRoomEditor.png", g_GameMemory.PermanentArena);

        assets->Engine.Textures.DefaultAlbedo = LoadTexture(defaultTexturePath, g_GameMemory.FrameArena, true);
        assets->Engine.Textures.White = LoadTexture(whiteTexturePath, g_GameMemory.FrameArena, true);
        assets->Engine.Textures.Black = LoadTexture(blackTexturePath, g_GameMemory.FrameArena, true);
        assets->Engine.Textures.NeutralNormal = LoadTexture(neutralNormalTexturePath, g_GameMemory.FrameArena, true);
        
        assets->Engine.Icons.LocalSpace = LoadTexture(editorIconLocalSpacePath, g_GameMemory.FrameArena, true);
        assets->Engine.Icons.WorldSpace = LoadTexture(editorIconWorldSpacePath, g_GameMemory.FrameArena, true);
        assets->Engine.Icons.Start = LoadTexture(editorIconStartPath, g_GameMemory.FrameArena, true);
        assets->Engine.Icons.Stop = LoadTexture(editorIconStopPath, g_GameMemory.FrameArena, true);
        assets->Engine.Icons.Pause = LoadTexture(editorIconPausePath, g_GameMemory.FrameArena, true);
        assets->Engine.Icons.Colliders = LoadTexture(editorIconCollidersPath, g_GameMemory.FrameArena, true);
        assets->Engine.Icons.LightGizmos = LoadTexture(editorIconLightGizmosPath, g_GameMemory.FrameArena, true);
        assets->Engine.Icons.Basis = LoadTexture(editorIconBasisPath, g_GameMemory.FrameArena, true);
        assets->Engine.Icons.RoomEditor = LoadTexture(editorIconRoomEditorPath, g_GameMemory.FrameArena, true);

        Assert(assets->Engine.Textures.DefaultAlbedo != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Textures.White != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Textures.Black != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Textures.NeutralNormal != ASSET_NIL_HANDLE);

        Assert(assets->Engine.Icons.LocalSpace != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Icons.WorldSpace != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Icons.Start != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Icons.Stop != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Icons.Pause != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Icons.Colliders != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Icons.LightGizmos != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Icons.Basis != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Icons.RoomEditor != ASSET_NIL_HANDLE);

        assets->Data[assets->Engine.Textures.DefaultAlbedo].IsEngineAsset = true;
        assets->Data[assets->Engine.Textures.White].IsEngineAsset = true;
        assets->Data[assets->Engine.Textures.Black].IsEngineAsset = true;
        assets->Data[assets->Engine.Textures.NeutralNormal].IsEngineAsset = true;

        assets->Data[assets->Engine.Icons.LocalSpace].IsEngineAsset = true;
        assets->Data[assets->Engine.Icons.WorldSpace].IsEngineAsset = true;
        assets->Data[assets->Engine.Icons.Start].IsEngineAsset = true;
        assets->Data[assets->Engine.Icons.Stop].IsEngineAsset = true;
        assets->Data[assets->Engine.Icons.Pause].IsEngineAsset = true;
        assets->Data[assets->Engine.Icons.Colliders].IsEngineAsset = true;
        assets->Data[assets->Engine.Icons.LightGizmos].IsEngineAsset = true;
        assets->Data[assets->Engine.Icons.Basis].IsEngineAsset = true;
        assets->Data[assets->Engine.Icons.RoomEditor].IsEngineAsset = true;
    }

    // Meshes
    {
        // Cube
        static GeometryVertex cubeVertices[8] =
        {
            // Format: POSITION, NORMAL, COLOUR, UV
            { {-1.0f, -1.0f, -1.0f}, {0,0,-1}, {1,1,1}, {0,1} },
            { { 1.0f, -1.0f, -1.0f}, {0,0,-1}, {1,1,1}, {0,1} },
            { { 1.0f,  1.0f, -1.0f}, {0,0,-1}, {1,1,1}, {0,1} },
            { {-1.0f,  1.0f, -1.0f}, {0,0,-1}, {1,1,1}, {0,1} },
            { {-1.0f, -1.0f,  1.0f}, {0,0, 1}, {1,1,1}, {0,1} },
            { { 1.0f, -1.0f,  1.0f}, {0,0, 1}, {1,1,1}, {0,1} },
            { { 1.0f,  1.0f,  1.0f}, {0,0, 1}, {1,1,1}, {0,1} },
            { {-1.0f,  1.0f,  1.0f}, {0,0, 1}, {1,1,1}, {0,1} },
        };

        static VertexIndex cubeIndices[24] =
        {
            0, 1,
            1, 2,
            2, 3,
            3, 0,
            4, 5,
            5, 6,
            6, 7,
            7, 4,
            0, 4,
            1, 5,
            2, 6,
            3, 7
        };

        Asset* lineCube = Assets_Add(AssetType_Mesh, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "LineCube")), STR("LineCube"));
        lineCube->Mesh.VertexCount = 8;
        lineCube->Mesh.IndexCount = 24;
        lineCube->IsEngineAsset = true;
        assets->Engine.Meshes.LineCube = lineCube->Handle;
        Renderer_UploadMesh(&lineCube->Mesh, cubeVertices, lineCube->Mesh.VertexCount, cubeIndices, lineCube->Mesh.IndexCount);

        // Sphere
        static GeometryVertex sphereVertices[36] =
        {
            // Format: POSITION, NORMAL, COLOUR, UV

            // XY circle, around Z axis
            { { 1.000f,  0.000f,  0.000f}, { 1.000f,  0.000f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.866f,  0.500f,  0.000f}, { 0.866f,  0.500f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.500f,  0.866f,  0.000f}, { 0.500f,  0.866f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.000f,  1.000f,  0.000f}, { 0.000f,  1.000f,  0.000f}, {1,1,1}, {0, 1} },
            { {-0.500f,  0.866f,  0.000f}, {-0.500f,  0.866f,  0.000f}, {1,1,1}, {0, 1} },
            { {-0.866f,  0.500f,  0.000f}, {-0.866f,  0.500f,  0.000f}, {1,1,1}, {0, 1} },
            { {-1.000f,  0.000f,  0.000f}, {-1.000f,  0.000f,  0.000f}, {1,1,1}, {0, 1} },
            { {-0.866f, -0.500f,  0.000f}, {-0.866f, -0.500f,  0.000f}, {1,1,1}, {0, 1} },
            { {-0.500f, -0.866f,  0.000f}, {-0.500f, -0.866f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.000f, -1.000f,  0.000f}, { 0.000f, -1.000f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.500f, -0.866f,  0.000f}, { 0.500f, -0.866f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.866f, -0.500f,  0.000f}, { 0.866f, -0.500f,  0.000f}, {1,1,1}, {0, 1} },

            // XZ circle, around Y axis
            { { 1.000f,  0.000f,  0.000f}, { 1.000f,  0.000f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.866f,  0.000f,  0.500f}, { 0.866f,  0.000f,  0.500f}, {1,1,1}, {0, 1} },
            { { 0.500f,  0.000f,  0.866f}, { 0.500f,  0.000f,  0.866f}, {1,1,1}, {0, 1} },
            { { 0.000f,  0.000f,  1.000f}, { 0.000f,  0.000f,  1.000f}, {1,1,1}, {0, 1} },
            { {-0.500f,  0.000f,  0.866f}, {-0.500f,  0.000f,  0.866f}, {1,1,1}, {0, 1} },
            { {-0.866f,  0.000f,  0.500f}, {-0.866f,  0.000f,  0.500f}, {1,1,1}, {0, 1} },
            { {-1.000f,  0.000f,  0.000f}, {-1.000f,  0.000f,  0.000f}, {1,1,1}, {0, 1} },
            { {-0.866f,  0.000f, -0.500f}, {-0.866f,  0.000f, -0.500f}, {1,1,1}, {0, 1} },
            { {-0.500f,  0.000f, -0.866f}, {-0.500f,  0.000f, -0.866f}, {1,1,1}, {0, 1} },
            { { 0.000f,  0.000f, -1.000f}, { 0.000f,  0.000f, -1.000f}, {1,1,1}, {0, 1} },
            { { 0.500f,  0.000f, -0.866f}, { 0.500f,  0.000f, -0.866f}, {1,1,1}, {0, 1} },
            { { 0.866f,  0.000f, -0.500f}, { 0.866f,  0.000f, -0.500f}, {1,1,1}, {0, 1} },

            // YZ circle, around X axis
            { { 0.000f,  1.000f,  0.000f}, { 0.000f,  1.000f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.000f,  0.866f,  0.500f}, { 0.000f,  0.866f,  0.500f}, {1,1,1}, {0, 1} },
            { { 0.000f,  0.500f,  0.866f}, { 0.000f,  0.500f,  0.866f}, {1,1,1}, {0, 1} },
            { { 0.000f,  0.000f,  1.000f}, { 0.000f,  0.000f,  1.000f}, {1,1,1}, {0, 1} },
            { { 0.000f, -0.500f,  0.866f}, { 0.000f, -0.500f,  0.866f}, {1,1,1}, {0, 1} },
            { { 0.000f, -0.866f,  0.500f}, { 0.000f, -0.866f,  0.500f}, {1,1,1}, {0, 1} },
            { { 0.000f, -1.000f,  0.000f}, { 0.000f, -1.000f,  0.000f}, {1,1,1}, {0, 1} },
            { { 0.000f, -0.866f, -0.500f}, { 0.000f, -0.866f, -0.500f}, {1,1,1}, {0, 1} },
            { { 0.000f, -0.500f, -0.866f}, { 0.000f, -0.500f, -0.866f}, {1,1,1}, {0, 1} },
            { { 0.000f,  0.000f, -1.000f}, { 0.000f,  0.000f, -1.000f}, {1,1,1}, {0, 1} },
            { { 0.000f,  0.500f, -0.866f}, { 0.000f,  0.500f, -0.866f}, {1,1,1}, {0, 1} },
            { { 0.000f,  0.866f, -0.500f}, { 0.000f,  0.866f, -0.500f}, {1,1,1}, {0, 1} },
        };

        static VertexIndex sphereIndices[72] =
        {
            // XY circle
             0,  1,
             1,  2,
             2,  3,
             3,  4,
             4,  5,
             5,  6,
             6,  7,
             7,  8,
             8,  9,
             9, 10,
            10, 11,
            11,  0,

            // XZ circle
            12, 13,
            13, 14,
            14, 15,
            15, 16,
            16, 17,
            17, 18,
            18, 19,
            19, 20,
            20, 21,
            21, 22,
            22, 23,
            23, 12,

            // YZ circle
            24, 25,
            25, 26,
            26, 27,
            27, 28,
            28, 29,
            29, 30,
            30, 31,
            31, 32,
            32, 33,
            33, 34,
            34, 35,
            35, 24,
        };

        Asset* lineSphere = Assets_Add(AssetType_Mesh, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "LineSphere")), STR("LineSphere"));
        lineSphere->Mesh.VertexCount = 36;
        lineSphere->Mesh.IndexCount = 72;
        lineSphere->IsEngineAsset = true;
        assets->Engine.Meshes.LineSphere = lineSphere->Handle;
        Renderer_UploadMesh(&lineSphere->Mesh, sphereVertices, lineSphere->Mesh.VertexCount, sphereIndices, lineSphere->Mesh.IndexCount);

        // Rough Fill Sphere
        {
            const float X = 0.525731112119133606f;
            const float Z = 0.850650808352039932f;
            static GeometryVertex icoVertices[12] =
            {
                //   POSITION        NORMAL        COLOUR   UV
                { {-X, 0.0f,  Z}, {-X, 0.0f,  Z}, {1,1,1}, {0,1} },
                { { X, 0.0f,  Z}, { X, 0.0f,  Z}, {1,1,1}, {0,1} },
                { {-X, 0.0f, -Z}, {-X, 0.0f, -Z}, {1,1,1}, {0,1} },
                { { X, 0.0f, -Z}, { X, 0.0f, -Z}, {1,1,1}, {0,1} },

                { {0.0f,  Z,  X}, {0.0f,  Z,  X}, {1,1,1}, {0,1} },
                { {0.0f,  Z, -X}, {0.0f,  Z, -X}, {1,1,1}, {0,1} },
                { {0.0f, -Z,  X}, {0.0f, -Z,  X}, {1,1,1}, {0,1} },
                { {0.0f, -Z, -X}, {0.0f, -Z, -X}, {1,1,1}, {0,1} },

                { { Z,  X, 0.0f}, { Z,  X, 0.0f}, {1,1,1}, {0,1} },
                { {-Z,  X, 0.0f}, {-Z,  X, 0.0f}, {1,1,1}, {0,1} },
                { { Z, -X, 0.0f}, { Z, -X, 0.0f}, {1,1,1}, {0,1} },
                { {-Z, -X, 0.0f}, {-Z, -X, 0.0f}, {1,1,1}, {0,1} },
            };

            static VertexIndex icoTriangleIndices[60] =
            {
                 0,  4,  1,
                 0,  9,  4,
                 9,  5,  4,
                 4,  5,  8,
                 4,  8,  1,

                 8, 10,  1,
                 8,  3, 10,
                 5,  3,  8,
                 5,  2,  3,
                 2,  7,  3,

                 7, 10,  3,
                 7,  6, 10,
                 7, 11,  6,
                11,  0,  6,
                 0,  1,  6,

                 6,  1, 10,
                 9,  0, 11,
                 9, 11,  2,
                 9,  2,  5,
                 7,  2, 11
            };

            Asset* roughFillSphere = Assets_Add(AssetType_Mesh, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "RoughFillSphere")), STR("RoughFillSphere"));
            roughFillSphere->Mesh.VertexCount = 12;
            roughFillSphere->Mesh.IndexCount = 60;
            roughFillSphere->IsEngineAsset = true;
            assets->Engine.Meshes.RoughSphere = roughFillSphere->Handle;
            Renderer_UploadMesh(&roughFillSphere->Mesh, icoVertices, roughFillSphere->Mesh.VertexCount, icoTriangleIndices, roughFillSphere->Mesh.IndexCount);
        }
    }

    // Materials
    {
        Asset* defaultMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialDefault")), STR("Default"));
        defaultMaterialAsset->Material = {};
        defaultMaterialAsset->Material.Albedo = assets->Engine.Textures.DefaultAlbedo;
        defaultMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        defaultMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        defaultMaterialAsset->Material.Colour = glm::vec4(1.0f, 0.5f, 0.0f, 1.0f);
        defaultMaterialAsset->Material.IsOpaque = true;
        defaultMaterialAsset->IsEngineAsset = true;

        Asset* redMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialRed")), STR("Red"));
        redMaterialAsset->Material = {};
        redMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        redMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        redMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        redMaterialAsset->Material.Colour = glm::vec4(1.0f, 0.0f, 0.0f, 0.3f);
        redMaterialAsset->Material.IsOpaque = false;
        redMaterialAsset->IsEngineAsset = true;

        Asset* greenMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialGreen")), STR("Green"));
        greenMaterialAsset->Material = {};
        greenMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        greenMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        greenMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        greenMaterialAsset->Material.Colour = glm::vec4(0.0f, 1.0f, 0.0f, 0.3f);
        greenMaterialAsset->Material.IsOpaque = false;
        greenMaterialAsset->IsEngineAsset = true;

        Asset* blueMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialBlue")), STR("Blue"));
        blueMaterialAsset->Material = {};
        blueMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        blueMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        blueMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        blueMaterialAsset->Material.Colour = glm::vec4(0.0f, 0.0f, 1.0f, 0.3f);
        blueMaterialAsset->Material.IsOpaque = false;
        blueMaterialAsset->IsEngineAsset = true;

        Asset* editorPickingTransparent = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialEditorPickingTransparent")), STR("EditorPickingTransparent"));
        editorPickingTransparent->Material = {};
        editorPickingTransparent->Material.Albedo = assets->Engine.Textures.White;
        editorPickingTransparent->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        editorPickingTransparent->Material.DetailMap = assets->Engine.Textures.White;
        editorPickingTransparent->Material.Colour = glm::vec4(0.75f, 0.75f, 0.75f, 0.69f);
        editorPickingTransparent->Material.IsOpaque = false;
        editorPickingTransparent->IsEngineAsset = true;

        Asset* editorNeutralMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialEditorNeutral")), STR("EditorNeutral"));
        editorNeutralMaterialAsset->Material = {};
        editorNeutralMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        editorNeutralMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        editorNeutralMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        editorNeutralMaterialAsset->Material.Colour = glm::vec4(0.6f, 0.6f, 0.6f, 0.5f);
        editorNeutralMaterialAsset->Material.IsOpaque = false;
        editorNeutralMaterialAsset->IsEngineAsset = true;
        editorNeutralMaterialAsset->Material.ShaderType = ShaderType_GizmoHandles;

        Asset* editorActiveMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialEditorActive")), STR("EditorActive"));
        editorActiveMaterialAsset->Material = {};
        editorActiveMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        editorActiveMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        editorActiveMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        editorActiveMaterialAsset->Material.Colour = glm::vec4(0.988f, 0.815f, 0.42f, 0.9f);
        editorActiveMaterialAsset->Material.IsOpaque = false;
        editorActiveMaterialAsset->IsEngineAsset = true;
        editorActiveMaterialAsset->Material.ShaderType = ShaderType_GizmoHandles;

        Asset* editorXMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialEditorX")), STR("EditorX"));
        editorXMaterialAsset->Material = {};
        editorXMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        editorXMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        editorXMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        editorXMaterialAsset->Material.Colour = glm::vec4(0.988f, 0.254f, 0.125f, 1.0f);
        editorXMaterialAsset->Material.IsOpaque = true;
        editorXMaterialAsset->IsEngineAsset = true;
        editorXMaterialAsset->Material.ShaderType = ShaderType_GizmoHandles;

        Asset* editorYMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialEditorY")), STR("EditorY"));
        editorYMaterialAsset->Material = {};
        editorYMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        editorYMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        editorYMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        editorYMaterialAsset->Material.Colour = glm::vec4(0.125f, 0.988f, 0.254f, 1.0f);
        editorYMaterialAsset->Material.IsOpaque = true;
        editorYMaterialAsset->IsEngineAsset = true;
        editorYMaterialAsset->Material.ShaderType = ShaderType_GizmoHandles;

        Asset* editorZMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialEditorZ")), STR("EditorZ"));
        editorZMaterialAsset->Material = {};
        editorZMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        editorZMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        editorZMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        editorZMaterialAsset->Material.Colour = glm::vec4(0.254f, 0.125f, 0.988f, 1.0f);
        editorZMaterialAsset->Material.IsOpaque = true;
        editorZMaterialAsset->IsEngineAsset = true;
        editorZMaterialAsset->Material.ShaderType = ShaderType_GizmoHandles;

        Asset* editorFullMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialEditorFull")), STR("EditorFull"));
        editorFullMaterialAsset->Material = {};
        editorFullMaterialAsset->Material.Albedo = assets->Engine.Textures.White;
        editorFullMaterialAsset->Material.NormalMap = assets->Engine.Textures.NeutralNormal;
        editorFullMaterialAsset->Material.DetailMap = assets->Engine.Textures.White;
        editorFullMaterialAsset->Material.Colour = glm::vec4(0.95f, 0.95f, 0.95f, 1.0f);
        editorFullMaterialAsset->Material.IsOpaque = true;
        editorFullMaterialAsset->IsEngineAsset = true;
        editorFullMaterialAsset->Material.ShaderType = ShaderType_GizmoHandles;

        Asset* transparentMaterialAsset = Assets_Add(AssetType_Material, AssetId_FromString(STR(ENGINE_ASSETS_DIR_NAME "|" "MaterialTransparent")), STR("Transparent"));
        transparentMaterialAsset->Material = {};
        transparentMaterialAsset->IsEngineAsset = true;
        transparentMaterialAsset->Material.ShaderType = ShaderType_GizmoHandles;

        assets->Engine.Materials.Default = defaultMaterialAsset->Handle;
        assets->Engine.Materials.RedTransparent = redMaterialAsset->Handle;
        assets->Engine.Materials.GreenTransparent = greenMaterialAsset->Handle;
        assets->Engine.Materials.BlueTransparent = blueMaterialAsset->Handle;
        assets->Engine.Materials.EditorPickingTransparent = editorPickingTransparent->Handle;
        assets->Engine.Materials.EditorX = editorXMaterialAsset->Handle;
        assets->Engine.Materials.EditorY = editorYMaterialAsset->Handle;
        assets->Engine.Materials.EditorZ = editorZMaterialAsset->Handle;
        assets->Engine.Materials.EditorNeutral = editorNeutralMaterialAsset->Handle;
        assets->Engine.Materials.EditorActive = editorActiveMaterialAsset->Handle;
        assets->Engine.Materials.EditorFull = editorFullMaterialAsset->Handle;
        assets->Engine.Materials.Transparent = transparentMaterialAsset->Handle;

        Assert(assets->Engine.Materials.Default != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.BlueTransparent != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.GreenTransparent != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.RedTransparent != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.EditorPickingTransparent != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.EditorX != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.EditorY != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.EditorZ != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.EditorNeutral != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.EditorFull != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.EditorActive != ASSET_NIL_HANDLE);
        Assert(assets->Engine.Materials.Transparent != ASSET_NIL_HANDLE);
    }

    // Prefabs
    {
        String translationHandlePath = Path_EngineAsset("Editor/TranslationHandle.glb", g_GameMemory.PermanentArena);
        Entity* translationHandle = Prefab_Get(LoadModelAsPrefab(translationHandlePath));
        translationHandle->Rigidbody = {};
        assets->Engine.ModelPrefabs.TrahslationHandle = translationHandle->Handle;

        String translationHandleMidPath = Path_EngineAsset("Editor/TranslationHandleMid.glb", g_GameMemory.PermanentArena);
        Entity* translationHandleMid = Prefab_Get(LoadModelAsPrefab(translationHandleMidPath));
        translationHandleMid->Rigidbody = {};
        assets->Engine.ModelPrefabs.TrahslationHandleMid = translationHandleMid->Handle;

        String translationHandleFatPath = Path_EngineAsset("Editor/TranslationHandleFat.glb", g_GameMemory.PermanentArena);
        Entity* translationHandleFat = Prefab_Get(LoadModelAsPrefab(translationHandleFatPath));
        translationHandleFat->Rigidbody = {};
        assets->Engine.ModelPrefabs.TrahslationHandleFat = translationHandleFat->Handle;

        String rotationHandlePath = Path_EngineAsset("Editor/RotationHandle.glb", g_GameMemory.PermanentArena);
        Entity* rotationHandle = Prefab_Get(LoadModelAsPrefab(rotationHandlePath));
        rotationHandle->Rigidbody = {};
        assets->Engine.ModelPrefabs.RotationHandle = rotationHandle->Handle;

        String rotationHandleMidPath = Path_EngineAsset("Editor/RotationHandleMid.glb", g_GameMemory.PermanentArena);
        Entity* rotationHandleMid = Prefab_Get(LoadModelAsPrefab(rotationHandleMidPath));
        rotationHandleMid->Rigidbody = {};
        assets->Engine.ModelPrefabs.RotationHandleMid = rotationHandleMid->Handle;

        String rotationHandleFatPath = Path_EngineAsset("Editor/RotationHandleFat.glb", g_GameMemory.PermanentArena);
        Entity* rotationHandleFat = Prefab_Get(LoadModelAsPrefab(rotationHandleFatPath));
        rotationHandleFat->Rigidbody = {};
        assets->Engine.ModelPrefabs.RotationHandleFat = rotationHandleFat->Handle;

        Assert(assets->Engine.ModelPrefabs.TrahslationHandle != PREFAB_NIL_HANDLE);
        Assert(assets->Engine.ModelPrefabs.TrahslationHandleMid != PREFAB_NIL_HANDLE);
        Assert(assets->Engine.ModelPrefabs.TrahslationHandleFat != PREFAB_NIL_HANDLE);
        Assert(assets->Engine.ModelPrefabs.RotationHandle != PREFAB_NIL_HANDLE);
        Assert(assets->Engine.ModelPrefabs.RotationHandleMid != PREFAB_NIL_HANDLE);
        Assert(assets->Engine.ModelPrefabs.RotationHandleFat != PREFAB_NIL_HANDLE);
    }
#pragma endregion

    // Assets
    {
        PathStyle pathStyle = Path_GetStyle(g_GameMemory.Config.DataPath);
        String assetsDir = Path_Format(g_GameMemory.FrameArena, pathStyle, "%S/" ASSETS_DIR_NAME, g_GameMemory.Config.DataPath);

        u64 fileCount = 0;
        String* assetFiles = Path_ListFiles(assetsDir, &fileCount);

        for (u32 i = 0; i < fileCount; i++)
        {
            String fileName = assetFiles[i];
            FileExtension extension = Path_GetExtension(fileName);

            String filePath = Path_Format(g_GameMemory.FrameArena, pathStyle, "%S/%S", assetsDir, fileName);

            switch (extension)
            {
            case FileExtension_GLB:
            case FileExtension_GLTF:
            {
                LoadModelAsPrefab(filePath);
            }
            break;

            case FileExtension_MAT:
            {
                Asset deserializedAsset = assets->Data[0];
                DeserializeFromFile(filePath, &deserializedAsset, g_GameMemory.PermanentArena);

                if (deserializedAsset.Type != AssetType_None)
                {
                    Assets_Insert(&deserializedAsset);
                }
            }
            break;

            default:
                break;
            }
        }
    }

    // Prefabs
    {
        PathStyle pathStyle = Path_GetStyle(g_GameMemory.Config.DataPath);
        String prefabsDir = Path_Format(g_GameMemory.FrameArena, pathStyle, "%S/" PREFABS_DIR_NAME, g_GameMemory.Config.DataPath);

        u64 fileCount = 0;
        String* prefabFiles = Path_ListFiles(prefabsDir, &fileCount);

        for (u32 i = 0; i < fileCount; i++)
        {
            String fileName = prefabFiles[i];
            FileExtension extension = Path_GetExtension(fileName);

            String filePath = Path_Format(g_GameMemory.FrameArena, pathStyle, "%S/%S", prefabsDir, fileName);

            Asset deserializedAsset = assets->Data[0];
            DeserializeFromFile(filePath, &deserializedAsset, g_GameMemory.PermanentArena);

            if (deserializedAsset.Type != AssetType_None)
            {
                Assets_Insert(&deserializedAsset);
            }
        }
    }
}

#pragma region Importing
Shader* LoadShader(String vertexFilePath, String fragmentFilePath, Arena* permanentArena)
{
    Buffer vertexShader = File_Read(vertexFilePath, permanentArena);
    Buffer fragmentShader = File_Read(fragmentFilePath, permanentArena);

    String relativeFilePath = Path_ConvertToDataRelative(vertexFilePath, g_GameMemory.PermanentArena);
    AssetId assetId = AssetId_FromString(relativeFilePath);
    String name = Str_Format(g_GameMemory.PermanentArena, "%S | %S", Path_GetFileName(vertexFilePath), Path_GetFileName(fragmentFilePath));
    Asset* shaderAsset = Assets_Add(AssetType_Shader, assetId, name, relativeFilePath);
    shaderAsset->Shader = {};
    shaderAsset->Shader.VertexSize = vertexShader.Size;
    shaderAsset->Shader.VertexBytes = vertexShader.Data;
    shaderAsset->Shader.FragmentSize = fragmentShader.Size;
    shaderAsset->Shader.FragmentBytes = fragmentShader.Data;
    shaderAsset->Shader.VertexFilePath = vertexFilePath;
    shaderAsset->Shader.FragmentFilePath = fragmentFilePath;

    return &shaderAsset->Shader;
}

Shader* LoadShader(String computeFilePath, Arena* arena)
{
    Buffer computeShader = File_Read(computeFilePath, arena);

    String relativeFilePath = Path_ConvertToDataRelative(computeFilePath, g_GameMemory.PermanentArena);
    AssetId assetId = AssetId_FromString(relativeFilePath);
    String name = Str_Copy(Path_GetFileName(computeFilePath), g_GameMemory.PermanentArena);
    Asset* shaderAsset = Assets_Add(AssetType_Shader, assetId, name, relativeFilePath);
    shaderAsset->Shader = {};
    shaderAsset->Shader.ComputeSize = computeShader.Size;
    shaderAsset->Shader.ComputeBytes = computeShader.Data;
    shaderAsset->Shader.ComputeFilePath = computeFilePath;

    return &shaderAsset->Shader;
}

AssetHandle LoadTexture(String filePath, Arena* arena, bool createImTextureRef)
{
    Marker marker = Arena_Marker(arena);

    Buffer rawTexture = File_Read(filePath, arena);

    String relativeFilePath = Path_ConvertToDataRelative(filePath, g_GameMemory.PermanentArena);
    AssetId assetId = AssetId_FromString(relativeFilePath);
    String name = Str_Copy(Path_GetFileName(relativeFilePath), g_GameMemory.PermanentArena);
    AssetHandle textureHandle = LoadTextureFromMemory(rawTexture.Data, rawTexture.Size, assetId, name, createImTextureRef);

    Asset* textureAsset = Assets_Get(textureHandle, AssetType_Texture);
    textureAsset->FilePath = relativeFilePath;

    Arena_Free(arena, marker);

    return textureHandle;
}

AssetHandle LoadTextureFromMemory(u8* rawTexture, u64 rawTextureSize, AssetId id, String name, bool createImTextureRef)
{
    i32 width, height, channelsInFile;
    stbi_info_from_memory(rawTexture, rawTextureSize, &width, &height, &channelsInFile);

    i32 channels = 4;
    u64 size = width * height * channels;

    u8* pixels = stbi_load_from_memory(rawTexture, rawTextureSize, &width, &height, &channelsInFile, channels);

    Asset* textureAsset = Assets_Add(AssetType_Texture, id, name);
    Texture* texture = &textureAsset->Texture;
    *texture = {};
    texture->Width = width;
    texture->Height = height;
    texture->Format = VK_FORMAT_R8G8B8A8_SRGB;
#if 0
    texture->Pixels = pixels;
    texture->Size = size;
#endif

    Renderer_UploadTexture(texture, pixels, size, createImTextureRef);

    stbi_image_free(pixels);

    return textureAsset->Handle;
}

static AssetHandle LoadModel(cgltf_mesh* modelRaw, cgltf_data* gltfData, String modelIdString, String gltfPath, Arena* arena)
{
    AssetId modelId = AssetId_FromString(modelIdString);
    String modelName = Str_Copy(Str_FromCStr(modelRaw->name), g_GameMemory.PermanentArena);
    Asset* modelAsset = Assets_Add(AssetType_Model, modelId, modelName, gltfPath);
    modelAsset->Model = {};
    modelAsset->Model.bbMin = glm::vec3(FLT_MAX);
    modelAsset->Model.bbMax = glm::vec3(-FLT_MAX);
    modelAsset->Model.MeshCount = modelRaw->primitives_count;
    
    for (i32 i = 0;
        i < modelRaw->primitives_count;
        i++)
    {
        cgltf_primitive* primitive = modelRaw->primitives + i;

        cgltf_accessor* indicesAccessor = primitive->indices;

        Assert(indicesAccessor->stride == sizeof(VertexIndex));

        u64 indexCount = indicesAccessor->count;
        u8* indexBuffer = (u8*)indicesAccessor->buffer_view->buffer->data + indicesAccessor->buffer_view->offset;
        u64 indexBufferSize = indicesAccessor->buffer_view->size;

        u64 vertexCount = 0;
        f32* vertexBuffer = nullptr;
        u64 vertexBufferSize = 0;

        u64 normalCount = 0;
        f32* normalBuffer = nullptr;
        u64 normalBufferSize = 0;

        u64 uvCount = 0;
        f32* uvBuffer = nullptr;
        u64 uvBufferSize = 0;

        glm::vec3 bbMin{};
        glm::vec3 bbMax{};

        for (i32 j = 0; j < primitive->attributes_count; j++)
        {
            cgltf_attribute* attribute = primitive->attributes + j;

            cgltf_accessor* accessor = attribute->data;

            cgltf_buffer_view* bufferView = accessor->buffer_view;
            cgltf_buffer* buffer = bufferView->buffer;

            if (attribute->type == cgltf_attribute_type_position)
            {
                Assert(accessor->type == cgltf_type_vec3);
                Assert(accessor->component_type == cgltf_component_type_r_32f);

                vertexCount = accessor->count;
                vertexBuffer = (f32*)((u8*)buffer->data + bufferView->offset);
                vertexBufferSize = bufferView->size;

                bbMin = glm::vec3(accessor->min[0], accessor->min[1], accessor->min[2]);
                bbMax = glm::vec3(accessor->max[0], accessor->max[1], accessor->max[2]);

                modelAsset->Model.bbMin = glm::vec3(
                    Min(modelAsset->Model.bbMin.x, accessor->min[0]),
                    Min(modelAsset->Model.bbMin.y, accessor->min[1]),
                    Min(modelAsset->Model.bbMin.z, accessor->min[2]));

                modelAsset->Model.bbMax = glm::vec3(
                    Max(modelAsset->Model.bbMax.x, accessor->max[0]),
                    Max(modelAsset->Model.bbMax.y, accessor->max[1]),
                    Max(modelAsset->Model.bbMax.z, accessor->max[2]));
            }
            else if (attribute->type == cgltf_attribute_type_normal)
            {
                Assert(accessor->type == cgltf_type_vec3);
                Assert(accessor->component_type == cgltf_component_type_r_32f);

                normalCount = accessor->count;
                normalBuffer = (f32*)((u8*)buffer->data + bufferView->offset);
                normalBufferSize = bufferView->size;
            }
            else if (attribute->type == cgltf_attribute_type_texcoord)
            {
                if (attribute->index == 0)
                {
                    Assert(accessor->type == cgltf_type_vec2);
                    Assert(accessor->component_type == cgltf_component_type_r_32f);

                    uvCount = accessor->count;
                    uvBuffer = (f32*)((u8*)buffer->data + bufferView->offset);
                    uvBufferSize = bufferView->size;
                }
                
                // TODO(yarik): Do something with TEXCOORD_1?
            }
        }

        Assert(vertexBuffer != nullptr);
        Assert(normalBuffer != nullptr);
        Assert(uvBuffer != nullptr);

        Assert(vertexCount == uvCount);
        Assert(vertexCount == normalCount);

        Assert(indexCount == (indexBufferSize / sizeof(VertexIndex)));
        Assert(vertexCount == (vertexBufferSize / sizeof(glm::vec3)));
        Assert(normalCount == (normalBufferSize / sizeof(glm::vec3)));
        Assert(uvCount == (uvBufferSize / sizeof(glm::vec2)));

        AssetId meshId = AssetId_FromString(Str_Format(g_GameMemory.FrameArena, "%S|Mesh%i", modelIdString, i));
        String meshName = Str_Format(g_GameMemory.PermanentArena, "%S|Mesh%i", modelName, i);
        Asset* meshAsset = Assets_Add(AssetType_Mesh, meshId, meshName, gltfPath);
        meshAsset->Mesh = {};
        meshAsset->Mesh.IndexCount = indexCount;
        meshAsset->Mesh.VertexCount = vertexCount;

        meshAsset->Mesh.BBMin = bbMin;
        meshAsset->Mesh.BBMax = bbMax;

        // Index/Vertex/Normal/UV copying
        meshAsset->Mesh.IndexBufferSize = indexBufferSize;
        meshAsset->Mesh.VertexBufferSize = vertexBufferSize;
        meshAsset->Mesh.NormalBufferSize = normalBufferSize;
        meshAsset->Mesh.UVBufferSize = uvBufferSize;
        
        meshAsset->Mesh.IndexBuffer = ALLOC(arena, VertexIndex, indexCount);
        meshAsset->Mesh.VertexBuffer = ALLOC(arena, glm::vec3, vertexCount);
        meshAsset->Mesh.NormalBuffer = ALLOC(arena, glm::vec3, normalCount);
        meshAsset->Mesh.UVBuffer = ALLOC(arena, glm::vec2, uvCount);
        
        memcpy(meshAsset->Mesh.IndexBuffer, indexBuffer, indexBufferSize);
        memcpy(meshAsset->Mesh.VertexBuffer, vertexBuffer, vertexBufferSize);
        memcpy(meshAsset->Mesh.NormalBuffer, normalBuffer, normalBufferSize);
        memcpy(meshAsset->Mesh.UVBuffer, uvBuffer, uvBufferSize);
        
        // Geometry Buffer
        Marker marker = Arena_Marker(arena);
        GeometryVertex* geometryBuffer = ALLOC(arena, GeometryVertex, vertexCount);

        // Vertex/Normal/UV interleaving
        {
            for (i32 g = 0; g < vertexCount; g++)
            {
                f32* vertex = vertexBuffer + (3 * g);
                f32* normal = normalBuffer + (3 * g);
                f32* uv = uvBuffer + (2 * g);

                geometryBuffer[g].Position.x = vertex[0];
                geometryBuffer[g].Position.y = vertex[1];
                geometryBuffer[g].Position.z = vertex[2];
                geometryBuffer[g].Normal.x = normal[0];
                geometryBuffer[g].Normal.y = normal[1];
                geometryBuffer[g].Normal.z = normal[2];
                geometryBuffer[g].UV.x = uv[0];
                geometryBuffer[g].UV.y = uv[1];
            }
        }

        Renderer_UploadMesh(&meshAsset->Mesh, geometryBuffer, vertexCount, meshAsset->Mesh.IndexBuffer, indexCount);

        Assert(modelAsset->Model.MeshCount < MAX_MESHES_PER_MODEL);
        modelAsset->Model.Meshes[i] = meshAsset->Handle;

        Arena_Free(arena, marker);
    }

    return modelAsset->Handle;
}

static Entity* ModelToPrefabRecursive(cgltf_node* node, cgltf_data* gltfData, Entity* currentPrefab, GltfToAsset gltfToAsset, Arena* arena)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;

    String nodeName = Str_FromCStr(node->name);
    currentPrefab->Name = Str_Copy(nodeName, arena);

    currentPrefab->Transform.Position = glm::vec3(node->translation[0], node->translation[1], node->translation[2]);
    currentPrefab->Transform.Rotation = glm::quat(node->rotation[3], node->rotation[0], node->rotation[1], node->rotation[2]);
    currentPrefab->Transform.Scale = glm::vec3(node->scale[0], node->scale[1], node->scale[2]);
    currentPrefab->WorldTRS = Entity_BuildWorldTRS(currentPrefab->Handle);

    if (node->mesh)
    {
        u32 gltfMeshIndex = node->mesh - gltfData->meshes;
        currentPrefab->Graphics.Model = gltfToAsset.MeshIndexToModelHandle[gltfMeshIndex];
        
        currentPrefab->Graphics.MaterialsCount = node->mesh->primitives_count;
        
        for(i32 i = 0; i < node->mesh->primitives_count; i++)
        {
            cgltf_primitive primitive = node->mesh->primitives[i];
            
            if (primitive.material)
            {
                u32 gltfMaterialIndex = primitive.material - gltfData->materials;
                currentPrefab->Graphics.Materials[i] = gltfToAsset.MaterialIndexToMaterialHandle[gltfMaterialIndex];
            }
            else
            {
                currentPrefab->Graphics.Materials[i] = assets->Engine.Materials.Default;
            }
        }

        currentPrefab->Graphics.LightLayers = LightLayers_All;

        FLAGS_SET(currentPrefab->Components, EntityComponentFlags_Renderer);

        currentPrefab->Rigidbody.BodyType = RigidbodyType_Static;
        currentPrefab->Rigidbody.Collider.Type = ColliderType_Box;

        Asset* model = Assets_Get(currentPrefab->Graphics.Model, AssetType_Model);        
        glm::vec3 diagonal = model->Model.bbMax - model->Model.bbMin;
        glm::vec3 halfSize = diagonal / 2.0f;

        currentPrefab->Rigidbody.Collider.Box.HalfSize = halfSize;
        currentPrefab->Rigidbody.Collider.Center = model->Model.bbMax - halfSize;

        f32 volume = diagonal.x * diagonal.y * diagonal.z;
        if (volume > 0.05f)
        {
            FLAGS_SET(currentPrefab->Components, EntityComponentFlags_Rigidbody);
        }
    }

    for(i32 i = 0;
        i < node->children_count;
        i++)
    {
        cgltf_node* childNode = node->children[i];
        Entity* nextPrefab = Prefab_Get(Prefab_AddIntoHierarchy(currentPrefab->PrefabId, currentPrefab->Handle));
        nextPrefab->Type = EntityType_Geometry;
        Entity* child = ModelToPrefabRecursive(childNode, gltfData, nextPrefab, gltfToAsset, arena);
    }

    return currentPrefab;
}

EntityHandle LoadModelAsPrefab(String filePath)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;

    Marker marker = Arena_Marker(g_GameMemory.FrameArena); 

    // Load gltf from file
    cgltf_data* gltfData;
    {
        Buffer rawGltf = File_Read(filePath, g_GameMemory.FrameArena);

        cgltf_options options = {};
        options.type = cgltf_file_type_glb;
        options.memory.user_data = g_GameMemory.FrameArena;
        options.memory.alloc_func = (void* (*)(void*, cgltf_size))Arena_AllocWithoutMarker;
        options.memory.free_func = (void(*)(void*, void*))Arena_FreeUnsafe;

        cgltf_result result;

        result = cgltf_parse(&options, rawGltf.Data, rawGltf.Size, &gltfData);
        if (result != cgltf_result_success)
        {
            SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load GLTF/GLB model!");
            return PREFAB_NIL_HANDLE;
        }

        result = cgltf_load_buffers(&options, gltfData, nullptr);
        if (result != cgltf_result_success)
        {
            SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load GLTF/GLB buffers!");
            return PREFAB_NIL_HANDLE;
        }
    }

    String gltfRelativePath = Path_ConvertToDataRelative(filePath, g_GameMemory.PermanentArena);

    GltfToAsset gltfToAsset = {};
    {
        // NOTE(yarik): Loads all Textures(images) from gltf and builds 'index to handle' map
        gltfToAsset.ImageIndexToTextureHandle = ALLOC(g_GameMemory.FrameArena, AssetHandle, gltfData->images_count);
        {
            for (i32 i = 0;
                i < gltfData->images_count;
                i++)
            {
                cgltf_image* image = gltfData->images + i;

                u8* raw = (u8*)image->buffer_view->buffer->data + image->buffer_view->offset;
                u64 rawSize = image->buffer_view->size;

                AssetId textureId = AssetId_FromString(Str_Format(g_GameMemory.FrameArena, "%S|Texture%i", gltfRelativePath, i));
                String textureName = Str_Copy(Str_FromCStr(image->name), g_GameMemory.PermanentArena);
                AssetHandle textureHandle = LoadTextureFromMemory(raw, rawSize, textureId, textureName, true);
                Asset* textureAsset = Assets_Get(textureHandle, AssetType_Texture);
                textureAsset->FilePath = gltfRelativePath;

                gltfToAsset.ImageIndexToTextureHandle[i] = textureHandle;
            }
        }

        // NOTE(yarik): Loads all Materials from gltf and builds 'index to handle' map
        gltfToAsset.MaterialIndexToMaterialHandle = ALLOC(g_GameMemory.FrameArena, AssetHandle, gltfData->materials_count);
        {
            for (i32 i = 0;
                i < gltfData->materials_count;
                i++)
            {
                cgltf_material* material = &gltfData->materials[i];
                cgltf_pbr_metallic_roughness pbr = material->pbr_metallic_roughness;

                cgltf_texture_view albedoView = pbr.base_color_texture;
                cgltf_texture* albedo = albedoView.texture;

                cgltf_texture_view normalMapView = material->normal_texture;
                cgltf_texture* normalMap = normalMapView.texture;

                cgltf_texture_view detailMapView = pbr.metallic_roughness_texture;
                cgltf_texture* detailMap = detailMapView.texture;

                glm::vec4 colour = *((glm::vec4*)pbr.base_color_factor);
         
                AssetHandle albedoHandle = assets->Engine.Textures.White;
                AssetHandle normalMapHandle = assets->Engine.Textures.NeutralNormal;
                AssetHandle detailMapHandle = assets->Engine.Textures.White;

                if (albedo)
                {
                    u64 imageIndex = albedo->image - gltfData->images;
                    albedoHandle = gltfToAsset.ImageIndexToTextureHandle[imageIndex];
                }

                if (normalMap)
                {
                    u64 imageIndex = normalMap->image - gltfData->images;
                    normalMapHandle = gltfToAsset.ImageIndexToTextureHandle[imageIndex];
                }

                if (detailMap)
                {
                    u64 imageIndex = detailMap->image - gltfData->images;
                    detailMapHandle = gltfToAsset.ImageIndexToTextureHandle[imageIndex];
                }

                AssetId materialId = AssetId_FromString(Str_Format(g_GameMemory.FrameArena, "%S|Material%i", gltfRelativePath, i));
                String materialName = Str_Copy(Str_FromCStr(material->name), g_GameMemory.PermanentArena);
                Asset* materialAsset = Assets_Add(AssetType_Material, materialId, materialName, gltfRelativePath);
                materialAsset->Material = Material{};
                materialAsset->Material.Albedo = albedoHandle;
                materialAsset->Material.NormalMap = normalMapHandle;
                materialAsset->Material.DetailMap = detailMapHandle;
                materialAsset->Material.Colour = *((glm::vec4*)pbr.base_color_factor);
                materialAsset->Material.IsOpaque = material->alpha_mode == cgltf_alpha_mode_opaque;

                gltfToAsset.MaterialIndexToMaterialHandle[i] = materialAsset->Handle;
            }
        }

        // NOTE(yarik): Loads all Models(meshes) from gltf and builds 'index to handle' map
        gltfToAsset.MeshIndexToModelHandle = ALLOC(g_GameMemory.FrameArena, AssetHandle, gltfData->meshes_count);
        {
            for(i32 i = 0;
                i < gltfData->meshes_count;
                i++)
            {
                cgltf_mesh* mesh = gltfData->meshes + i;

                String modelIdString = Str_Format(g_GameMemory.FrameArena, "%S|Model%i", gltfRelativePath, i);
                AssetHandle modelHandle = LoadModel(mesh, gltfData, modelIdString, gltfRelativePath, g_GameMemory.PermanentArena);
                gltfToAsset.MeshIndexToModelHandle[i] = modelHandle;
            }
        }
    }

    AssetId prefabId = AssetId_FromString(gltfRelativePath);
    String prefabName = Str_Copy(Path_GetFileName(gltfRelativePath), g_GameMemory.PermanentArena);
    Asset* prefab = Prefab_CreateAsset(prefabId, prefabName, gltfRelativePath, false);
    
    // NOTE(yarik): Loads scene hierarchy, creates entity for every gltf node
    Entity* root = Prefab_Get(prefab->Prefab.RootHandle);
    root->Type = EntityType_Geometry;
    if (gltfData->scene->nodes_count == 1)
    {
        cgltf_node* node = gltfData->scene->nodes[0];
        root = ModelToPrefabRecursive(node, gltfData, root, gltfToAsset, g_GameMemory.PermanentArena);
    }
    else
    {
        for(i32 i = 0; i < gltfData->scene->nodes_count; i++)
        {
            Entity* next = Prefab_Get(Prefab_AddIntoHierarchy(prefab->Id, root->Handle));
            next->Type = EntityType_Geometry;
            cgltf_node* node = gltfData->scene->nodes[i];
            Entity* child = ModelToPrefabRecursive(node, gltfData, next, gltfToAsset, g_GameMemory.PermanentArena);
        }
    }
    root->Name = Str_Copy(prefabName, g_GameMemory.PermanentArena);
    root->WorldTRS = Entity_BuildWorldTRS(root->Handle);

    cgltf_free(gltfData);

    Arena_Free(g_GameMemory.FrameArena, marker);

    return root->Handle;
}
#pragma endregion

#pragma region AssetIterator

AssetIterator Assets_Iterator(AssetType assetType, AssetIteratorType iteratorType)
{
    Assert(assetType != AssetType_COUNT && "Someone created AssetIterator with AssetType_COUNT as iterator.AssetType.");
    
    Assets* assets = (Assets*)g_GameMemory.Assets;

    AssetIterator iterator = AssetIterator{};
    iterator.Type = iteratorType;
    iterator.AssetType = assetType;
    iterator.ProcessedStartingAsset = false;
    

    // NOTE(yarik): Typeless iterator operates over all types of assets
    bool iteratorIsTypeless = iterator.AssetType == AssetType_None;

    bool iteratorIsMixed = iterator.Type == AssetIteratorType_Mixed;
    bool iteratorIsEngineOnly = iterator.Type == AssetIteratorType_EngineOnly;
    bool iteratorIsGameOnly = iterator.Type == AssetIteratorType_GameOnly;

    for(iterator.Current = 1;
        iterator.Current < MAX_ASSETS;
        iterator.Current++)
    {
        Asset* asset = &assets->Data[iterator.Current];

        bool satisfyAssetType =
            asset->Type == iterator.AssetType
            || iteratorIsTypeless;

        bool satisfyIteratorType =
            iteratorIsMixed
            || (iteratorIsEngineOnly && asset->IsEngineAsset)
            || (iteratorIsGameOnly && !asset->IsEngineAsset);
        
        if (satisfyAssetType && satisfyIteratorType)
        {
            // Found first asset of right AssetType
            break;
        }
        else if (asset->Type == AssetType_None)
        {
            // NOTE(yarik): For now, this case means that there are no more assets to iterate over,
            //              because currently we DO NOT support removing of assets, so asset array isn't sparse.
            iterator.Current = ASSET_NIL_HANDLE;
            break;
        }
    }

    return iterator;
}   

bool Assets_IteratorNext(AssetIterator* iterator)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;

    if (!iterator->ProcessedStartingAsset)
    {
        iterator->ProcessedStartingAsset = true;

        bool isCurrentAssetValid =
            iterator->Current != ASSET_NIL_HANDLE
            && assets->Data[iterator->Current].Type != AssetType_None;

        return isCurrentAssetValid;
    }

    // NOTE(yarik): Typeless iterator operates over all types of assets
    bool iteratorIsTypeless = iterator->AssetType == AssetType_None;

    bool iteratorIsMixed = iterator->Type == AssetIteratorType_Mixed;
    bool iteratorIsEngineOnly = iterator->Type == AssetIteratorType_EngineOnly;
    bool iteratorIsGameOnly = iterator->Type == AssetIteratorType_GameOnly;

    for (u32 i = iterator->Current + 1; i < MAX_ASSETS; i++)
    {
        Asset* asset = &assets->Data[i];

        bool satisfyAssetType =
            asset->Type == iterator->AssetType
            || iteratorIsTypeless;

        bool satisfyIteratorType =
            iteratorIsMixed
            || (iteratorIsEngineOnly && asset->IsEngineAsset)
            || (iteratorIsGameOnly && !asset->IsEngineAsset);

        if (satisfyAssetType && satisfyIteratorType)
        {
            iterator->Current = asset->Handle;
            break;
        }
        else if (asset->Type == AssetType_None)
        {
            // NOTE(yarik): For now, this case means that there are no more assets to iterate over,
            //              because currently we DO NOT support removing of assets, so asset array isn't sparse.
            return false;
        }
    }

    return true;
}

#pragma endregion

#pragma region Paths
String Path_EngineAsset(const char* assetLocalPath, Arena* arena)
{
    return Path_EngineAsset(Str_FromCStr(assetLocalPath), arena);
}

String Path_EngineAsset(String assetLocalPath, Arena* arena)
{
    if (arena == nullptr)
    {
        arena == g_GameMemory.FrameArena;
    }

    PathStyle pathStyle = PathStyle_Relative;
    String result = Path_Format(arena, pathStyle, ENGINE_ASSETS_DIR_NAME "/%S", assetLocalPath);
    return result;
}

String Path_Asset(const char* assetLocalPath, Arena* arena)
{
    return Path_Asset(Str_FromCStr(assetLocalPath), arena);
}

String Path_Asset(String assetLocalPath, Arena* arena)
{
    if (arena == nullptr)
    {
        arena == g_GameMemory.FrameArena;
    }

    PathStyle pathStyle = Path_GetStyle(g_GameMemory.Config.DataPath);
    String result = Path_Format(arena, pathStyle, "%S/" ASSETS_DIR_NAME "/%S", g_GameMemory.Config.DataPath, assetLocalPath);
    return result;
}
#pragma endregion

String ShaderType_ToString(ShaderType shaderType)
{
    String result = String{};

    switch (shaderType)
    {
        case ShaderType_Lit:
            result = STR("ShaderType_Lit");
            break;
        case ShaderType_Unlit:
            result = STR("ShaderType_Unlit");
            break;
        case ShaderType_GizmoLines:
            result = STR("ShaderType_GizmoLines");
            break;
        case ShaderType_Silhouette:
            result = STR("ShaderType_Silhouette");
            break;
        case ShaderType_GizmoHandles:
            result = STR("ShaderType_Gizmos");
            break;
    };

    return result;
}

String AssetType_ToString(AssetType assetType)
{
    String result = String{};

    switch (assetType)
    {
        case AssetType_None:
            result = STR("AssetType_None");
            break;
        case AssetType_Shader:
            result = STR("AssetType_Shader");
            break;
        case AssetType_Texture:
            result = STR("AssetType_Texture");
            break;
        case AssetType_Material:
            result = STR("AssetType_Material");
            break;
        case AssetType_Mesh:
            result = STR("AssetType_Mesh");
            break;
        case AssetType_Model:
            result = STR("AssetType_Model");
            break;
        case AssetType_Prefab:
            result = STR("AssetType_Prefab");
            break;
    };

    return result;
}