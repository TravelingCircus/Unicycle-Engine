#pragma once
#include "Entity.h"
#include <glm.hpp>
#include <imgui.h>
#include <Common.h>
#include <vulkan/vulkan.h>
#include <Path.h>

#define MAX_ASSETS 4000

#define DATA_DIR_NAME "Data"
#define ASSETS_DIR_NAME "Assets"
#define ENGINE_ASSETS_DIR_NAME "EngineAssets"

Path Path_EngineAsset(const char* assetLocalPath, Arena* arena = nullptr);
Path Path_EngineAsset(Path assetLocalPath, Arena* arena = nullptr);
Path Path_Asset(const char* assetLocalPath, Arena* arena = nullptr);
Path Path_Asset(Path assetLocalPath, Arena* arena = nullptr);

struct Shader
{
    u64 VertexSize; 
    u8* VertexBytes;
    u64 FragmentSize;
    u8* FragmentBytes;
    Path VertexRelativePath;
    Path FragmentRelativePath;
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
    AssetId TextureId;
    glm::vec4 Colour;
    bool IsOpaque;
};

struct GeometryVertex
{
    glm::vec3 Position;
    glm::vec3 Normal;
    glm::vec2 UV;
};

struct DebugLineVertex
{
    glm::vec3 Position;
    glm::vec3 Color;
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

    union
    {
        Shader Shader;
        Texture Texture;
        Material Material;
        Mesh Mesh;
        Model Model;
    };
};

// NOTE(yarik): Unfinished
struct Assets
{
    u64 AssetsCount = 0;
    u64 NextFreeSlot = 1;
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
            AssetId BlueTransparent;
            AssetId GreenTransparent;
            AssetId RedTransparent;

            AssetId EditorX;
            AssetId EditorY;
            AssetId EditorZ;
            AssetId EditorNeutral;
            AssetId EditorActive;

        } Materials;

        struct
        {
            EntityHandle TrahslationHandle;
            EntityHandle RotationHandle;

        } ModelPrefabs;
        
    } Engine;

    struct
    {
        struct
        {
            AssetId LocalSpace;
            AssetId WorldSpace;
            AssetId Start;
            AssetId Stop;
            AssetId Pause;

        } Icons;

    } Editor;
};

void Assets_Init(Arena* tempArena, Arena* permanentArena);

Shader* LoadShader(Path vertexRelativeFilePath, Path fragmentRelativeFilePath, Arena* arena);

AssetId LoadTexture(Path relativeFilePath, Arena* arena, bool createImTextureRef = false);
AssetId LoadTextureFromMemory(u8* rawTexture, u64 rawTextureSize, Arena* arena, bool createImTextureRef = false);

Entity* LoadModelAsPrefab(Path relativeFilePath);

Asset* Assets_Add(AssetType type);
Asset* Assets_Get(AssetId id, AssetType expectedType);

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