#pragma once
#include <Common.h>
#include <vulkan/vulkan.h>

typedef u64 ResourceId;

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
    u32 Width;
    u32 Height;
    VkFormat Format;
    UniIO::Path RelativePath;
    u8* Pixels;
    u64 Size;
};

struct Model
{
    ResourceId Id;
    UniIO::Path RelativePath;
};

Shader* LoadShader(UniIO::Path vertexRelativeFilePath, UniIO::Path fragmentRelativeFilePath, Memory::Arena* arena);

Texture* LoadTexture(UniIO::Path relativeFilePath, Memory::Arena* arena);

Model* LoadModel(UniIO::Path relativeFilePath, Memory::Arena* arena);