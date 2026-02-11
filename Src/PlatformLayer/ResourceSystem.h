#pragma once
#include <glm.hpp>
#include <Common.h>
#include <vulkan/vulkan.h>

typedef u64 ResourceId;

typedef u16 VertexIndex;

#define MAX_MESHES_PER_MODEL 128

struct Shader
{
    ResourceId Id;
    u64 VertexSize;
    u8* VertexBytes;
    u64 FragmentSize;
    u8* FragmentBytes;
    UniIO::Path VertexRelativePath;
    UniIO::Path FragmentRelativePath;
};

struct Texture
{
    ResourceId Id;
    VkFormat Format;
    u32 Width;
    u32 Height;
    UniIO::Path RelativePath;
    u8* Pixels;
    u64 Size;

    u64 GpuArrayIndex;
    VkImage Image;
    VkImageView View;
    VkDeviceMemory Memory;
};

struct GeometryVertex
{
    glm::vec3 Position;
    glm::vec2 UV;
};

struct Mesh
{
    ResourceId Id;

    glm::mat4 Transform;

    u64 IndexCount;
    u64 VertexCount;
    u64 IndexBufferSize;
    u64 GeometryBufferSize;
    u8* IndexBuffer;
    GeometryVertex* GeometryBuffer;

    Texture* Texture;

    u64 GpuVertexOffset;
    u64 GpuVertexSize;
    u64 GpuIndexOffset;
    u64 GpuIndexSize;
};

struct Model
{
    ResourceId Id;
    UniIO::Path RelativePath;
    u32 MeshesCount;
    Mesh* Meshes[MAX_MESHES_PER_MODEL];
};

void ResourceSystem_Init(Memory::Arena* tempArena, Memory::Arena* permanentArena);

Shader* LoadShader(UniIO::Path vertexRelativeFilePath, UniIO::Path fragmentRelativeFilePath, Memory::Arena* arena);

Texture* LoadTexture(UniIO::Path relativeFilePath, Memory::Arena* arena);

Model* LoadModel(UniIO::Path relativeFilePath, Memory::Arena* tempArena, Memory::Arena* permanentArena);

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

Memory::Arena AssetBlobArena = 1 GB;
Memory::Arena ShaderBlobArena = 64 MB from AssetBlobArena;
Memory::Arena TextureBlobArena = 256 MB from AssetBlobArena;
Memory::Arena MeshBlobArena = 256 MB from AssetBlobArena;
Memory::Arena ModelBlobArena = 256 MB from AssetBlobArena;
// etc

*/