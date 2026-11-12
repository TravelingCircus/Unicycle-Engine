#pragma once
#include "CommonInclude.h"
#include <glm.hpp>
#include <imgui.h>
#include <vulkan/vulkan.h>

#define MAX_ASSETS 4096

#define DATA_DIR_NAME "Data"
#define ASSETS_DIR_NAME "Assets"
#define WORLDS_DIR_NAME "Worlds"
#define PREFABS_DIR_NAME "Prefabs"
#define AI_DIR_NAME "AI"
#define CONVERSATIONS_DIR_NAME "Conversations"
#define ENGINE_ASSETS_DIR_NAME "EngineAssets"

// WISDOM(nashik): There are two types of assets:
//                 "Engine Assets" are read only, copied to the ENGINE_ASSETS_DIR_NAME dir near the game executable on build and loaded manually in the Assets_Init function.
//                 "Data" or just normal assets can be edited in the editor and are kept in the user-specified data directory.
//                 If an asset is required for the editor to work, it is to be treated as an "Engine" asset.

String Path_EngineAsset(const char* assetLocalPath, Arena* arena);
String Path_EngineAsset(String assetLocalPath, Arena* arena);
String Path_Asset(const char* assetLocalPath, Arena* arena);
String Path_Asset(String assetLocalPath, Arena* arena);
 
#define LightLayers_VALUES()\
    X(Common,    (1ULL << 0))\
    X(Locks ,    (1ULL << 1 ))\
    X(2 ,    (1ULL << 2 ))\
    X(3 ,    (1ULL << 3 ))\
    X(4 ,    (1ULL << 4 ))\
    X(5 ,    (1ULL << 5 ))\
    X(6 ,    (1ULL << 6 ))\
    X(7 ,    (1ULL << 7 ))\
    X(8 ,    (1ULL << 8 ))\
    X(9 ,   (1ULL << 9 ))\
    X(10,   (1ULL << 10))\
    X(11,   (1ULL << 11))\
    X(12,   (1ULL << 12))\
    X(13,   (1ULL << 13))\
    X(14,   (1ULL << 14))\
    X(15,   (1ULL << 15))\
    X(16,   (1ULL << 16))\
    X(17,   (1ULL << 17))\
    X(18,   (1ULL << 18))\
    X(19,   (1ULL << 19))\
    X(20,   (1ULL << 20))\
    X(21,   (1ULL << 21))\
    X(22,   (1ULL << 22))\
    X(23,   (1ULL << 23))\
    X(24,   (1ULL << 24))\
    X(25,   (1ULL << 25))\
    X(26,   (1ULL << 26))\
    X(27,   (1ULL << 27))\
    X(28,   (1ULL << 28))\
    X(29,   (1ULL << 29))\
    X(30,   (1ULL << 30))\
    X(31,   (1ULL << 31))
    
typedef u32 LightLayers;
enum LightLayers_ : u32
{
    LightLayers_None = 0,

#define X(name, value) LightLayers_##name = value,
    LightLayers_VALUES()
#undef X

    LightLayers_All = ~0ULL,
};

typedef u32 ShaderType;
enum ShaderType_
{
    ShaderType_Lit = 0,
    ShaderType_Unlit = 1,
    ShaderType_GizmoLines = 2,
    ShaderType_Silhouette = 3,
    ShaderType_GizmoHandles = 4,
    ShaderType_PolygonGizmos = 5,
    ShaderType_COUNT,
};
String ShaderType_ToString(ShaderType shaderType);
 
struct Shader
{
    u64 VertexSize; 
    u8* VertexBytes;
    String VertexFilePath;

    u64 FragmentSize;
    u8* FragmentBytes;
    String FragmentFilePath;

    u64 ComputeSize;
    u8* ComputeBytes;
    String ComputeFilePath;
};

struct Texture
{
    VkFormat Format;
    u32 Width;
    u32 Height;

    u64 GpuArrayIndex;
    VkImage Image;
    VkImageView View;
    VkDeviceMemory Memory;

    ImVec2 ImSize;
    ImTextureRef ImTextureRef;
};

struct Material
{
    AssetHandle Albedo;
    AssetHandle NormalMap;
    AssetHandle DetailMap;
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

    glm::vec3 BBMin;
    glm::vec3 BBMax;
};

// NOTE(yarik): Corresponds to GLTF Mesh
struct Model
{
    u32 MeshCount;
    AssetHandle Meshes[MAX_MESHES_PER_MODEL];

    glm::vec3 bbMin;
    glm::vec3 bbMax;
};

struct Prefab
{
    EntityHandle RootHandle;
};

typedef u32 AssetType;
enum AssetType_
{
    AssetType_None,
    AssetType_Shader,
    AssetType_Texture,
    AssetType_Material,
    AssetType_Mesh,
    AssetType_Model,
    AssetType_Prefab,
    AssetType_COUNT,
};
String AssetType_ToString(AssetType assetType);

struct Asset
{
    AssetType Type;
    AssetHandle Handle;
    AssetId Id;

    String Name;
    
    String FilePath;

    bool IsMutable;
    bool IsEngineAsset;

    union
    {
        Shader Shader;
        Texture Texture;
        Material Material;
        Mesh Mesh;
        Model Model;
        Prefab Prefab;
    };
};

struct Assets
{
    u64 AssetsCount;
    u64 NextFreeSlot;
    Asset Data[MAX_ASSETS];

    struct
    {
        struct
        {
            AssetHandle DefaultAlbedo;
            AssetHandle White;
            AssetHandle Black;
            AssetHandle NeutralNormal;

        } Textures;

        struct
        {
            AssetHandle Default;

            AssetHandle RedTransparent;
            AssetHandle GreenTransparent;
            AssetHandle BlueTransparent;

            AssetHandle EditorPickingTransparent;

            AssetHandle EditorX;
            AssetHandle EditorY;
            AssetHandle EditorZ;
            AssetHandle EditorFull;
            AssetHandle EditorNeutral;
            AssetHandle EditorActive;
            
            AssetHandle Transparent;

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
            AssetHandle LocalSpace;
            AssetHandle WorldSpace;
            AssetHandle Start;
            AssetHandle Stop;
            AssetHandle Pause;
            AssetHandle Colliders;
            AssetHandle LightGizmos;
            AssetHandle Basis;
            AssetHandle RoomEditor;

        } Icons;

        struct
        {
            AssetHandle LineCube;
            AssetHandle LineSphere;

            AssetHandle RoughSphere;

        } Meshes;

    } Engine;
};

AssetId AssetId_Random();
AssetId AssetId_FromString(String string);

void Assets_Init(GameMemory* gameMemory);
Asset* Assets_Add(AssetType type, AssetId id, String name, String filePath = String{}, bool isMutable = false);
Asset* Assets_Get(AssetHandle handle, AssetType expectedType);
Asset* Assets_GetById(AssetId id, AssetType expectedType);
void Assets_LoadAssets();

Shader* LoadShader(String vertexFilePath, String fragmentFilePath, Arena* arena);
Shader* LoadShader(String computeFilePath, Arena* arena);

AssetHandle LoadTexture(String filePath, Arena* arena, bool createImTextureRef = false);
AssetHandle LoadTextureFromMemory(u8* rawTexture, u64 rawTextureSize, AssetId id, String name = String{}, bool createImTextureRef = false);

EntityHandle LoadModelAsPrefab(String filePath);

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
    AssetHandle Current;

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