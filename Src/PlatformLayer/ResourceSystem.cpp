#include "ResourceSystem.h"
#include <SDL3/SDL.h>
#include <stb_image.h>
#include <cgltf.h>

Shader* LoadShader(UniIO::Path vertexRelativeFilePath, UniIO::Path fragmentRelativeFilePath, Memory::Arena* arena)
{
    Memory::Allocator allocator = {};
    allocator.Type = Memory::AllocatorType::Arena;
    allocator.Arena = arena;

    u64 vertexSize;
    u8* vertex = UniIO::File_Read(vertexRelativeFilePath, allocator, &vertexSize);

    u64 fragmentSize;
    u8* fragment = UniIO::File_Read(fragmentRelativeFilePath, allocator, &fragmentSize);

    Shader* shader = (Shader*)Memory::Arena_Alloc(arena, sizeof(Shader));
    *shader = {};
    shader->Id = 420;
    shader->VertexSize = vertexSize;
    shader->VertexBytes = vertex;
    shader->FragmentSize = fragmentSize;
    shader->FragmentBytes = fragment;
    shader->VertexRelativePath = vertexRelativeFilePath;
    shader->FragmentRelativePath = fragmentRelativeFilePath;

    return shader;
}

Texture* LoadTexture(UniIO::Path relativeFilePath, Memory::Arena* arena)
{
    Memory::Allocator allocator = {};
    allocator.Type = Memory::AllocatorType::Arena;
    allocator.Arena = arena;

    u64 rawSize;
    u8* raw = UniIO::File_Read(relativeFilePath, allocator, &rawSize);

    i32 width, height, channelsInFile;
    stbi_info_from_memory(raw, rawSize, &width, &height, &channelsInFile);

    i32 channels = 4;
    u64 size = width * height * channels;

    u8* pixels = stbi_load_from_memory(raw, rawSize, &width, &height, &channelsInFile, channels);

    Texture* texture = (Texture*)Memory::Arena_Alloc(arena, sizeof(Texture));
    *texture = {};
    texture->Id = 1337;
    texture->Width = width;
    texture->Height = height;
    texture->Format = VK_FORMAT_R8G8B8A8_SRGB;
    texture->RelativePath = relativeFilePath;
    texture->Pixels = pixels;
    texture->Size = size;

    // TODO(yarik): Free texture; stbi_image_free(pixels);

    return texture;
}

void ProcessNodeRecursive(cgltf_node* node, Memory::Arena* arena)
{
    if (node->mesh)
    {
        for (i32 i = 0;
            i < node->mesh->primitives_count;
            i++)
        {
            cgltf_primitive* primitive = node->mesh->primitives + i;

            cgltf_accessor* indicesAccessor = primitive->indices;

            for (int j = 0;
                j < primitive->attributes_count;
                j++)
            {
                cgltf_attribute* attribute = primitive->attributes + j;

                cgltf_accessor* accessor = attribute->data;

                cgltf_buffer_view* bufferView = accessor->buffer_view;
                cgltf_buffer* buffer = bufferView->buffer;

                u8* meshData = (u8*)buffer->data + bufferView->offset;

                u8* meshMemory = Memory::Arena_Alloc(arena, bufferView->size);
                memcpy(meshMemory, meshData, bufferView->size);
            }
        }
    }

    for (i32 i = 0;
        i < node->children_count;
        i++)
    {
        cgltf_node* child = node->children[i];
        ProcessNodeRecursive(child, arena);
    }
}

Model* LoadModel(UniIO::Path relativeFilePath, Memory::Arena* arena)
{
    Memory::Allocator allocator = {};
    allocator.Type = Memory::AllocatorType::Arena;
    allocator.Arena = arena;

    u64 rawSize;
    u8* raw = UniIO::File_Read(relativeFilePath, allocator, &rawSize);

    cgltf_options options = {};
    options.type = cgltf_file_type_glb;
    options.memory.user_data = arena;
    options.memory.alloc_func = (void* (*)(void*, cgltf_size))Memory::Arena_AllocWithoutMarker;
    options.memory.free_func = (void(*)(void*, void*))Memory::Arena_FreeUnsafe;

    cgltf_data* gltfData;
    cgltf_result result = cgltf_parse(&options, raw, rawSize, &gltfData);
    if (result != cgltf_result_success)
    {
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load GLTF/GLB model!");
        return nullptr;
    }

    // TODO(yarik): cgltf_load_buffers();

    Model* model = (Model*)Memory::Arena_Alloc(arena, sizeof(Model));
    *model = {};
    model->Id = 228;
    model->RelativePath = relativeFilePath;

    for (i32 i = 0;
        i < gltfData->scene->nodes_count;
        i++)
    {
        cgltf_node* node = gltfData->scene->nodes[i];
        ProcessNodeRecursive(node, arena);
    }

    cgltf_free(gltfData);

    return nullptr;
}

// [ ] String Interning;
// [ ] Load Textures, Models, Shaders, Materials;
// [ ] Generic Asset system for referencing assets;
// [ ] In loop, load texture, upload it to GPU, unload texture;
// [ ] Transform gltf hierarchy into entity hierarchy;