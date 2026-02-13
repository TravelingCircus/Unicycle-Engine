#include "ResourceSystem.h"
#include <SDL3/SDL.h>
#include <stb_image.h>
#include <cgltf.h>

#define GLM_ENABLE_EXPERIMENTAL
#include <gtx/quaternion.hpp>

static Texture* s_DefaultTexture;

void ResourceSystem_Init(Memory::Arena* tempArena, Memory::Arena* permanentArena)
{
    UniIO::Path defaultTexturePath = UniIO::Path_Format(Str_FromCStr("Assets/kojima.png"), permanentArena);
    s_DefaultTexture = LoadTexture(defaultTexturePath, permanentArena);

    Assert(s_DefaultTexture != nullptr);
}

Shader* LoadShader(UniIO::Path vertexRelativeFilePath, UniIO::Path fragmentRelativeFilePath, Memory::Arena* permanentArena)
{    
    Memory::Allocator allocator = {};
    allocator.Type = Memory::AllocatorType::Arena;
    allocator.Arena = permanentArena;

    u64 vertexSize;
    u8* vertex = UniIO::File_Read(vertexRelativeFilePath, allocator, &vertexSize);

    u64 fragmentSize;
    u8* fragment = UniIO::File_Read(fragmentRelativeFilePath, allocator, &fragmentSize);

    Shader* shader = (Shader*)Memory::Arena_Alloc(permanentArena, sizeof(Shader));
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

static ResourceId s_CurrentTextureId = 100;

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
    texture->Id = s_CurrentTextureId;
    texture->Width = width;
    texture->Height = height;
    texture->Format = VK_FORMAT_R8G8B8A8_SRGB;
    texture->RelativePath = relativeFilePath;
    texture->Pixels = pixels;
    texture->Size = size;

    // TODO(yarik): Free texture; stbi_image_free(pixels);

    return texture;
}

Texture* LoadTextureFromMemory(u8* rawTexture, u64 rawTextureSize, Memory::Arena* arena)
{
    i32 width, height, channelsInFile;
    stbi_info_from_memory(rawTexture, rawTextureSize, &width, &height, &channelsInFile);

    i32 channels = 4;
    u64 size = width * height * channels;

    u8* pixels = stbi_load_from_memory(rawTexture, rawTextureSize, &width, &height, &channelsInFile, channels);

    Texture* texture = (Texture*)Memory::Arena_Alloc(arena, sizeof(Texture));
    *texture = {};
    texture->Id = s_CurrentTextureId;
    texture->Width = width;
    texture->Height = height;
    texture->Format = VK_FORMAT_R8G8B8A8_SRGB;
    texture->RelativePath = {}; // TODO(yarik): remove?
    texture->Pixels = pixels;
    texture->Size = size;

    // TODO(yarik): Free texture; stbi_image_free(pixels);

    return texture;
}

static ResourceId s_CurrentMeshId = 1000;

void ProcessNodeRecursive(cgltf_node* node, Memory::Arena* arena, Model* model)
{
    if (node->mesh)
    {
        for (i32 i = 0;
            i < node->mesh->primitives_count;
            i++)
        {
            cgltf_primitive* primitive = node->mesh->primitives + i;

            cgltf_accessor* indicesAccessor = primitive->indices;

            Assert(indicesAccessor->stride == sizeof(VertexIndex));

            u64 indexCount = indicesAccessor->count;
            u8* indexBuffer = (u8*)indicesAccessor->buffer_view->buffer->data + indicesAccessor->buffer_view->offset;
            u64 indexBufferSize = indicesAccessor->buffer_view->size;

            u64 vertexCount = 0;
            f32* vertexBuffer = nullptr;
            u64 vertexBufferSize = 0;

            u64 uvCount = 0;
            f32* uvBuffer = nullptr;
            u64 uvBufferSize = 0;

            for (i32 j = 0;
                j < primitive->attributes_count;
                j++)
            {
                cgltf_attribute* attribute = primitive->attributes + j;

                cgltf_accessor* accessor = attribute->data;

                cgltf_buffer_view* bufferView = accessor->buffer_view;
                cgltf_buffer* buffer = bufferView->buffer;

                if (attribute->type == cgltf_attribute_type_position)
                {
                    Assert(accessor->type == cgltf_type_vec3);

                    vertexCount = accessor->count;
                    vertexBuffer = (f32*)((u8*)buffer->data + bufferView->offset);
                    vertexBufferSize = bufferView->size;
                }
                else if (attribute->type == cgltf_attribute_type_texcoord)
                {
                    Assert(accessor->type == cgltf_type_vec2);

                    uvCount = accessor->count;
                    uvBuffer = (f32*)((u8*)buffer->data + bufferView->offset);
                    uvBufferSize = bufferView->size;
                }
            }

            Assert(vertexBuffer != nullptr);
            Assert(uvBuffer != nullptr);
            Assert(vertexCount == uvCount);

            u64 geometryBufferSize = vertexBufferSize + uvBufferSize;

            u64 meshSize = sizeof(Mesh) + indexBufferSize + geometryBufferSize;
            Mesh* mesh = (Mesh*)Memory::Arena_Alloc(arena, meshSize);

            *mesh = {};
            mesh->Id = s_CurrentMeshId++;
            mesh->IndexCount = indexCount;
            mesh->IndexBuffer = (u8*)mesh + sizeof(Mesh);
            mesh->IndexBufferSize = indexBufferSize;
            mesh->VertexCount = vertexCount;
            mesh->GeometryBuffer = (GeometryVertex*)((u8*)mesh + sizeof(Mesh) + indexBufferSize);
            mesh->GeometryBufferSize = geometryBufferSize;

            mesh->Transform = glm::mat4();
            {
                glm::mat4x4 translation = glm::translate(glm::mat4(1.0f), glm::vec3(-node->translation[0], node->translation[1], node->translation[2]));
                glm::quat rotation = glm::quat(node->rotation[3], node->rotation[0], node->rotation[1], node->rotation[2]);
                rotation.x = -rotation.x;
                rotation.w = -rotation.w;
                glm::mat4x4 scale = glm::mat4x4
                {
                    node->scale[0], 0.0f, 0.0f, 0.0f,
                    0.0f, node->scale[1], 0.0f, 0.0f,
                    0.0f, 0.0f, node->scale[2], 0.0f,
                    0.0f, 0.0f, 0.0f, 1.0f
                };
                
                glm::mat4 localTRS = translation * glm::toMat4(rotation) * scale;
                glm::mat4 worldTRS = localTRS;

                for(cgltf_node* parent = node->parent;
                    parent != nullptr;
                    parent = parent->parent)
                {
                    glm::mat4x4 parentTranslation = glm::translate(glm::mat4(1.0f), glm::vec3(-parent->translation[0], parent->translation[1], parent->translation[2]));
                    glm::quat parentRotation = glm::quat(parent->rotation[3], parent->rotation[0], parent->rotation[1], parent->rotation[2]);
                    parentRotation.x = -parentRotation.x;
                    parentRotation.w = -parentRotation.w;
                    glm::mat4x4 parentScale = glm::mat4x4
                    {
                        parent->scale[0], 0.0f, 0.0f, 0.0f,
                        0.0f, parent->scale[1], 0.0f, 0.0f,
                        0.0f, 0.0f, parent->scale[2], 0.0f,
                        0.0f, 0.0f, 0.0f, 1.0f
                    };

                    glm::mat4 parentTRS = parentTranslation * glm::toMat4(parentRotation) * parentScale;

                    worldTRS = parentTRS * worldTRS;
                }

                mesh->Transform = worldTRS;
            }
            
            mesh->Texture = s_DefaultTexture;
            {
                cgltf_material* material = primitive->material;
                cgltf_pbr_metallic_roughness* pbr = &material->pbr_metallic_roughness;
                cgltf_texture_view* textureView = &pbr->base_color_texture;
                cgltf_texture* texture = textureView->texture;

                if (texture)
                {
                    cgltf_image* image = texture->image;

                    u8* rawTexture = (u8*)image->buffer_view->buffer->data + image->buffer_view->offset;
                    u64 rawTextureSize = image->buffer_view->size;
                    mesh->Texture = LoadTextureFromMemory(rawTexture, rawTextureSize, arena);
                }
            }
            
            memcpy(mesh->IndexBuffer, indexBuffer, indexBufferSize);

            // Vertex/UV copying + interleaving
            {
                for(i32 g = 0;
                    g < vertexCount;
                    g++)
                {
                    f32* vertex = vertexBuffer + (3 * g);
                    f32* uv = uvBuffer + (2 * g);

                    mesh->GeometryBuffer[g].Position.x = vertex[0];
                    mesh->GeometryBuffer[g].Position.y = vertex[1];
                    mesh->GeometryBuffer[g].Position.z = vertex[2];
                    mesh->GeometryBuffer[g].UV.x = uv[0];
                    mesh->GeometryBuffer[g].UV.y = uv[1];
                }
            }
                
            Assert(model->MeshesCount < MAX_MESHES_PER_MODEL);
            model->Meshes[model->MeshesCount++] = mesh;
        }
    }

    for(i32 i = 0;
        i < node->children_count;
        i++)
    {
        cgltf_node* child = node->children[i];
        ProcessNodeRecursive(child, arena, model);
    }
}

Model* LoadModel(UniIO::Path relativeFilePath, Memory::Arena* tempArena, Memory::Arena* permanentArena)
{
    Memory::Marker marker = Memory::Arena_Marker(tempArena);

    Memory::Allocator allocator = {};
    allocator.Type = Memory::AllocatorType::Arena;
    allocator.Arena = tempArena;

    u64 rawSize;
    u8* raw = UniIO::File_Read(relativeFilePath, allocator, &rawSize);

    cgltf_options options = {};
    options.type = cgltf_file_type_glb;
    options.memory.user_data = tempArena;
    options.memory.alloc_func = (void* (*)(void*, cgltf_size))Memory::Arena_AllocWithoutMarker;
    options.memory.free_func = (void(*)(void*, void*))Memory::Arena_FreeUnsafe;

    cgltf_result result;
    cgltf_data* gltfData;
    
    result = cgltf_parse(&options, raw, rawSize, &gltfData);
    if (result != cgltf_result_success)
    {
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load GLTF/GLB model!");
        return nullptr;
    }

    result = cgltf_load_buffers(&options, gltfData, nullptr);
    if (result != cgltf_result_success)
    {
        SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load GLTF/GLB buffers!");
        return nullptr;
    }

    Model* model = (Model*)Memory::Arena_Alloc(permanentArena, sizeof(Model));
    *model = {};
    model->Id = 228;
    model->RelativePath = relativeFilePath;

    for (i32 i = 0;
        i < gltfData->scene->nodes_count;
        i++)
    {
        cgltf_node* node = gltfData->scene->nodes[i];
        ProcessNodeRecursive(node, permanentArena, model);
    }

    cgltf_free(gltfData);

    Memory::Arena_Free(tempArena, marker);

    return model;
}

// [ ] String Interning;
// [ ] Load Textures, Models, Shaders, Materials;
// [ ] Generic Asset system for referencing assets;
// [ ] In loop, load texture, upload it to GPU, unload texture;
// [ ] Transform gltf hierarchy into entity hierarchy;