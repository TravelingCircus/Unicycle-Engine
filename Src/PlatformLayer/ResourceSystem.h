#pragma once
#include <glm.hpp>
#include <Common.h>
#include <vulkan/vulkan.h>

typedef u64 ResourceId;

#define MAX_MESHES_PER_MODEL 128
#define MAX_TEXTURES_PER_MODEL 64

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

    u64 GlobalArrayIndex;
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

    u64 IndexCount;
    u64 VertexCount;
    u64 IndexBufferSize;
    u64 GeometryBufferSize;
    u8* IndexBuffer;
    GeometryVertex* GeometryBuffer;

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
    u32 TexturesCount;
    Mesh* Meshes[MAX_MESHES_PER_MODEL];
    Texture* Textures[MAX_TEXTURES_PER_MODEL];
};

Shader* LoadShader(UniIO::Path vertexRelativeFilePath, UniIO::Path fragmentRelativeFilePath, Memory::Arena* arena);

Texture* LoadTexture(UniIO::Path relativeFilePath, Memory::Arena* arena);

Model* LoadModel(UniIO::Path relativeFilePath, Memory::Arena* tempArena, Memory::Arena* permanentArena);