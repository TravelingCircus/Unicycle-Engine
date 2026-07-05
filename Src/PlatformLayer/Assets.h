#pragma once
#include <glm.hpp>
#include <imgui.h>
#include <Common.h>
#include <Platform.h>
#include <vulkan/vulkan.h>
#include <Path.h>

#define MAX_ASSETS 4000

#define DATA_DIR_NAME "Data"
#define ASSETS_DIR_NAME "Assets"
#define WORLD_DIR_NAME "Worlds"
#define AI_DIR_NAME "AI"
#define ENGINE_ASSETS_DIR_NAME "EngineAssets"

// WISDOM(nashik): There are types of assets:
//                 "Engine Assets" are read only, copied to the ENGINE_ASSETS_DIR_NAME dir near the game executable on build and loaded manually in the Assets_Init function.
//                 "Data" or just normal assets can be edited in the editor and are kept in the user-specified data directory.
//                 If an asset it required for the editor to work, it is to be treated as an "Engine" asset.

Path Path_EngineAsset(const char* assetLocalPath, Arena* arena = nullptr);
Path Path_EngineAsset(Path assetLocalPath, Arena* arena = nullptr);
Path Path_Asset(const char* assetLocalPath, Arena* arena = nullptr);
Path Path_Asset(Path assetLocalPath, Arena* arena = nullptr);

enum ShaderType : u32
{
    ShaderType_Lit = 0,
    ShaderType_Unlit = 1,
    ShaderType_GizmoLines = 2,
    ShaderType_Silhouette = 3,
};

struct Shader
{
    u64 VertexSize; 
    u8* VertexBytes;
    Path VertexRelativePath;

    u64 FragmentSize;
    u8* FragmentBytes;
    Path FragmentRelativePath;

    u64 ComputeSize;
    u8* ComputeBytes;
    Path ComputeRelativePath;
};

struct Texture
{
    VkFormat Format;
    u32 Width;
    u32 Height;
    Path RelativePath; // TODO(yarik): remove?

    u64 GpuArrayIndex;
    VkImage Image;
    VkImageView View;
    VkDeviceMemory Memory;

    ImVec2 ImSize;
    ImTextureRef ImTextureRef;
};

struct Material
{
    AssetId AlbedoId;
    AssetId NormalMapId;
    AssetId DetailMapId;
    ShaderType ShaderType;
    glm::vec4 Colour;
    bool IsOpaque;
};

struct GeometryVertex
{
    glm::vec3 Position;
    glm::vec3 Normal;
    glm::vec3 Color;
    glm::vec2 UV;
};

// NOTE(yarik): Corresponds to GLTF Primitive
struct Mesh
{
    u64 IndexCount;
    u64 VertexCount;

    u64 IndexBufferSize;
    u64 VertexBufferSize;
    u64 NormalBufferSize;
    u64 UVBufferSize;

    VertexIndex* IndexBuffer;
    glm::vec3* VertexBuffer;
    glm::vec3* NormalBuffer;
    glm::vec2* UVBuffer;

    u64 GpuVertexOffset;
    u64 GpuVertexSize;
    u64 GpuIndexOffset;
    u64 GpuIndexSize;
};

// NOTE(yarik): Corresponds to GLTF Mesh
struct Model
{
    u32 MeshCount;
    AssetId Meshes[MAX_MESHES_PER_MODEL];

    glm::vec3 bbMin;
    glm::vec3 bbMax;
};

enum AssetType
{
    AssetType_None,
    AssetType_Shader,
    AssetType_Texture,
    AssetType_Material,
    AssetType_Mesh,
    AssetType_Model,
    AssetType_Count
};

struct Asset
{
    AssetType Type;
    AssetId Id;
    
    bool IsEngineAsset;

    union
    {
        Shader Shader;
        Texture Texture;
        Material Material;
        Mesh Mesh;
        Model Model;
    };
};

struct Assets
{
    u64 AssetsCount;
    u64 NextFreeSlot;
    Asset Assets[MAX_ASSETS];

    struct
    {
        struct
        {
            AssetId DefaultAlbedo;
            AssetId White;
            AssetId Black;
            AssetId NeutralNormal;

        } Textures;

        struct
        {
            AssetId Default;
            AssetId RedTransparent;
            AssetId GreenTransparent;
            AssetId BlueTransparent;

            AssetId EditorX;
            AssetId EditorY;
            AssetId EditorZ;
            AssetId EditorFull;
            AssetId EditorNeutral;
            AssetId EditorActive;

            AssetId Transparent;

        } Materials;

        // CONSIDER(yarik): Move from Assets to World
        struct
        {
            EntityHandle TrahslationHandle;
            EntityHandle TrahslationHandleMid;
            EntityHandle TrahslationHandleFat;
            EntityHandle RotationHandle;
            EntityHandle RotationHandleMid;
            EntityHandle RotationHandleFat;

        } ModelPrefabs;
        
        struct
        {
            AssetId LocalSpace;
            AssetId WorldSpace;
            AssetId Start;
            AssetId Stop;
            AssetId Pause;
            AssetId Colliders;

        } Icons;

        struct
        {
            AssetId LineCube;
            AssetId LineSphere;

            AssetId RoughSphere;

        } Meshes;

    } Engine;
};

void Assets_Init(GameMemory* gameMemory);
void Assets_LoadAssets();

Shader* LoadShader(Path vertexRelativeFilePath, Path fragmentRelativeFilePath, Arena* arena);
Shader* LoadShader(Path computeRelativeFilePath, Arena* arena);

AssetId LoadTexture(Path relativeFilePath, Arena* arena, bool createImTextureRef = false);
AssetId LoadTextureFromMemory(u8* rawTexture, u64 rawTextureSize, bool createImTextureRef = false);

EntityHandle LoadModelAsPrefab(Path relativeFilePath);

Asset* Assets_Add(AssetType type);
Asset* Assets_Get(AssetId id, AssetType expectedType);

// ====== Asset Iterator ======

enum AssetIteratorType
{
    AssetIteratorType_Mixed = 0,
    AssetIteratorType_EngineOnly = 1,
    AssetIteratorType_GameOnly = 2,
};

struct AssetIterator
{
    AssetIteratorType Type;
    AssetType AssetType;
    AssetId Current;

    bool ProcessedStartingAsset;
};

AssetIterator Assets_Iterator(AssetType assetType, AssetIteratorType iteratorType = AssetIteratorType_Mixed);
bool Assets_IteratorNext(AssetIterator* iterator);

/*
union Asset
{
    Shader Shader;
    Texture Texture;
    Mesh Mesh;
    Model Model;
    // etc
};

#define MAX_ASSET_NUMBER 4000;

#define NIL_SHADER_INDEX 0;
#define NIL_TEXTURE_INDEX 1000;
#define NIL_MESH_INDEX 2000;
#define NIL_MODEL_INDEX 3000;

Asset AssetTable[MAX_ASSET_NUMBER];

Arena AssetBlobArena = 1 GB;
Arena ShaderBlobArena = 64 MB from AssetBlobArena;
Arena TextureBlobArena = 256 MB from AssetBlobArena;
Arena MeshBlobArena = 256 MB from AssetBlobArena;
Arena ModelBlobArena = 256 MB from AssetBlobArena;
// etc

*/